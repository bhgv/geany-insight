/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Fork historical snapshots into editable tabs and compare live versions of the same source.
 * RU: Открывает исторические снимки в редактируемых вкладках и сравнивает варианты одного исходника. */
#include "geany.h"
#include "document.h"
#include "filetypes.h"
#include "insight-diff.h"
#include "insight-i18n.h"
#include "insight-source-variants.h"
#include "insight-source-variant-git.h"
#include "insight-ai-change-git.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "utils.h"
#include <string.h>

enum { VARIANT_TEXT_LIMIT = 1024 * 1024 };
static const gchar variant_source_key[] = "insight-variant-source";
enum { VARIANT_OPEN = 1, VARIANT_REVISIONS, VARIANT_FORK, VARIANT_APPLY };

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
	const gchar *snapshot, *ref;
	gchar *commit, *label;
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

/* EN: Append label to both selectors in compare. document_id identifies a live tab; snapshot or ref/commit describe stored versions.
 * RU: Добавляет label в оба списка compare. document_id задаёт вкладку, snapshot или ref/commit описывают сохранённую версию. */
static void add_choice(VariantCompare *compare, guint document_id, const gchar *snapshot,
	const gchar *ref, const gchar *commit, const gchar *label)
{
	VariantChoice choice = {document_id, snapshot, ref, g_strdup(commit), g_strdup(label)};
	g_array_append_val(compare->choices, choice);
	for (guint n = 0; n < G_N_ELEMENTS(compare->inputs); n++)
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(compare->inputs[n]), label);
}

/* EN: Enable Compare in data when both selectors have different values. combo is unused.
 * RU: Включает сравнение в data, когда выбраны разные варианты. combo не используется. */
static void choice_changed(G_GNUC_UNUSED GtkComboBox *combo, gpointer data)
{
	VariantCompare *compare = data;
	gint left = gtk_combo_box_get_active(compare->inputs[0]);
	gint right = gtk_combo_box_get_active(compare->inputs[1]);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), GTK_RESPONSE_ACCEPT,
		left >= 0 && right >= 0 && left != right);
	const VariantChoice *choice = right >= 0 ? &g_array_index(compare->choices, VariantChoice, right) : NULL;
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), VARIANT_OPEN, choice && choice->ref);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), VARIANT_REVISIONS,
		choice && choice->ref && !g_hash_table_contains(compare->expanded, choice->ref));
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), VARIANT_FORK,
		choice && !choice->ref && choice->commit);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), VARIANT_APPLY,
		compare->source_editable && choice && (choice->snapshot || choice->commit));
}

/* EN: Return choice's live text, snapshot or Git object from history, or NULL if unavailable.
 * RU: Возвращает буфер choice, снимок или объект Git из history либо NULL при недоступности. */
static gchar *choice_text(const VariantHistory *history, const VariantChoice *choice)
{
	if (choice->document_id)
	{
		GeanyDocument *doc = document_find_by_id(choice->document_id);
		if (doc)
			return variant_buffer_text(doc);
	}
	return choice->commit ? insight_ai_change_git_show(history->directory, choice->commit, "source") :
		g_strdup(choice->snapshot);
}

/* EN: Apply choice to history's open source as one undoable edit after backing up its current text in Git.
 * RU: Применяет choice к открытому исходнику history одной отменяемой правкой после сохранения буфера в Git. */
static void apply_variant(const VariantHistory *history, const VariantChoice *choice)
{
	GeanyDocument *doc = document_find_by_filename(history->path);
	gchar *text = choice_text(history, choice);
	gchar *current = doc && !doc->readonly ? variant_buffer_text(doc) : NULL;
	if (!current || !text || strlen(text) > VARIANT_TEXT_LIMIT || !g_utf8_validate(text, -1, NULL) ||
		scintilla_send_message(doc->editor->sci, SCI_GETREADONLY, 0, 0))
		ui_set_statusbar(TRUE, "%s", insight_tr("Could not apply the variant to the open source."));
	else if (!strcmp(current, text))
		ui_set_statusbar(FALSE, "%s", insight_tr("No changes."));
	else if (create_variant(history, NULL, current, FALSE))
	{
		ScintillaObject *sci = doc->editor->sci;
		sci_start_undo_action(sci);
		sci_set_text(sci, text);
		sci_end_undo_action(sci);
		document_show_tab(doc);
		gtk_window_present(GTK_WINDOW(main_widgets.window));
		ui_set_statusbar(FALSE, "%s", insight_tr("Variant applied. Previous text saved in a separate branch."));
	}
	g_free(text);
	g_free(current);
}

/* EN: Find an editable tab for ref in history's Git database; return zero if it is closed.
 * RU: Ищет открытую вкладку ветки ref из базы Git history; возвращает ноль, если вкладка закрыта. */
static guint branch_tab(const VariantHistory *history, const gchar *ref)
{
	guint i;
	foreach_document(i)
	{
		VariantDocument *variant = variant_document(documents[i]);
		if (variant && !strcmp(variant->directory, history->directory) && !strcmp(variant->ref, ref))
			return documents[i]->id;
	}
	return 0;
}

/* EN: Append saved checkpoints of compare's selected branch in history to both selectors.
 * RU: Добавляет сохранённые версии выбранной ветки compare из history в оба списка. */
static void append_revisions(const VariantHistory *history, VariantCompare *compare)
{
	gint selected = gtk_combo_box_get_active(compare->inputs[1]);
	const VariantChoice *choice = &g_array_index(compare->choices, VariantChoice, selected);
	GPtrArray *revisions = insight_variant_git_revisions(history->directory, choice->commit);
	if (!revisions->len)
		ui_set_statusbar(TRUE, "%s", insight_tr("Could not open the saved variant."));
	g_hash_table_add(compare->expanded, (gpointer)choice->ref);
	gchar *name = g_strdup(choice->label);
	guint first = compare->choices->len;
	for (guint n = 0; n < revisions->len; n++)
	{
		const gchar *commit = revisions->pdata[n];
		gchar *label = g_strdup_printf("%s [%.*s]", name, 12, commit);
		add_choice(compare, 0, NULL, NULL, commit, label);
		g_free(label);
	}
	if (revisions->len)
		gtk_combo_box_set_active(compare->inputs[1], first);
	if (revisions->len > 1)
		gtk_combo_box_set_active(compare->inputs[0], first + 1);
	choice_changed(NULL, compare);
	g_free(name);
	g_ptr_array_unref(revisions);
}

/* EN: Open the selectors for history under parent, with any snapshots and the stored branches.
 * RU: Открывает списки версий history в окне parent со снимками и сохранёнными ветками. */
static void show_variants(GtkWidget *parent, const VariantHistory *history)
{
	GHashTable *branches = insight_variant_git_list(history->directory, history->prefix);
	if (!g_hash_table_size(branches) && !history->text[0] && !history->text[1])
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("No saved variants for this source."));
		g_hash_table_unref(branches);
		return;
	}
	g_object_ref(parent);
	VariantCompare compare = {0};
	compare.choices = g_array_new(FALSE, FALSE, sizeof(VariantChoice));
	compare.expanded = g_hash_table_new(g_str_hash, g_str_equal);
	compare.dialog = gtk_dialog_new_with_buttons(insight_tr("Compare source variants"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Open selected variant"), VARIANT_OPEN,
		insight_tr("Show branch revisions"), VARIANT_REVISIONS, insight_tr("Fork from revision"), VARIANT_FORK,
		insight_tr("Apply variant to source"), VARIANT_APPLY, insight_tr("Compare"), GTK_RESPONSE_ACCEPT, NULL);
	g_object_ref(compare.dialog);
	gtk_widget_set_name(compare.dialog, "insight-variant-chooser");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(compare.dialog));
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	GtkWidget *source_label = gtk_label_new(history->path);
	gtk_label_set_ellipsize(GTK_LABEL(source_label), PANGO_ELLIPSIZE_MIDDLE);
	gtk_widget_set_tooltip_text(source_label, history->path);
	gtk_box_pack_start(GTK_BOX(box), source_label, FALSE, FALSE, 4);
	const gchar *labels[] = {"Left", "Right"};
	const gchar *names[] = {"insight-variant-left", "insight-variant-right"};
	for (guint n = 0; n < G_N_ELEMENTS(compare.inputs); n++)
	{
		GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
		GtkWidget *input = gtk_combo_box_text_new();
		gtk_widget_set_name(input, names[n]);
		gtk_box_pack_start(GTK_BOX(row), gtk_label_new(insight_tr(labels[n])), FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(row), input, TRUE, TRUE, 0);
		gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 4);
		compare.inputs[n] = GTK_COMBO_BOX(input);
		g_signal_connect(input, "changed", G_CALLBACK(choice_changed), &compare);
	}

	GeanyDocument *original = document_find_by_filename(history->path);
	compare.source_editable = original && !original->readonly;
	if (original)
		add_choice(&compare, original->id, NULL, NULL, NULL, insight_tr("Current editor buffer"));
	if (history->text[0])
		add_choice(&compare, 0, history->text[0], NULL, NULL, insight_tr("Left snapshot"));
	if (history->text[1])
		add_choice(&compare, 0, history->text[1], NULL, NULL, insight_tr("Right snapshot"));

	guint first_variant = compare.choices->len;
	GList *names_in_git = g_list_sort(g_hash_table_get_keys(branches), (GCompareFunc)g_strcmp0);
	for (GList *item = names_in_git; item; item = item->next)
	{
		const gchar *ref = item->data;
		gchar *name = variant_name(history, ref);
		add_choice(&compare, branch_tab(history, ref), NULL, ref, g_hash_table_lookup(branches, ref), name);
		g_free(name);
	}
	g_list_free(names_in_git);
	guint count = compare.choices->len;
	guint left = (history->text[0] || history->text[1]) && count >= first_variant + 2 ? count - 2 : 0;
	gtk_combo_box_set_active(compare.inputs[0], count ? (gint)left : -1);
	gtk_combo_box_set_active(compare.inputs[1], count >= 2 ? (gint)(count - 1) : -1);
	choice_changed(NULL, &compare);
	gtk_widget_show_all(compare.dialog);
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(compare.dialog))) == VARIANT_REVISIONS)
		append_revisions(history, &compare);
	if (response == GTK_RESPONSE_ACCEPT)
	{
		const VariantChoice *a = &g_array_index(compare.choices, VariantChoice,
			gtk_combo_box_get_active(compare.inputs[0]));
		const VariantChoice *b = &g_array_index(compare.choices, VariantChoice,
			gtk_combo_box_get_active(compare.inputs[1]));
		gchar *left_text = choice_text(history, a), *right_text = choice_text(history, b);
		gtk_widget_hide(compare.dialog);
		if (!left_text || !right_text ||
			!insight_diff_compare_variants(main_widgets.window, history->path, left_text, right_text, a->label, b->label))
			ui_set_statusbar(TRUE, "%s", insight_tr(
				"Could not compare the selected variants. Only available UTF-8 text up to 1 MiB is supported."));
		g_free(left_text);
		g_free(right_text);
	}
	if (response == VARIANT_APPLY)
	{
		const VariantChoice *choice = &g_array_index(compare.choices, VariantChoice,
			gtk_combo_box_get_active(compare.inputs[1]));
		gtk_widget_hide(compare.dialog);
		apply_variant(history, choice);
	}
	if (response == VARIANT_OPEN || response == VARIANT_FORK)
	{
		const VariantChoice *choice = &g_array_index(compare.choices, VariantChoice,
			gtk_combo_box_get_active(compare.inputs[1]));
		GeanyDocument *doc = document_find_by_id(choice->document_id);
		gtk_widget_hide(compare.dialog);
		if (doc)
		{
			document_show_tab(doc);
			gtk_window_present(GTK_WINDOW(main_widgets.window));
		}
		else
		{
			gchar *text = choice_text(history, choice);
			if (text && strlen(text) <= VARIANT_TEXT_LIMIT && g_utf8_validate(text, -1, NULL))
			{
				if (response == VARIANT_FORK)
					create_variant(history, choice->commit, text, TRUE);
				else
					open_variant(history, choice->ref, choice->commit, text);
			}
			else
				ui_set_statusbar(TRUE, "%s", insight_tr("Could not open the saved variant."));
			g_free(text);
		}
	}
	gtk_widget_destroy(compare.dialog);
	g_object_unref(compare.dialog);
	for (guint n = 0; n < compare.choices->len; n++)
	{
		VariantChoice *choice = &g_array_index(compare.choices, VariantChoice, n);
		g_free(choice->commit);
		g_free(choice->label);
	}
	g_array_unref(compare.choices);
	g_hash_table_unref(compare.expanded);
	g_hash_table_unref(branches);
	g_object_unref(parent);
}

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
	gchar *canonical = g_canonicalize_filename(doc->file_name, NULL);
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
	history->path = g_canonicalize_filename(path, NULL);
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
