/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Select, compare, name and apply stored source variants from the editor.
 * RU: Выбор, сравнение, именование и применение сохранённых вариантов исходников. */

/* EN: Append label to both selectors in compare. document_id identifies a live tab; snapshot or ref/commit describe stored versions.
 * RU: Добавляет label в оба списка compare. document_id задаёт вкладку, snapshot или ref/commit описывают сохранённую версию. */
static void add_choice(VariantCompare *compare, guint document_id, const gchar *snapshot,
	const gchar *ref, const gchar *commit, const gchar *label)
{
	VariantChoice choice = {.document_id = document_id, .snapshot = snapshot, .ref = ref,
		.commit = g_strdup(commit), .label = g_strdup(label)};
	g_array_append_val(compare->choices, choice);
	for (guint n = 0; n < G_N_ELEMENTS(compare->inputs); n++)
		gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(compare->inputs[n]), label);
}

/* EN: Match the normalized completion key anywhere in iter's label in completion. data is unused.
 * RU: Ищет нормализованный key в любой части подписи iter из completion. data не используется. */
static gboolean variant_completion_match(GtkEntryCompletion *completion, const gchar *key,
	GtkTreeIter *iter, G_GNUC_UNUSED gpointer data)
{
	gchar *label;
	gtk_tree_model_get(gtk_entry_completion_get_model(completion), iter, 0, &label, -1);
	gchar *normalized = g_utf8_normalize(label, -1, G_NORMALIZE_ALL);
	gchar *folded = normalized ? g_utf8_casefold(normalized, -1) : NULL;
	gboolean matched = folded && strstr(folded, key);
	g_free(folded);
	g_free(normalized);
	g_free(label);
	return matched;
}

/* EN: Select iter in combo when model is its completion model. completion is unused.
 * RU: Выбирает iter в combo, если model является её моделью подсказок. completion не используется. */
static gboolean variant_completion_selected(G_GNUC_UNUSED GtkEntryCompletion *completion,
	GtkTreeModel *model, GtkTreeIter *iter, GtkComboBox *combo)
{
	if (model != gtk_combo_box_get_model(combo))
		return FALSE;
	gtk_combo_box_set_active_iter(combo, iter);
	return TRUE;
}

/* EN: Add search suggestions and AI search to the editable input selector.
 * RU: Добавляет подсказки и поиск с ИИ в редактируемый список input. */
static void enable_variant_search(GtkComboBox *input)
{
	GtkEntry *entry = GTK_ENTRY(gtk_bin_get_child(GTK_BIN(input)));
	gtk_entry_set_placeholder_text(entry, insight_tr("Find a variant, date or commit…"));
	insight_ai_search_register(GTK_WIDGET(entry), "Compare source variants", INSIGHT_AI_SEARCH_CHOICES);
	GtkEntryCompletion *completion = gtk_entry_completion_new();
	gtk_entry_completion_set_text_column(completion, 0);
	gtk_entry_completion_set_model(completion, gtk_combo_box_get_model(input));
	gtk_entry_completion_set_match_func(completion, variant_completion_match, NULL, NULL);
	g_signal_connect_object(completion, "match-selected", G_CALLBACK(variant_completion_selected), input, 0);
	gtk_entry_set_completion(entry, completion);
	g_object_unref(completion);
}

/* EN: Return the selected row for combo if its label matches the entry. Typed queries are not selections.
 * RU: Возвращает выбранную строку combo, если её подпись совпадает с полем. Набранный запрос не является выбором. */
static gint variant_active(GtkComboBox *combo)
{
	GtkTreeIter row;
	if (!gtk_combo_box_get_active_iter(combo, &row))
		return -1;
	GtkEntry *entry = GTK_ENTRY(gtk_bin_get_child(GTK_BIN(combo)));
	gchar *label;
	gtk_tree_model_get(gtk_combo_box_get_model(combo), &row, 0, &label, -1);
	gboolean matches = !g_strcmp0(label, gtk_entry_get_text(entry));
	g_free(label);
	return matches ? gtk_combo_box_get_active(combo) : -1;
}

/* EN: Enable Compare in data when both selectors have different values. combo is unused.
 * RU: Включает сравнение в data, когда выбраны разные варианты. combo не используется. */
static void choice_changed(G_GNUC_UNUSED GtkWidget *combo, gpointer data)
{
	VariantCompare *compare = data;
	gint left = variant_active(compare->inputs[0]);
	gint right = variant_active(compare->inputs[1]);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), GTK_RESPONSE_ACCEPT,
		left >= 0 && right >= 0 && left != right);
	const VariantChoice *choice = right >= 0 ? &g_array_index(compare->choices, VariantChoice, right) : NULL;
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), VARIANT_OPEN, choice && choice->ref);
	gtk_dialog_set_response_sensitive(GTK_DIALOG(compare->dialog), VARIANT_NAME, choice && choice->ref);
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

/* EN: Return an owned label for commit of name with its save time in the local time zone.
 * RU: Возвращает подпись коммита commit ветки name со временем сохранения по местному часовому поясу. */
static gchar *revision_label(const gchar *name, const gchar *commit, gint64 time)
{
	GDateTime *date = g_date_time_new_from_unix_local(time);
	gchar *stamp = date ? g_date_time_format(date, "%Y-%m-%d %H:%M:%S") : NULL;
	gchar *label = stamp ? g_strdup_printf("%s [%s · %.12s]", name, stamp, commit) :
		g_strdup_printf("%s [%.12s]", name, commit);
	g_free(stamp);
	g_clear_pointer(&date, g_date_time_unref);
	return label;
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
	const gchar *ref = choice->ref;
	guint first = compare->choices->len;
	for (guint n = 0; n < revisions->len; n++)
	{
		const InsightVariantRevision *revision = revisions->pdata[n];
		gchar *label = revision_label(name, revision->commit, revision->time);
		add_choice(compare, 0, NULL, NULL, revision->commit, label);
		VariantChoice *added = &g_array_index(compare->choices, VariantChoice, compare->choices->len - 1);
		added->revision_branch = ref;
		added->revision_time = revision->time;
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

/* EN: Return ref's display label from history, adding description if it is provided.
 * RU: Возвращает подпись ветки ref из history, добавляя description при наличии. */
static gchar *branch_label(const VariantHistory *history, const gchar *ref, const gchar *description)
{
	gchar *name = variant_name(history, ref);
	if (!description || !*description)
		return name;
	gchar *label = g_strdup_printf("%s · %s", description, name);
	g_free(name);
	return label;
}

/* EN: Refresh labels for ref and its expanded revisions in compare after assigning description in history.
 * RU: Обновляет подписи ref и её показанных версий в compare после задания description в history. */
static void refresh_branch_labels(const VariantHistory *history, VariantCompare *compare,
	const gchar *ref, const gchar *description)
{
	gchar *label = branch_label(history, ref, description);
	for (guint n = 0; n < compare->choices->len; n++)
	{
		VariantChoice *choice = &g_array_index(compare->choices, VariantChoice, n);
		if (choice->ref != ref && choice->revision_branch != ref)
			continue;
		g_free(choice->label);
		choice->label = choice->ref ? g_strdup(label) :
			revision_label(label, choice->commit, choice->revision_time);
		for (guint side = 0; side < G_N_ELEMENTS(compare->inputs); side++)
		{
			GtkComboBoxText *input = GTK_COMBO_BOX_TEXT(compare->inputs[side]);
			gint active = gtk_combo_box_get_active(compare->inputs[side]);
			gtk_combo_box_text_remove(input, n);
			gtk_combo_box_text_insert_text(input, n, choice->label);
			gtk_combo_box_set_active(compare->inputs[side], active);
		}
	}
	g_free(label);
}

/* EN: Edit the selected branch description in compare and save it to history's private Git.
 * RU: Редактирует описание ветки, выбранной в compare, и сохраняет его во внутреннем Git history. */
static void name_branch(const VariantHistory *history, VariantCompare *compare)
{
	gint selected = gtk_combo_box_get_active(compare->inputs[1]);
	VariantChoice *choice = &g_array_index(compare->choices, VariantChoice, selected);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Name variant…"), GTK_WINDOW(compare->dialog),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Save"), GTK_RESPONSE_ACCEPT, NULL);
	g_object_ref(dialog);
	gtk_widget_set_name(dialog, "insight-variant-name-dialog");
	GtkWidget *entry = gtk_entry_new();
	gtk_widget_set_name(entry, "insight-variant-name");
	gtk_entry_set_placeholder_text(GTK_ENTRY(entry), insight_tr("Variant name"));
	gtk_entry_set_max_length(GTK_ENTRY(entry), 80);
	gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
	gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
	gtk_entry_set_text(GTK_ENTRY(entry), choice->description ? choice->description : "");
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_container_set_border_width(GTK_CONTAINER(box), 10);
	gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 4);
	gtk_widget_show_all(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		gchar *description = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(entry))));
		if (!strpbrk(description, "\r\n\t") && insight_variant_git_describe(history->directory, choice->ref, description))
		{
			g_free(choice->description);
			choice->description = g_strdup(description);
			refresh_branch_labels(history, compare, choice->ref, description);
		}
		else
			ui_set_statusbar(TRUE, "%s", insight_tr("Could not save the variant name."));
		g_free(description);
	}
	gtk_widget_destroy(dialog);
	g_object_unref(dialog);
}

/* EN: Open the selectors for history under parent, with any snapshots and the stored branches.
 * RU: Открывает списки версий history в окне parent со снимками и сохранёнными ветками. */
static void show_variants(GtkWidget *parent, const VariantHistory *history)
{
	GPtrArray *branches = insight_variant_git_list(history->directory, history->prefix);
	if (!branches->len && !history->text[0] && !history->text[1])
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("No saved variants for this source."));
		g_ptr_array_unref(branches);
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
		insight_tr("Name variant…"), VARIANT_NAME, insight_tr("Apply variant to source"), VARIANT_APPLY,
		insight_tr("Compare"), GTK_RESPONSE_ACCEPT, NULL);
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
		GtkWidget *input = gtk_combo_box_text_new_with_entry();
		enable_variant_search(GTK_COMBO_BOX(input));
		gtk_widget_set_name(input, names[n]);
		gtk_box_pack_start(GTK_BOX(row), gtk_label_new(insight_tr(labels[n])), FALSE, FALSE, 0);
		gtk_box_pack_start(GTK_BOX(row), input, TRUE, TRUE, 0);
		gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 4);
		compare.inputs[n] = GTK_COMBO_BOX(input);
		g_signal_connect(input, "changed", G_CALLBACK(choice_changed), &compare);
		g_signal_connect(gtk_bin_get_child(GTK_BIN(input)), "changed", G_CALLBACK(choice_changed), &compare);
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
	GHashTable *descriptions = insight_variant_git_descriptions(history->directory, history->prefix);
	for (guint n = 0; n < branches->len; n++)
	{
		const InsightVariantBranch *branch = branches->pdata[n];
		const gchar *ref = branch->ref;
		const gchar *description = g_hash_table_lookup(descriptions, ref);
		gchar *name = branch_label(history, ref, description);
		add_choice(&compare, branch_tab(history, ref), NULL, ref, branch->tip, name);
		g_array_index(compare.choices, VariantChoice, compare.choices->len - 1).description = g_strdup(description);
		g_free(name);
	}
	g_hash_table_unref(descriptions);
	guint count = compare.choices->len;
	guint left = (history->text[0] || history->text[1]) && branches->len >= 2 ? first_variant + 1 : 0;
	guint right = branches->len ? first_variant : count - 1;
	gtk_combo_box_set_active(compare.inputs[0], count ? (gint)left : -1);
	gtk_combo_box_set_active(compare.inputs[1], count >= 2 ? (gint)right : -1);
	choice_changed(NULL, &compare);
	gtk_widget_show_all(compare.dialog);
	gint response;
	while ((response = gtk_dialog_run(GTK_DIALOG(compare.dialog))) == VARIANT_REVISIONS || response == VARIANT_NAME)
	{
		if (response == VARIANT_REVISIONS)
			append_revisions(history, &compare);
		else
			name_branch(history, &compare);
	}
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
		g_free(choice->description);
		g_free(choice->label);
	}
	g_array_unref(compare.choices);
	g_hash_table_unref(compare.expanded);
	g_ptr_array_unref(branches);
	g_object_unref(parent);
}
