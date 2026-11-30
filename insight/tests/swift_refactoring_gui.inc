/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Checks Swift rename preflight, exact Undo and bidirectional call hierarchy in Geany.
 * RU: Проверяет предпросмотр переименования, точную отмену и двустороннюю иерархию Swift в Geany. */

static const gchar refactor_model[] =
	"public struct Counter {\r\n"
	"    /* 🦉 */ public func score(scale: Int) -> Int { scale * 2 }\r\n"
	"}\r\n"
	"public struct OtherCounter {\r\n"
	"    public func score(scale: Int) -> Int { scale * 3 }\r\n"
	"}\r\n";
static const gchar refactor_usage[] =
	"public func relay() -> Int {\n"
	"    let counter = Counter()\n"
	"    // score should stay in this comment.\n"
	"    return \"🦉\".count + counter.score(scale: 2) + counter.score(scale: 3)\n"
	"}\n"
	"public func cycle(_ depth: Int) -> Int {\n"
	"    if depth > 0 { return cycle(depth - 1) + relay() }\n"
	"    return OtherCounter().score(scale: 1) + relay()\n"
	"}\n";
static const gchar overlay[] = "// An unsaved editor change.\n";

enum
{
	REFACTOR_START,
	REFACTOR_READY,
	REFACTOR_DISK_PREVIEW,
	REFACTOR_EDIT_PREVIEW,
	REFACTOR_APPLY_PREVIEW,
	REFACTOR_CALLERS,
	REFACTOR_RECURSION,
	REFACTOR_CALLEES
};

static GtkWidget *rename_dialog;
static GtkTreeView *calls;

/* EN: Find the rename dialog among Geany's top-level windows.
 * RU: Находит диалог переименования среди окон Geany. */
static GtkWidget *find_rename(void)
{
	GList *windows = gtk_window_list_toplevels();
	GtkWidget *answer = NULL;
	for (GList *item = windows; item && !answer; item = item->next)
	{
		GtkWidget *widget = item->data;
		if (g_str_equal(gtk_widget_get_name(widget), "insight-swift-rename-dialog"))
			answer = widget;
	}
	g_list_free(windows);
	return answer;
}

/* EN: Open the native rename dialog and prepare the score call in text.
 * RU: Открывает диалог переименования и подготавливает вызов score в text. */
static void open_rename(const gchar *text)
{
	caret(origin, text, "counter.score", strlen("counter.sc"));
	command("insight-swift-rename-symbol");
	rename_dialog = find_rename();
	g_assert_nonnull(rename_dialog);
	retry_after = g_get_monotonic_time() + G_TIME_SPAN_SECOND;
}

/* EN: Return the identified dialog button using the named widget id.
 * RU: Возвращает кнопку диалога по идентификатору id. */
static GtkWidget *rename_button(const gchar *id)
{
	GtkWidget *button = named(rename_dialog, id);
	g_assert_true(GTK_IS_BUTTON(button));
	return button;
}

/* EN: Wait for the workspace index and return true with all three exact
 * rename edits in the real preview table.
 * RU: Ждёт индекса проекта и возвращает true при наличии трёх точных
 * правок в штатной таблице предпросмотра. */
static gboolean rename_preview_ready(void)
{
	GtkWidget *entry = named(rename_dialog, "insight-swift-rename-name");
	GtkWidget *preview = rename_button("insight-swift-rename-preview");
	GtkWidget *apply = rename_button("insight-swift-rename-apply");
	const gchar *status = gtk_label_get_text(GTK_LABEL(named(rename_dialog, "insight-swift-rename-status")));
	if (!gtk_widget_get_sensitive(entry) && !g_str_equal(status, "Preparing Swift rename…") && retry())
	{
		gchar *text = sci_get_contents(origin->editor->sci, -1);
		open_rename(text);
		g_free(text);
		return FALSE;
	}
	if (gtk_widget_get_sensitive(entry) && g_str_equal(gtk_entry_get_text(GTK_ENTRY(entry)), "score(scale:)"))
		gtk_entry_set_text(GTK_ENTRY(entry), "points");
	GtkTreeView *tree = GTK_TREE_VIEW(named(rename_dialog, "insight-swift-rename-edits"));
	GtkTreeModel *model = gtk_tree_view_get_model(tree);
	if (!gtk_widget_get_sensitive(apply) || gtk_tree_model_iter_n_children(model, NULL) != 3)
	{
		if (gtk_widget_get_sensitive(preview) && retry())
			gtk_button_clicked(GTK_BUTTON(preview));
		return FALSE;
	}
	guint declaration = 0, references = 0;
	GtkTreeIter row;
	for (gboolean valid = gtk_tree_model_get_iter_first(model, &row); valid;
		valid = gtk_tree_model_iter_next(model, &row))
	{
		gchar *file = NULL, *before = NULL, *after = NULL;
		guint line = 0, column = 0;
		gtk_tree_model_get(model, &row, 0, &file, 1, &line, 2, &column, 3, &before, 4, &after, -1);
		g_assert_cmpstr(before, ==, "score");
		g_assert_cmpstr(after, ==, "points");
		if (g_str_has_suffix(file, "Counter.swift"))
		{
			g_assert_cmpuint(line, ==, 2);
			g_assert_cmpuint(column, ==, 25);
			declaration++;
		}
		else
		{
			g_assert_true(g_str_has_suffix(file, "Measure.swift"));
			g_assert_cmpuint(line, ==, 4);
			g_assert_true(column == 32 || column == 58);
			references++;
		}
		g_free(file);
		g_free(before);
		g_free(after);
	}
	g_assert_cmpuint(declaration, ==, 1);
	g_assert_cmpuint(references, ==, 2);
	return TRUE;
}

/* EN: Compare the actual text in doc's editor with expected.
 * RU: Сравнивает фактический текст редактора doc с expected. */
static void assert_buffer(GeanyDocument *doc, const gchar *expected)
{
	g_assert_true(DOC_VALID(doc));
	gchar *text = sci_get_contents(doc->editor->sci, -1);
	g_assert_cmpstr(text, ==, expected);
	g_free(text);
}

/* EN: Compare the on-disk text at path with expected.
 * RU: Сравнивает текст на диске по path с expected. */
static void assert_file(const gchar *path, const gchar *expected)
{
	gchar *text = NULL;
	g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
	g_assert_cmpstr(text, ==, expected);
	g_free(text);
}

/* EN: Replace only the first occurrence of before in text by after. The caller
 * owns the result.
 * RU: Заменяет в text только первое вхождение before на after. Вызывающий владеет результатом. */
static gchar *replace_first(const gchar *text, const gchar *before, const gchar *after)
{
	const gchar *match = strstr(text, before);
	g_assert_nonnull(match);
	GString *result = g_string_new_len(text, match - text);
	g_string_append(result, after);
	g_string_append(result, match + strlen(before));
	return g_string_free(result, FALSE);
}

/* EN: Check buffer-only application, including unsaved text, emoji, CRLF and
 * unrelated symbols. Undo separately in both affected buffers.
 * RU: Проверяет правки только в буферах, включая несохранённый текст, эмодзи,
 * CRLF и одноимённые символы. Отменяет изменения отдельно в обоих буферах. */
static void verify_applied_rename(void)
{
	GeanyDocument *definition = document_find_by_filename(model_path);
	gchar *before = g_strconcat(refactor_usage, overlay, NULL);
	gchar *first = replace_first(before, "counter.score", "counter.points");
	gchar *expected_use = replace_first(first, "counter.score", "counter.points");
	gchar *expected_model = replace_first(refactor_model, "func score", "func points");
	g_assert_true(document_get_current() == origin);
	assert_buffer(origin, expected_use);
	assert_buffer(definition, expected_model);
	assert_file(usage_path, refactor_usage);
	assert_file(model_path, refactor_model);

	SEND(origin->editor->sci, SCI_UNDO, 0, 0);
	SEND(definition->editor->sci, SCI_UNDO, 0, 0);
	assert_buffer(origin, before);
	assert_buffer(definition, refactor_model);
	g_free(expected_model);
	g_free(expected_use);
	g_free(first);
	g_free(before);
}

/* EN: Find a named symbol prefix among parent's children. Return true and
 * fill result and optional sites (the number of calls) on success.
 * RU: Ищет символ с prefix среди потомков parent. При успехе заполняет result
 * и необязательное количество вызовов sites. */
static gboolean call_child(GtkTreeIter *parent, const gchar *prefix, GtkTreeIter *result, gint *sites)
{
	GtkTreeModel *model = gtk_tree_view_get_model(calls);
	for (gboolean valid = gtk_tree_model_iter_children(model, result, parent); valid;
		valid = gtk_tree_model_iter_next(model, result))
	{
		gchar *label = NULL, *count = NULL;
		gtk_tree_model_get(model, result, 0, &label, 3, &count, -1);
		gboolean found = label && g_str_has_prefix(label, prefix);
		if (found && sites)
			*sites = count ? atoi(count) : 0;
		g_free(label);
		g_free(count);
		if (found)
			return TRUE;
	}
	return FALSE;
}

/* EN: Expand the row at iter in the production hierarchy.
 * RU: Раскрывает строку iter штатной иерархии. */
static void expand_call(GtkTreeIter *iter)
{
	GtkTreePath *path = gtk_tree_model_get_path(gtk_tree_view_get_model(calls), iter);
	gtk_tree_view_expand_row(calls, path, FALSE);
	gtk_tree_path_free(path);
}

/* EN: Drive refactoring tests to completion against the native controls. data is unused.
 * RU: Выполняет проверки рефакторинга через штатные элементы. data не используется. */
static gboolean refactor_step(gpointer data)
{
	(void)data;
	GeanyDocument *doc = document_get_current();
	GtkTreeIter root, child;
	switch (phase)
	{
		case REFACTOR_START:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, usage_path))
				break;
			origin = doc;
			window = gtk_widget_get_toplevel(GTK_WIDGET(origin->editor->sci));
			gtk_window_resize(GTK_WINDOW(window), 1130, 690);
			command("insight-swift-start");
			phase++;
			break;
		case REFACTOR_READY:
		{
			GtkLabel *status = GTK_LABEL(named(window, "insight-swift-language-status"));
			if (!g_str_equal(gtk_label_get_text(status), "SourceKit-LSP ready"))
				break;
			open_rename(refactor_usage);
			phase++;
			break;
		}
		case REFACTOR_DISK_PREVIEW:
		{
			if (!rename_preview_ready())
				break;
			g_assert_null(document_find_by_filename(model_path));
			gchar *external = g_strconcat(refactor_model, "// changed on disk\r\n", NULL);
			g_assert_true(g_file_set_contents(model_path, external, -1, NULL));
			gtk_button_clicked(GTK_BUTTON(rename_button("insight-swift-rename-apply")));
			assert_buffer(origin, refactor_usage);
			assert_file(model_path, external);
			g_assert_null(document_find_by_filename(model_path));
			g_assert_false(gtk_widget_get_sensitive(rename_button("insight-swift-rename-apply")));
			g_assert_true(g_file_set_contents(model_path, refactor_model, -1, NULL));
			g_free(external);
			phase++;
			break;
		}
		case REFACTOR_EDIT_PREVIEW:
		{
			if (!rename_preview_ready())
				break;
			gchar *unsaved = g_strconcat(refactor_usage, overlay, NULL);
			sci_set_text(origin->editor->sci, unsaved);
			g_assert_false(gtk_widget_get_sensitive(rename_button("insight-swift-rename-apply")));
			assert_buffer(origin, unsaved);
			open_rename(unsaved);
			g_free(unsaved);
			phase++;
			break;
		}
		case REFACTOR_APPLY_PREVIEW:
			if (!rename_preview_ready())
				break;
			capture_widget(rename_dialog, "GEANY_SWIFT_RENAME_SCREENSHOT");
			gtk_button_clicked(GTK_BUTTON(rename_button("insight-swift-rename-apply")));
			verify_applied_rename();
			gtk_dialog_response(GTK_DIALOG(rename_dialog), GTK_RESPONSE_CLOSE);
			rename_dialog = NULL;
			caret(origin, refactor_usage, "func relay", strlen("func re"));
			command("insight-swift-show-calls");
			calls = GTK_TREE_VIEW(named(window, "insight-swift-call-hierarchy"));
			g_assert_nonnull(calls);
			phase++;
			retry();
			break;
		case REFACTOR_CALLERS:
		{
			gint sites = 0;
			if (!call_child(NULL, "relay(", &root, NULL) || !call_child(&root, "cycle(", &child, &sites))
			{
				if (retry())
					command("insight-swift-show-calls");
				break;
			}
			g_assert_cmpint(sites, ==, 2);
			expand_call(&child);
			phase++;
			break;
		}
		case REFACTOR_RECURSION:
		{
			GtkTreeIter cycle;
			if (!call_child(NULL, "relay(", &root, NULL) || !call_child(&root, "cycle(", &cycle, NULL) ||
				!call_child(&cycle, "cycle(", &child, NULL))
				break;
			g_assert_false(gtk_tree_model_iter_has_child(gtk_tree_view_get_model(calls), &child));
			GtkPaned *split = GTK_PANED(ui_lookup_widget(window, "vpaned1"));
			gtk_paned_set_position(split, 330);
			gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(named(window, "insight-swift-callees")), TRUE);
			phase++;
			break;
		}
		case REFACTOR_CALLEES:
		{
			gint sites = 0;
			if (!call_child(NULL, "relay(", &root, NULL) ||
				!call_child(&root, "Counter.score(", &child, &sites))
				break;
			g_assert_cmpint(sites, ==, 2);
			capture_widget(window, "GEANY_SWIFT_CALLS_SCREENSHOT");
			GtkTreeModel *model = gtk_tree_view_get_model(calls);
			GtkTreePath *path = gtk_tree_model_get_path(model, &child);
			gtk_tree_view_row_activated(calls, path, gtk_tree_view_get_column(calls, 0));
			gtk_tree_path_free(path);
			doc = document_get_current();
			g_assert_cmpstr(doc->file_name, ==, model_path);
			g_assert_cmpint(sci_get_line_from_position(doc->editor->sci,
				sci_get_current_position(doc->editor->sci)), ==, 1);
			sci_set_text(origin->editor->sci, refactor_usage);
			g_assert_cmpint(gtk_tree_model_iter_n_children(model, NULL), ==, 0);
			document_set_text_changed(origin, FALSE);
			g_print("Swift rename preserved unrelated symbols, CRLF, disk and Undo; call hierarchy passed recursion and both directions\n");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
		}
	}
	return G_SOURCE_CONTINUE;
}
