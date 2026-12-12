/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Fork historical snapshots into editable tabs and compare live versions of the same source.
 * RU: Открывает исторические снимки в редактируемых вкладках и сравнивает варианты одного исходника. */
#include "../insight/desktop/glib_compat.h"
#include "geany.h"
#include "document.h"
#include "filetypes.h"
#include "insight-diff.h"
#include "insight-i18n.h"
#include "insight-source-variants.h"
#include "insight-ai-search.h"
#include "insight-source-variant-git.h"
#include "insight-ai-change-git.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "utils.h"
#include <string.h>

enum { VARIANT_TEXT_LIMIT = 1024 * 1024 };
static const gchar variant_source_key[] = "insight-variant-source";
enum { VARIANT_OPEN = 1, VARIANT_REVISIONS, VARIANT_FORK, VARIANT_APPLY, VARIANT_NAME };

typedef struct
{
	gchar *directory, *path, *prefix, *text[2], *parents[2];
} VariantHistory;

typedef struct
{
	gchar *directory, *ref, *commit;
} VariantDocument;

typedef struct
{
	guint document_id;
	const gchar *snapshot, *ref, *revision_branch;
	gchar *commit, *label, *description;
	gint64 revision_time;
} VariantChoice;

typedef struct
{
	GtkWidget *dialog;
	GtkComboBox *inputs[2];
	GArray *choices;
	GHashTable *expanded;
	gboolean source_editable;
} VariantCompare;

/* EN: Release the history in data, including its source path and both snapshots.
 * RU: Освобождает историю data, путь исходника и оба снимка. */
static void free_history(gpointer data)
{
	VariantHistory *history = data;
	g_free(history->path);
	g_free(history->directory);
	g_free(history->prefix);
	for (guint n = 0; n < G_N_ELEMENTS(history->text); n++)
	{
		g_free(history->text[n]);
		g_free(history->parents[n]);
	}
	g_free(history);
}

/* EN: Free the Git branch state attached to an editor tab in data.
 * RU: Освобождает состояние ветки Git, привязанное к вкладке, из data. */
static void free_variant_document(gpointer data)
{
	VariantDocument *variant = data;
	g_free(variant->directory);
	g_free(variant->ref);
	g_free(variant->commit);
	g_free(variant);
}

/* EN: Return the live branch state for doc while it is a variant tab. Exported tabs use normal file saves.
 * RU: Возвращает состояние ветки doc, пока это вкладка варианта. Экспортированные вкладки сохраняются как файлы. */
static VariantDocument *variant_document(GeanyDocument *doc)
{
	if (!doc->file_name || g_path_is_absolute(doc->file_name))
		return NULL;
	return g_object_get_data(G_OBJECT(doc->editor->sci), variant_source_key);
}

/* EN: Return an owned name for ref of the source in history.
 * RU: Возвращает выделенное имя ветки ref для исходника из history. */
static gchar *variant_name(const VariantHistory *history, const gchar *ref)
{
	gchar *basename = g_path_get_basename(history->path);
	const gchar *id = ref + strlen(history->prefix);
	gchar *name = g_str_has_prefix(id, "backup-") ?
		g_strdup_printf("%.15s-%s", id, basename) : g_strdup_printf("variant-%.8s-%s", id, basename);
	g_free(basename);
	return name;
}

/* EN: Display text from commit on ref in a new editable tab for history.
 * RU: Показывает text коммита commit ветки ref в новой редактируемой вкладке history. */
static void open_variant(const VariantHistory *history, const gchar *ref, const gchar *commit, const gchar *text)
{
	gchar *name = variant_name(history, ref);
	GeanyDocument *doc = document_new_file(name, filetypes_detect_from_file(history->path), NULL);
	ScintillaObject *sci = doc->editor->sci;
	sci_set_undo_collection(sci, FALSE);
	sci_set_text(sci, text);
	sci_set_eol_mode(sci, utils_get_line_endings(text, strlen(text)));
	sci_set_undo_collection(sci, TRUE);
	sci_empty_undo_buffer(sci);
	document_set_encoding(doc, "UTF-8");
	VariantDocument *variant = g_new0(VariantDocument, 1);
	variant->directory = g_strdup(history->directory);
	variant->ref = g_strdup(ref);
	variant->commit = g_strdup(commit);
	g_object_set_data_full(G_OBJECT(sci), variant_source_key, variant, free_variant_document);
	sci_set_savepoint(sci);
	document_set_text_changed(doc, FALSE);
	document_show_tab(doc);
	gtk_window_present(GTK_WINDOW(main_widgets.window));
	g_free(name);
}

/* EN: Create a branch in history from parent and text, opening it if open is TRUE. Return FALSE on Git failure.
 * RU: Создаёт ветку в history из parent и text и открывает её, если open равно TRUE. Возвращает FALSE при сбое Git. */
static gboolean create_variant(const VariantHistory *history, const gchar *parent, const gchar *text, gboolean open)
{
	gchar *id = g_uuid_string_random();
	gchar *ref = g_strconcat(history->prefix, open ? "" : "backup-", id, NULL);
	gchar *commit = insight_variant_git_commit(history->directory, ref, parent, NULL, text);
	gboolean saved = commit != NULL;
	if (saved && open)
		open_variant(history, ref, commit, text);
	if (!saved)
		ui_set_statusbar(TRUE, "%s", insight_tr("Could not save the variant in project Git."));
	g_free(commit);
	g_free(ref);
	g_free(id);
	return saved;
}

/* EN: Fork the snapshot selected by button in data's history into a new private branch.
 * RU: Создаёт отдельную ветку из снимка по кнопке button в истории data. */
static void fork_snapshot(GtkButton *button, gpointer data)
{
	const VariantHistory *history = data;
	guint side = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "insight-variant-side"));
	create_variant(history, history->parents[side], history->text[side], TRUE);
}

/* EN: Copy doc's UTF-8 editor text. Return NULL if it contains NUL or exceeds the comparison limit.
 * RU: Копирует текст UTF-8 из doc. Возвращает NULL при наличии NUL или превышении лимита. */
static gchar *variant_buffer_text(GeanyDocument *doc)
{
	ScintillaObject *sci = doc->editor->sci;
	gint length = sci_get_length(sci);
	if (length > VARIANT_TEXT_LIMIT)
		return NULL;
	gchar *text = sci_get_contents(sci, length + 1);
	if (strlen(text) != (gsize)length || !g_utf8_validate(text, length, NULL))
		g_clear_pointer(&text, g_free);
	return text;
}

/* EN: Handle Save on doc if it is a variant. Return TRUE for handled requests and set saved on success.
 * force allows an unchanged save. A failed or conflicting Git write leaves the tab dirty.
 * RU: Обрабатывает сохранение варианта doc. Возвращает TRUE для обработанных запросов и выставляет saved при успехе.
 * force разрешает сохранение без изменений. При сбое или конфликте Git вкладка остаётся несохранённой. */
gboolean insight_source_variant_save(GeanyDocument *doc, gboolean force, gboolean *saved)
{
	VariantDocument *variant = variant_document(doc);
	if (!variant)
		return FALSE;
	*saved = FALSE;
	if ((!force && !doc->changed) || doc->readonly)
		return TRUE;
	gchar *text = variant_buffer_text(doc);
	gchar *tip = text ? insight_variant_git_commit(variant->directory, variant->ref,
		variant->commit, variant->commit, text) : NULL;
	g_free(text);
	if (tip)
	{
		g_free(variant->commit);
		variant->commit = tip;
		sci_set_savepoint(doc->editor->sci);
		document_set_text_changed(doc, FALSE);
		ui_set_statusbar(FALSE, "%s", insight_tr("Variant saved in project Git."));
		*saved = TRUE;
	}
	else
		ui_set_statusbar(TRUE, "%s", insight_tr("Could not save the variant in project Git."));
	return TRUE;
}

#include "insight-source-variant-chooser.inc"

/* EN: Open the history in data from its comparison button.
 * RU: Открывает историю data по кнопке button окна сравнения. */
static void compare_variants(GtkButton *button, gpointer data)
{
	show_variants(gtk_widget_get_toplevel(GTK_WIDGET(button)), data);
}

/* EN: Open doc's stored branches in directory, or create one from its live text when fork is TRUE.
 * RU: Открывает ветки doc из directory или создаёт ветку из текущего текста, если fork равно TRUE. */
void insight_source_variants_from_editor(const gchar *directory, GeanyDocument *doc, gboolean fork)
{
	gchar *canonical = insight_canonicalize_filename(doc->file_name, NULL);
	gchar *prefix = insight_variant_git_prefix(canonical);
	VariantHistory history = {.directory = g_strdup(directory), .path = canonical, .prefix = prefix};
	if (fork)
	{
		gchar *text = variant_buffer_text(doc);
		if (text)
			create_variant(&history, NULL, text, TRUE);
		else
			ui_set_statusbar(TRUE, "%s", insight_tr("Could not save the variant in project Git."));
		g_free(text);
	}
	else
		show_variants(main_widgets.window, &history);
	g_free(history.directory);
	g_free(prefix);
	g_free(canonical);
}

/* EN: Add editable variant actions to diff for absolute path in directory. before/after are optional texts and their commits are before_tip/after_tip.
 * RU: Добавляет в diff команды создания вариантов для абсолютного пути path в directory. before/after — снимки, before_tip/after_tip — их коммиты. */
void insight_source_variants_attach(GtkWidget *diff, const gchar *directory, const gchar *path,
	const gchar *before, const gchar *after, const gchar *before_tip, const gchar *after_tip)
{
	if (!diff || !directory || !path || !g_path_is_absolute(path) || (!before && !after))
		return;
	GtkWidget *bar = g_object_get_data(G_OBJECT(diff), "insight-diff-history-actions");
	VariantHistory *history = g_new0(VariantHistory, 1);
	history->path = insight_canonicalize_filename(path, NULL);
	history->directory = g_strdup(directory);
	history->prefix = insight_variant_git_prefix(history->path);
	history->parents[0] = g_strdup(before_tip);
	history->parents[1] = g_strdup(after_tip);
	history->text[0] = g_strdup(before);
	history->text[1] = g_strdup(after);
	g_object_set_data_full(G_OBJECT(diff), "insight-variant-history", history, free_history);
	const gchar *labels[] = {"Fork left into editor", "Fork right into editor"};
	const gchar *names[] = {"insight-variant-fork-left", "insight-variant-fork-right"};
	for (guint n = 0; n < G_N_ELEMENTS(history->text); n++)
	{
		GtkWidget *button = gtk_button_new_with_label(insight_tr(labels[n]));
		gtk_widget_set_name(button, names[n]);
		gtk_widget_set_sensitive(button, history->text[n] != NULL);
		g_object_set_data(G_OBJECT(button), "insight-variant-side", GUINT_TO_POINTER(n));
		g_signal_connect(button, "clicked", G_CALLBACK(fork_snapshot), history);
		gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
		gtk_widget_show(button);
	}
	GtkWidget *button = gtk_button_new_with_label(insight_tr("Compare variants…"));
	gtk_widget_set_name(button, "insight-variant-compare");
	g_signal_connect(button, "clicked", G_CALLBACK(compare_variants), history);
	gtk_box_pack_start(GTK_BOX(bar), button, FALSE, FALSE, 0);
	gtk_widget_show(button);
	gtk_widget_show(bar);
}
