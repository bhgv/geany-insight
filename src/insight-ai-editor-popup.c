/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Opens the source assistant with the selected text or the right-clicked identifier, or opens the source variant chooser.
 * RU: Открывает ИИ-помощник с выделенным текстом или словом под правой кнопкой или открывает выбор вариантов исходника. */
#include "geany.h"
#include "app.h"
#include "document.h"
#include "editor.h"
#include "geanyobject.h"
#include "insight-ai.h"
#include "insight-ai-workspace.h"
#include "insight-editor-ai.h"
#include "insight-i18n.h"
#include "insight-source-variants.h"
#include "insight-workbench.h"
#include "../insight/desktop/project_db.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"

typedef struct
{
	guint document;
	gint position;
} PopupSource;

/* EN: Remember doc and position for item, the editor context action. object and word are unused.
 * RU: Запоминает doc и position для контекстной команды item. object и word не используются. */
static void popup_position(G_GNUC_UNUSED GObject *object, G_GNUC_UNUSED const gchar *word,
	gint position, GeanyDocument *doc, gpointer item)
{
	PopupSource *source = g_object_get_data(G_OBJECT(item), "insight-ai-popup-source");
	source->document = DOC_VALID(doc) ? doc->id : 0;
	source->position = position;
	gtk_widget_set_sensitive(GTK_WIDGET(item), DOC_VALID(doc));
}

/* EN: Open the assistant for the clicked source from item. data is unused.
 * RU: Открывает помощник для исходника из item. data не используется. */
static void open_selection(GtkMenuItem *item, G_GNUC_UNUSED gpointer data)
{
	const PopupSource *source = g_object_get_data(G_OBJECT(item), "insight-ai-popup-source");
	GeanyDocument *doc = document_get_current();
	if (!DOC_VALID(doc))
		return;
	ScintillaObject *sci = doc->editor->sci;
	gint start = sci_get_selection_start(sci);
	gint end = sci_get_selection_end(sci);
	if (start == end)
	{
		gint at = source->document == doc->id && source->position >= 0 ?
			MIN(source->position, sci_get_length(sci)) : sci_get_current_position(sci);
		start = SSM(sci, SCI_WORDSTARTPOSITION, at, TRUE);
		end = SSM(sci, SCI_WORDENDPOSITION, at, TRUE);
	}
	if (end - start > 12000)
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("The source selection for the AI prompt is limited to 12 KB."));
		return;
	}
	gchar *fragment = end > start ? sci_get_contents_range(sci, start, end) : g_strdup("");
	if (!g_utf8_validate(fragment, end - start, NULL))
	{
		g_free(fragment);
		ui_set_statusbar(TRUE, "%s", insight_tr("Select UTF-8 source text for the AI prompt."));
		return;
	}
	const gchar *filename = doc->file_name ? doc->file_name : insight_tr("Untitled");
	gint line = sci_get_line_from_position(sci, start) + 1;
	gchar *root = app->project ? project_get_base_path() : NULL;
	gchar *relative = root && doc->file_name ? insight_ai_workspace_relative(root, doc->file_name) : NULL;
	gchar *context = g_strdup_printf("%s:%d", relative ? relative : filename, line);
	gchar *question = *fragment ? g_strdup_printf("~~~\n%s\n~~~\n\n", fragment) : g_strdup("");
	if (relative)
		insight_ai_open_project_selection(doc->file_name, context, question);
	else if (strlen(question) <= 4096)
		insight_editor_ai_open_diagnostics(NULL, 0, context, question);
	else
	{
		gchar *full_context = g_strconcat(context, "\n\n", fragment, NULL);
		insight_editor_ai_open_diagnostics(NULL, 0, full_context, "");
		g_free(full_context);
	}
	g_free(question);
	g_free(context);
	g_free(relative);
	g_free(root);
	g_free(fragment);
}

/* EN: Return whether doc belongs to the active project and has an absolute source path.
 * RU: Проверяет, входит ли doc в открытый проект и имеет ли абсолютный путь к исходнику. */
static gboolean source_has_project(GeanyDocument *doc)
{
	return DOC_VALID(doc) && app->project && doc->file_name && g_path_is_absolute(doc->file_name) &&
		insight_workbench_path_in_project(doc->file_name);
}

/* EN: Make item available for a project source doc. object, word and position are unused.
 * RU: Включает item для исходника doc в проекте. object, word и position не используются. */
static void variants_menu_update(G_GNUC_UNUSED GObject *object, G_GNUC_UNUSED const gchar *word,
	G_GNUC_UNUSED gint position, GeanyDocument *doc, gpointer item)
{
	gtk_widget_set_sensitive(GTK_WIDGET(item), source_has_project(doc));
}

/* EN: Compare or fork the active editor source depending on data. item is unused.
 * RU: Сравнивает или создаёт вариант активного исходника по data. item не используется. */
static void open_source_variants(G_GNUC_UNUSED GtkMenuItem *item, gpointer data)
{
	GeanyDocument *doc = document_get_current();
	if (source_has_project(doc))
	{
		gchar *directory = insight_project_db_history_path(app->configdir, app->project->file_name);
		insight_source_variants_from_editor(directory, doc, GPOINTER_TO_INT(data));
		g_free(directory);
	}
}

/* EN: Install a context command with label and widget name. fork chooses between branching and comparison.
 * RU: Добавляет контекстную команду с подписью label и именем name. fork задаёт ветвление или сравнение. */
static void append_variant_command(const gchar *label, const gchar *name, gboolean fork)
{
	GtkWidget *item = insight_ai_menu_item(label);
	gtk_widget_set_name(item, name);
	g_signal_connect_object(geany_object, "update-editor-menu", G_CALLBACK(variants_menu_update), item, 0);
	g_signal_connect(item, "activate", G_CALLBACK(open_source_variants), GINT_TO_POINTER(fork));
	gtk_menu_shell_append(GTK_MENU_SHELL(main_widgets.editor_menu), item);
	gtk_widget_show(item);
}

/* EN: Install source-assistant and variant commands in the native editor context menu.
 * RU: Добавляет вызов помощника и варианты исходника в контекстное меню редактора. */
void insight_ai_editor_popup_init(void)
{
	GtkWidget *item = insight_ai_menu_item("Open in AI Assistant…");
	gtk_widget_set_name(item, "insight-ai-open-source-popup");
	g_object_set_data_full(G_OBJECT(item), "insight-ai-popup-source", g_new0(PopupSource, 1), g_free);
	g_signal_connect_object(geany_object, "update-editor-menu", G_CALLBACK(popup_position), item, 0);
	g_signal_connect(item, "activate", G_CALLBACK(open_selection), NULL);
	gtk_menu_shell_append(GTK_MENU_SHELL(main_widgets.editor_menu), item);
	gtk_widget_show_all(item);

	append_variant_command("Create variant from editor buffer", "insight-source-fork-popup", TRUE);
	append_variant_command("Compare variants…", "insight-source-variants-popup", FALSE);
}
