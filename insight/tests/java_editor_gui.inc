/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Exercises the editor's Java menus against the real compiler, JVM and JDI.
 * RU: Проверяет меню Java редактора с настоящими компилятором, JVM и JDI. */

static const gchar java_program[] =
	"package demo;\n"
	"public class Demo {\n"
	"    public static void main(String[] args) {\n"
	"        int base = Seed.base();\n"
	"        int total = twice(base);\n"
	"        String value = new java.util.Scanner(System.in).nextLine();\n"
	"        System.out.println(value + \":\" + total);\n"
	"    }\n"
	"    static int twice(int number) {\n"
	"        int doubled = number * 2;\n"
	"        return doubled;\n"
	"    }\n"
	"}\n";

static GtkWidget *java_dialog;

/* EN: Test whether java on PATH has the required JDK modules.
 * RU: Проверяет наличие нужных модулей JDK у java из PATH. */
static gboolean java_runtime_available(void)
{
	gchar *argv[] = {"java", "--list-modules", NULL};
	gchar *modules = NULL;
	gint status = 0;
	gboolean available = g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
		NULL, NULL, &modules, NULL, &status, NULL) && status == 0 &&
		strstr(modules, "jdk.compiler@") && strstr(modules, "jdk.jdi@") && strstr(modules, "jdk.jdwp.agent@");
	g_free(modules);
	return available;
}

/* EN: Invoke action through the Java menu and locate its window.
 * RU: Выполняет action из меню Java и находит его окно. */
static void java_open(const gchar *action)
{
	gchar *name = g_strconcat("insight-tools-java-", action, NULL);
	command(name);
	g_free(name);
	GList *windows = gtk_window_list_toplevels();
	java_dialog = NULL;
	for (GList *item = windows; item && !java_dialog; item = item->next)
		if (g_str_equal(gtk_widget_get_name(item->data), "insight-java-window"))
			java_dialog = item->data;
	g_list_free(windows);
	g_assert_true(GTK_IS_WINDOW(java_dialog));
	status = GTK_LABEL(named(java_dialog, "insight-java-status"));
	output = gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(java_dialog, "insight-java-output")));
}

/* EN: Activate the enabled native Java control with name.
 * RU: Нажимает доступную кнопку Java с именем name. */
static void java_click(const gchar *name)
{
	GtkWidget *button = named(java_dialog, name);
	g_assert_true(GTK_IS_BUTTON(button));
	g_assert_true(gtk_widget_get_sensitive(button));
	gtk_button_clicked(GTK_BUTTON(button));
}

/* EN: Assert that the text pane with name contains expected.
 * RU: Проверяет, что область name содержит expected. */
static void java_expect(const gchar *name, const gchar *expected)
{
	GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(named(java_dialog, name)));
	GtkTextIter start, end;
	gtk_text_buffer_get_bounds(buffer, &start, &end);
	gchar *text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
	g_assert_nonnull(strstr(text, expected));
	g_free(text);
}

/* EN: Drive the actual Java debugger UI. data is unused.
 * RU: Проверяет штатный отладчик Java. data не используется. */
static gboolean java_test_step(G_GNUC_UNUSED gpointer data)
{
	GeanyDocument *doc = document_get_current();
	static const gchar *const pauses[] = {
		"Java paused at line 4", "Java paused at line 5", "Java paused at line 10", "Java paused at line 11"
	};
	if (phase > 0 && phase <= G_N_ELEMENTS(pauses) &&
		!g_str_equal(gtk_label_get_text(status), pauses[phase - 1]))
		return G_SOURCE_CONTINUE;
	switch (phase)
	{
		case 0:
			if (!DOC_VALID(doc) || g_strcmp0(doc->file_name, lua_path))
				return G_SOURCE_CONTINUE;
			g_assert_cmpint(doc->file_type->id, ==, GEANY_FILETYPES_JAVA);
			window = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
			edit(java_program);
			java_open("debug");
			break;
		case 1:
			java_expect("insight-java-stack", "demo.Demo.main:4");
			shell_caret(doc, 5);
			command("insight-tools-java-breakpoint");
			java_click("insight-java-continue");
			break;
		case 2:
			java_expect("insight-java-locals", "base = 21");
			shell_expect_marker(doc, 1u << 13, 5);
			java_click("insight-java-source");
			ScintillaObject *sci = doc->editor->sci;
			g_assert_cmpint(sci_get_line_from_position(sci, sci_get_current_position(sci)), ==, 4);
			command("insight-tools-java-clear-breakpoints");
			java_click("insight-java-into");
			break;
		case 3:
			java_expect("insight-java-stack", "demo.Demo.twice:10");
			java_expect("insight-java-stack", "demo.Demo.main:5");
			java_expect("insight-java-locals", "number = 21");
			java_click("insight-java-over");
			break;
		case 4:
			java_expect("insight-java-locals", "doubled = 42");
			java_click("insight-java-out");
			break;
		case 5:
			if (!g_str_has_prefix(gtk_label_get_text(status), "Java paused at line "))
				return G_SOURCE_CONTINUE;
			java_expect("insight-java-stack", "demo.Demo.main:");
			GtkEntry *entry = GTK_ENTRY(named(java_dialog, "insight-java-input"));
			gtk_entry_set_text(entry, "Geany");
			java_click("insight-java-send");
			java_click("insight-java-continue");
			break;
		case 6:
			if (!g_str_equal(gtk_label_get_text(status), "Java finished"))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("Geany:42"));
			edit("package demo;\npublic class Demo {\n  int invalid = ;\n}\n");
			java_open("check");
			break;
		case 7:
			if (!g_str_equal(gtk_label_get_text(status), "Java exited with status 1"))
				return G_SOURCE_CONTINUE;
			g_assert_true(output_contains("Demo.java:3:"));
			shell_expect_marker(doc, 1u << 13, 3);
			java_click("insight-java-source");
			edit("package demo;\npublic class Demo {\n public static void main(String[] args) throws Exception {\n"
				"   System.out.println(\"java-started\");\n   Thread.sleep(30000);\n }\n}\n");
			java_open("run");
			break;
		case 8:
			if (!output_contains("java-started"))
				return G_SOURCE_CONTINUE;
			java_click("insight-java-stop");
			break;
		case 9:
			if (!g_str_equal(gtk_label_get_text(status), "Java stopped"))
				return G_SOURCE_CONTINUE;
			document_set_text_changed(doc, FALSE);
			gtk_widget_destroy(java_dialog);
			g_print("Java compiler, JVM, packaged sources and native debugger passed\n");
			gtk_menu_item_activate(GTK_MENU_ITEM(ui_lookup_widget(window, "menu_quit1")));
			return G_SOURCE_REMOVE;
		default:
			g_assert_not_reached();
	}
	phase++;
	return G_SOURCE_CONTINUE;
}
