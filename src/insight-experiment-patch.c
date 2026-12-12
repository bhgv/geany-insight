/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Export portable text patches and import them in disposable worktrees before publishing a branch.
 * RU: Экспортирует текстовые патчи и импортирует их во временной копии перед созданием ветки. */
#include "geany.h"
#include "insight-ai-change-git.h"
#include "insight-experiment-advanced.h"
#include "insight-experiment-git.h"
#include "insight-i18n.h"
#include "insight-project-git.h"
#include "ui_utils.h"
#include "../insight/desktop/ai_source_plan.h"
#include <string.h>

enum { PATCH_LIMIT = 8 * 1024 * 1024, PATCH_COMMITS = 64 };

/* EN: Return whether relative is a safe and writable project source name.
 * RU: Проверяет допустимость относительного имени исходника relative. */
static gboolean patch_path(const gchar *relative)
{
	gchar **parts = g_strsplit(relative, "/", -1);
	gboolean valid = strlen(relative) <= 1024;
	for (guint n = 0; valid && parts[n]; n++)
		valid = insight_ai_source_component_valid(parts[n]);
	g_strfreev(parts);
	return valid;
}

/* EN: Ensure range in directory only changes regular Git source files, including intermediate commits.
 * RU: Проверяет, что range в directory меняет только обычные исходники, включая промежуточные коммиты. */
static gboolean regular_series(const gchar *directory, const gchar *range)
{
	const gchar *args[] = {"log", "--format=", "--raw", "--no-renames", "-z", "--max-count=65", range, NULL};
	GSubprocess *child = insight_private_git_spawn(directory, args, G_SUBPROCESS_FLAGS_STDOUT_PIPE |
		G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	GBytes *output = NULL;
	gboolean ok = child && g_subprocess_communicate(child, NULL, NULL, &output, NULL, NULL) &&
		g_subprocess_get_successful(child);
	if (ok)
	{
		gsize size;
		const gchar *bytes = g_bytes_get_data(output, &size);
		for (gsize n = 0; ok && n < size;)
		{
			if (bytes[n] == '\n' || bytes[n] == '\0')
			{
				n++;
				continue;
			}
			const gchar *header = bytes + n;
			const gchar *end = memchr(header, 0, size - n);
			if (!end || end - header < 17 || *header != ':')
			{
				ok = FALSE;
				break;
			}
			gchar **fields = g_strsplit(header + 1, " ", 5);
			ok = g_strv_length(fields) == 5;
			for (guint m = 0; ok && m < 2; m++)
				ok = !strcmp(fields[m], "000000") || !strcmp(fields[m], "100644") || !strcmp(fields[m], "100755");
			g_strfreev(fields);
			n = end - bytes + 1;
			const gchar *path = bytes + n;
			end = n < size ? memchr(path, 0, size - n) : NULL;
			ok = ok && end && g_str_has_prefix(path, "files/") && patch_path(path + 6);
			if (end)
				n = end - bytes + 1;
		}
	}
	g_clear_pointer(&output, g_bytes_unref);
	g_clear_object(&child);
	return ok;
}

/* EN: Check whether data up to size is a UTF-8 mail patch without binary hunks.
 * RU: Проверяет, что data длины size — почтовый патч UTF-8 без двоичных блоков. */
static gboolean text_patch(const gchar *data, gsize size)
{
	if (!data || !size || size > PATCH_LIMIT || memchr(data, 0, size) ||
		!g_utf8_validate(data, size, NULL) || !g_str_has_prefix(data, "From ") ||
		!strstr(data, "\ndiff --git ") || strstr(data, "\nGIT binary patch") ||
		strstr(data, "\nBinary files "))
		return FALSE;
	guint messages = 1;
	for (const gchar *line = strstr(data, "\nFrom "); line; line = strstr(line + 1, "\nFrom "))
		if (++messages > PATCH_COMMITS)
			return FALSE;
	return TRUE;
}

/* EN: Ask which first commit of the experiment through tip to export. base is the branch origin.
 * RU: Запрашивает первый экспортируемый коммит до tip. base — исходная версия ветки. */
static gchar *choose_patch_range(GtkWidget *parent, const gchar *directory, const gchar *base, const gchar *tip)
{
	gchar *range = g_strconcat(base, "..", tip, NULL);
	const gchar *args[] = {"log", "--first-parent", "--max-count=65", "--format=%H%x09%s", range, NULL};
	gchar *log = insight_private_git_run(directory, args, NULL);
	gchar **lines = log ? g_strsplit(g_strchomp(log), "\n", -1) : NULL;
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Export experiment patch…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Choose file…"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_widget_set_name(dialog, "insight-patch-export-range");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkComboBoxText *combo = GTK_COMBO_BOX_TEXT(gtk_combo_box_text_new());
	guint count = 0;
	for (; lines && lines[count] && *lines[count] && count < PATCH_COMMITS; count++)
	{
		gchar *tab = strchr(lines[count], '\t');
		if (!tab)
			break;
		*tab = '\0';
		gchar *label = g_strdup_printf("%.12s · %s", lines[count], tab + 1);
		gtk_combo_box_text_append(combo, lines[count], label);
		g_free(label);
	}
	gtk_combo_box_set_active(GTK_COMBO_BOX(combo), count ? (gint)count - 1 : -1);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT, count != 0);
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("Export from the selected commit through the branch tip.")),
		FALSE, FALSE, 8);
	gtk_box_pack_start(GTK_BOX(box), GTK_WIDGET(combo), FALSE, FALSE, 8);
	gtk_widget_show_all(dialog);
	gchar *selected = gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT ?
		g_strdup(gtk_combo_box_get_active_id(GTK_COMBO_BOX(combo))) : NULL;
	gtk_widget_destroy(dialog);
	g_strfreev(lines);
	g_free(log);
	g_free(range);
	if (!selected)
		return NULL;
	gchar *result = g_strconcat(selected, "^..", tip, NULL);
	g_free(selected);
	return result;
}

/* EN: Read no more than PATCH_LIMIT bytes of directory's Git output for args.
 * RU: Читает до PATCH_LIMIT байт вывода Git directory для args. */
static gchar *bounded_patch(const gchar *directory, const gchar *const *args)
{
	GSubprocess *child = insight_private_git_spawn(directory, args,
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	if (!child)
		return NULL;
	gchar *patch = g_malloc(PATCH_LIMIT + 2);
	gsize length = 0;
	gboolean read = g_input_stream_read_all(g_subprocess_get_stdout_pipe(child), patch, PATCH_LIMIT + 1,
		&length, NULL, NULL) && length <= PATCH_LIMIT;
	if (!read)
		g_subprocess_force_exit(child);
	gboolean ok = g_subprocess_wait_check(child, NULL, NULL) && read;
	g_object_unref(child);
	if (ok)
		patch[length] = '\0';
	else
		g_clear_pointer(&patch, g_free);
	return patch;
}

/* EN: Save a standard Git format-patch series selected from experiment in directory under parent.
 * RU: Сохраняет стандартную серию Git format-patch из experiment в directory через окно parent. */
void insight_experiment_export_patch(GtkWidget *parent, const gchar *directory, const gchar *experiment)
{
	GKeyFile *record = insight_experiment_load(directory, "experiment-records", experiment);
	gchar *base = record ? g_key_file_get_string(record, "experiment", "base", NULL) : NULL;
	gchar *tip = insight_experiment_tip(directory, experiment);
	gchar *range = insight_private_git_object_id(base) && insight_private_git_object_id(tip) ?
		choose_patch_range(parent, directory, base, tip) : NULL;
	if (range)
	{
		const gchar *args[] = {"format-patch", "--stdout", "--no-binary", "--stat", "--no-signature", range,
			"--", "files", NULL};
		gchar *patch = regular_series(directory, range) ? bounded_patch(directory, args) : NULL;
		if (patch && text_patch(patch, strlen(patch)))
		{
			GtkWidget *chooser = gtk_file_chooser_dialog_new(insight_tr("Export experiment patch…"), GTK_WINDOW(parent),
				GTK_FILE_CHOOSER_ACTION_SAVE, insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Save"),
				GTK_RESPONSE_ACCEPT, NULL);
			gtk_widget_set_name(chooser, "insight-patch-export-file");
			gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(chooser), "experiment.patch");
			gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(chooser), TRUE);
			if (gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT)
			{
				GFile *file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(chooser));
				GError *error = NULL;
				if (file && g_file_replace_contents(file, patch, strlen(patch), NULL, FALSE, G_FILE_CREATE_NONE,
					NULL, NULL, &error))
					ui_set_statusbar(FALSE, "%s", insight_tr("Experiment patch exported."));
				else if (error)
					ui_set_statusbar(TRUE, "%s", error->message);
				g_clear_error(&error);
				g_clear_object(&file);
			}
			gtk_widget_destroy(chooser);
		}
		else
			ui_set_statusbar(TRUE, "%s", insight_tr("The selected commits cannot be exported as a text patch."));
		g_free(patch);
	}
	g_free(range);
	g_free(tip);
	g_free(base);
	g_clear_pointer(&record, g_key_file_unref);
}

/* EN: Read no more than PATCH_LIMIT bytes from file and validate its UTF-8 patch format.
 * RU: Читает до PATCH_LIMIT байт из file и проверяет формат патча UTF-8. */
static gchar *read_patch(GFile *file)
{
	GFileInputStream *stream = file ? g_file_read(file, NULL, NULL) : NULL;
	if (!stream)
		return NULL;
	gsize length = 0;
	gchar *contents = g_malloc(PATCH_LIMIT + 2);
	gboolean read = g_input_stream_read_all(G_INPUT_STREAM(stream), contents, PATCH_LIMIT + 1, &length, NULL, NULL);
	g_object_unref(stream);
	contents[length] = '\0';
	if (!read || !text_patch(contents, length))
		g_clear_pointer(&contents, g_free);
	return contents;
}

/* EN: Apply contents in a temporary checkout of base in directory and return the new branch id.
 * RU: Применяет contents во временной копии base из directory и возвращает ID новой ветки. */
static gchar *import_series(const gchar *directory, const gchar *base, const gchar *name, const gchar *contents)
{
	gchar *id = g_uuid_string_random();
	gchar *tree = insight_experiment_worktree(directory, id, TRUE);
	gchar *patch = g_build_filename(directory, id, NULL);
	gchar *imported = NULL;
	if (insight_experiment_checkout(directory, id, base))
	{
		const gchar *args[] = {"-c", "user.name=Geany Insight", "-c", "user.email=experiments@localhost",
			"-c", "commit.gpgSign=false", "-c", "am.threeWay=false", "am", "--no-3way", "--keep-cr",
			"--", patch, NULL};
		gchar *result = g_file_set_contents(patch, contents, -1, NULL) ?
			insight_experiment_worktree_run(directory, tree, args) : NULL;
		const gchar *rev[] = {"rev-parse", "--verify", "HEAD", NULL};
		gchar *tip = result ? insight_experiment_worktree_run(directory, tree, rev) : NULL;
		if (tip)
		{
			g_strstrip(tip);
			gchar *range = g_strconcat(base, "..", tip, NULL);
			const gchar *count_args[] = {"rev-list", "--count", range, NULL};
			gchar *count = insight_private_git_run(directory, count_args, NULL);
			guint64 sections = count ? g_ascii_strtoull(count, NULL, 10) : 0;
			if (sections && sections <= PATCH_COMMITS && regular_series(directory, range))
				imported = insight_experiment_create_from(directory, name, tip, base);
			g_free(count);
			g_free(range);
		}
		g_free(tip);
		g_free(result);
		insight_experiment_remove_checkout(directory, id);
	}
	GFile *pending = g_file_new_for_path(patch);
	g_file_delete(pending, NULL, NULL);
	g_object_unref(pending);
	g_free(patch);
	g_free(tree);
	g_free(id);
	return imported;
}

/* EN: Choose a patch to import from parent into a new branch in directory. Return its ID or NULL.
 * RU: Выбирает в parent патч для новой ветки в directory. Возвращает ID либо NULL. */
gchar *insight_experiment_import_patch(GtkWidget *parent, const gchar *directory)
{
	GtkWidget *chooser = gtk_file_chooser_dialog_new(insight_tr("Import experiment patch…"), GTK_WINDOW(parent),
		GTK_FILE_CHOOSER_ACTION_OPEN, insight_tr("Cancel"), GTK_RESPONSE_CANCEL, insight_tr("Import"), GTK_RESPONSE_ACCEPT, NULL);
	gtk_window_set_modal(GTK_WINDOW(chooser), TRUE);
	gtk_widget_set_name(chooser, "insight-patch-import-file");
	GFile *file = gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT ?
		gtk_file_chooser_get_file(GTK_FILE_CHOOSER(chooser)) : NULL;
	gtk_widget_destroy(chooser);
	if (!file)
		return NULL;
	gchar *contents = read_patch(file);
	gchar *name = g_file_get_basename(file);
	insight_project_git_flush();
	gchar *base = insight_experiment_tip(directory, NULL);
	gchar *branch = contents && base ? import_series(directory, base, name, contents) : NULL;
	if (!branch)
		ui_set_statusbar(TRUE, "%s", insight_tr("The text patch does not apply to the saved project snapshot."));
	g_free(base);
	g_free(name);
	g_free(contents);
	g_object_unref(file);
	return branch;
}
