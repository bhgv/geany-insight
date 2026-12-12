/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Dispatches typed project AI actions to native read-only graph and report tools.
 * RU: Передаёт типизированные запросы ИИ штатным инструментам диаграмм и отчётов. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "sciwrappers.h"
#include "insight-ai-actions.h"
#include "insight-ai-drafts.h"
#include "insight-class-inspector.h"
#include "insight-i18n.h"
#include "insight-workbench.h"
#include "project.h"
#include "ui_utils.h"
#include "../insight/desktop/ai_source_plan.h"
#include <string.h>

/* EN: Resolve an exact project relative path under root without traversing links.
 * Return the allocated UTF-8 name for an indexed project file or active draft.
 * RU: Разрешает relative строго внутри root без перехода по ссылкам.
 * Возвращает путь UTF-8 файла проекта или черновика. */
gchar *insight_ai_action_path(const gchar *root, const gchar *relative)
{
	if (!root || !relative || strlen(relative) > 8192 || !g_utf8_validate(relative, -1, NULL))
		return NULL;
	gchar **parts = g_strsplit(relative, "/", -1);
	gboolean valid = TRUE;
	for (guint n = 0; valid && parts[n]; n++)
		valid = insight_ai_source_component_valid(parts[n]);
	gchar *path = valid ? g_build_filename(root, relative, NULL) : NULL;
	gboolean draft = path && insight_ai_drafts_project_has(path);
	GeanyDocument *doc = path ? document_find_by_filename(path) : NULL;
	gboolean open_new = DOC_VALID(doc) && !doc->real_path && insight_workbench_path_in_project(path);
	if (path && !draft && !insight_workbench_path_in_project(path))
		g_clear_pointer(&path, g_free);
	gchar *native = path ? g_filename_from_utf8(root, -1, NULL, NULL, NULL) : NULL;
	GFile *node = native ? g_file_new_for_path(native) : NULL;
	for (guint n = 0; node && parts[n]; n++)
	{
		GFile *child = g_file_get_child_for_display_name(node, parts[n], NULL);
		g_clear_object(&node);
		node = child;
		if (node)
		{
			GFileType type = g_file_query_file_type(node, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL);
			GFileType expected = parts[n + 1] ? G_FILE_TYPE_DIRECTORY : G_FILE_TYPE_REGULAR;
			if (type != expected && !(type == G_FILE_TYPE_UNKNOWN && (draft || open_new)))
				g_clear_object(&node);
		}
	}
	if (!node)
		g_clear_pointer(&path, g_free);
	g_clear_object(&node);
	g_free(native);
	g_strfreev(parts);
	return path;
}

/* EN: Read a bounded UTF-8 field key in action. Return NULL for control characters or oversized fields.
 * RU: Читает ограниченное поле key из action. Возвращает NULL при управляющих знаках или превышении лимита. */
static gchar *action_field(GKeyFile *action, const gchar *key, gsize limit)
{
	gchar *text = g_key_file_get_string(action, "action", key, NULL);
	if (!text || !*text || strlen(text) > limit || !g_utf8_validate(text, -1, NULL) || strpbrk(text, "\r\n\t"))
		g_clear_pointer(&text, g_free);
	return text;
}

/* EN: Dispatch call endpoints in action under root, keeping exact indexed paths for overloaded names.
 * RU: Передаёт точки вызовов action под root и сохраняет точные пути для перегрузок. */
static gboolean open_calls(GKeyFile *action, const gchar *root)
{
	const gchar *keys[] = {"from", "to"};
	const gchar *path_keys[] = {"from_path", "to_path"};
	const gchar *line_keys[] = {"from_line", "to_line"};
	gchar *names[2] = {NULL}, *paths[2] = {NULL};
	guint lines[2] = {0};
	gboolean valid = TRUE;
	for (guint n = 0; n < 2; n++)
	{
		gchar *relative = action_field(action, path_keys[n], 512);
		gint location = g_key_file_get_integer(action, "action", line_keys[n], NULL);
		names[n] = action_field(action, keys[n], 240);
		paths[n] = insight_ai_action_path(root, relative);
		lines[n] = location > 0 && location <= 2000000 ? location : 0;
		valid &= names[n] || (paths[n] && lines[n]);
		g_free(relative);
	}
	if (valid)
		insight_workbench_ai_call_paths((const gchar *const *)names, (const gchar *const *)paths, lines,
			g_key_file_get_boolean(action, "action", "branches", NULL));
	for (guint n = 0; n < 2; n++)
	{
		g_free(names[n]);
		g_free(paths[n]);
	}
	return valid;
}

/* EN: Open action's source below root, then diagram the function containing its line.
 * RU: Открывает исходник action под root и строит диаграмму функции на указанной строке. */
static gboolean open_flow(GKeyFile *action, const gchar *root)
{
	gchar *relative = action_field(action, "at_path", 512);
	gchar *path = insight_ai_action_path(root, relative);
	gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
	gint line = g_key_file_get_integer(action, "action", "at_line", NULL);
	GeanyDocument *doc = NULL;
	if (native && line > 0 && line <= 2000000)
		doc = insight_ai_drafts_project_has(path) ? insight_ai_drafts_open(path) :
			document_open_file(native, FALSE, NULL, NULL);
	gboolean valid = DOC_VALID(doc) && line <= sci_get_line_count(doc->editor->sci);
	if (valid)
	{
		editor_goto_pos(doc->editor, sci_get_position_from_line(doc->editor->sci, line - 1), TRUE);
		insight_workbench_ai_control_flow();
	}
	g_free(relative);
	g_free(path);
	g_free(native);
	return valid;
}

/* EN: Open the class inspector using action's named class and source below root.
 * RU: Открывает инспектор для класса и исходника из action внутри root. */
static gboolean open_class(GKeyFile *action, const gchar *root)
{
	gchar *relative = action_field(action, "path", 512);
	gchar *symbol = action_field(action, "symbol", 240);
	gchar *path = insight_ai_action_path(root, relative);
	gchar *native = path ? g_filename_from_utf8(path, -1, NULL, NULL, NULL) : NULL;
	GeanyDocument *doc = NULL;
	if (native && symbol)
		doc = insight_ai_drafts_project_has(path) ? insight_ai_drafts_open(path) :
			document_open_file(native, FALSE, NULL, NULL);
	if (DOC_VALID(doc))
	{
		InsightClassPage page = INSIGHT_CLASS_ANCESTRY;
		if (g_key_file_get_boolean(action, "action", "show_data", NULL))
			page = INSIGHT_CLASS_DATA;
		else if (g_key_file_get_boolean(action, "action", "show_methods", NULL))
			page = INSIGHT_CLASS_METHODS;
		gchar *member_filter = page != INSIGHT_CLASS_ANCESTRY ? action_field(action, "member_filter", 240) : NULL;
		insight_class_inspector_query(doc, symbol, page, member_filter);
		g_free(member_filter);
	}
	g_free(relative);
	g_free(symbol);
	g_free(path);
	g_free(native);
	return DOC_VALID(doc);
}

/* EN: Show a project graph or report from operation after verifying project and root are still active.
 * RU: Показывает диаграмму или отчёт operation после проверки текущих project и root. */
void insight_ai_project_action(const gchar *project, const gchar *root, const gchar *operation)
{
	gchar *current = app->project ? project_get_base_path() : NULL;
	gboolean same = app->project && project && !g_strcmp0(project, app->project->file_name) &&
		root && !g_strcmp0(root, current);
	g_free(current);
	if (!same)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("The project changed. Start a new source analysis."));
		return;
	}
	GKeyFile *action = g_key_file_new();
	gboolean valid = g_key_file_load_from_data(action, operation, strlen(operation), G_KEY_FILE_NONE, NULL);
	gchar *kind = valid ? action_field(action, "kind", 32) : NULL;
	valid = FALSE;
	if (!g_strcmp0(kind, "call-paths"))
		valid = open_calls(action, root);
	else if (!g_strcmp0(kind, "control-flow"))
		valid = open_flow(action, root);
	else if (!g_strcmp0(kind, "class-inspector"))
		valid = open_class(action, root);
	else if (!g_strcmp0(kind, "relation-graph"))
	{
		const gchar *names[] = {"references", "definitions", "members", "bases", "derived"};
		const guint modes[] = {0, 1, 2, 4, 5};
		gchar *relation = action_field(action, "relation", 24);
		gchar *symbol = action_field(action, "symbol", 240);
		for (guint n = 0; symbol && n < G_N_ELEMENTS(names); n++)
			if (!g_strcmp0(relation, names[n]))
			{
				insight_workbench_ai_relation_graph(symbol, modes[n]);
				valid = TRUE;
				break;
			}
		g_free(relation);
		g_free(symbol);
	}
	else if (!g_strcmp0(kind, "source-graph"))
	{
		insight_ai_source_graph(project, root, action);
		valid = TRUE;
	}
	else if (!g_strcmp0(kind, "search-results"))
		valid = TRUE; /* Rendered alongside the reply in the assistant. */
	else if (!g_strcmp0(kind, "work-report"))
	{
		gchar *start = action_field(action, "start", 10);
		gchar *end = action_field(action, "end", 10);
		if (start && end)
		{
			insight_ai_work_report(project, start, end);
			valid = TRUE;
		}
		g_free(start);
		g_free(end);
	}
	if (!valid)
		ui_set_statusbar(TRUE, "%s", insight_tr("The AI result does not specify a valid project diagram or report."));
	g_free(kind);
	g_key_file_unref(action);
}
