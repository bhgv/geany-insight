/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Record local tool versions and explicitly selected environment values for check replay.
 * RU: Сохраняет версии местных инструментов и выбранные переменные для повторения проверки. */
#include "geany.h"
#include "insight-experiment-environment.h"
#include "insight-experiment-git.h"
#include "insight-version-store.h"
#include "insight-i18n.h"
#include "ui_utils.h"
#include <string.h>

static const gchar *const environment_names[] = {"LANG", "LC_ALL", "CC", "CXX", "CFLAGS", "CXXFLAGS",
	"PATH", "PYTHONPATH", "JAVA_HOME", "SDKROOT", "SWIFT_EXEC"};
static const gchar *const tools_names[] = {"cc", "c++", "make", "cmake", "ninja", "python3", "gdb", "node", "npm", "swift", "lldb", "chromium"};
static const gchar preferences[] = "beec034f-3b3b-4eea-8ec4-72175b08345b";

typedef struct
{
	GMainLoop *loop;
	GSubprocess *child;
	GCancellable *cancel;
	gchar *output;
} VersionProbe;

/* EN: Stop the probe in data at its deadline, removing the timeout source.
 * RU: Останавливает опрос data по тайм-ауту и удаляет источник таймера. */
static gboolean stop_probe(gpointer data)
{
	VersionProbe *probe = data;
	g_cancellable_cancel(probe->cancel);
	g_subprocess_force_exit(probe->child);
	return G_SOURCE_REMOVE;
}

/* EN: Finish object's version reply from result, updating data and waking its private event loop.
 * RU: Завершает ответ о версии object из result, обновляет data и завершает его локальный цикл. */
static void version_ready(GObject *object, GAsyncResult *result, gpointer data)
{
	VersionProbe *probe = data;
	GBytes *output = g_input_stream_read_bytes_finish(G_INPUT_STREAM(object), result, NULL);
	if (output)
	{
		gsize size;
		const gchar *bytes = g_bytes_get_data(output, &size);
		if (size)
		{
			const gchar *end = memchr(bytes, '\n', size);
			probe->output = g_utf8_make_valid(bytes, end ? end - bytes : size);
			g_strchomp(probe->output);
		}
		g_bytes_unref(output);
	}
	g_subprocess_force_exit(probe->child);
	g_main_loop_quit(probe->loop);
}

/* EN: Return a local tool's version and resolved path, or NULL if it is unavailable or times out.
 * RU: Возвращает версию и путь инструмента name либо NULL при отсутствии или тайм-ауте. */
static gchar *tool_version(const gchar *name)
{
	gchar *path = g_find_program_in_path(name);
	GSubprocess *child = path ? g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE,
		NULL, path, "--version", NULL) : NULL;
	if (!child)
	{
		g_free(path);
		return NULL;
	}
	GMainContext *context = g_main_context_new();
	g_main_context_push_thread_default(context);
	VersionProbe probe = {g_main_loop_new(context, FALSE), child, g_cancellable_new(), NULL};
	GSource *timer = g_timeout_source_new(350);
	g_source_set_callback(timer, stop_probe, &probe, NULL);
	g_source_attach(timer, context);
	g_input_stream_read_bytes_async(g_subprocess_get_stdout_pipe(child), 512, G_PRIORITY_DEFAULT,
		probe.cancel, version_ready, &probe);
	g_main_loop_run(probe.loop);
	g_source_destroy(timer);
	g_source_unref(timer);
	g_main_loop_unref(probe.loop);
	g_main_context_pop_thread_default(context);
	g_main_context_unref(context);
	g_object_unref(probe.cancel);
	g_object_unref(child);
	gchar *version = probe.output && *probe.output ? g_strdup_printf("%s · %s", probe.output, path) : NULL;
	g_free(probe.output);
	g_free(path);
	return version;
}

/* EN: Capture opted-in environment values for directory and local tool versions. cancel stops further probes.
 * RU: Сохраняет выбранные значения для directory и версии инструментов. cancel прекращает опросы. */
GKeyFile *insight_check_environment_capture(const gchar *directory, GCancellable *cancel)
{
	GKeyFile *policy = insight_experiment_load(directory, "check-environment", preferences);
	GKeyFile *profile = g_key_file_new();
	g_key_file_set_integer(profile, "profile", "version", 1);
	for (guint n = 0; n < G_N_ELEMENTS(environment_names); n++)
	{
		const gchar *name = environment_names[n];
		if (policy ? g_key_file_get_boolean(policy, "capture", name, NULL) : n < 4)
		{
			const gchar *value = g_getenv(name);
			gchar *text = value ? g_utf8_make_valid(value, MIN(strlen(value), 4096)) : g_strdup("(unset)");
			g_key_file_set_string(profile, "environment", name, text);
			g_free(text);
		}
	}
	g_clear_pointer(&policy, g_key_file_unref);
	int major, minor, patch;
	if (git_libgit2_version(&major, &minor, &patch) == 0)
	{
		gchar *version = g_strdup_printf("Embedded version engine %d.%d.%d", major, minor, patch);
		g_key_file_set_string(profile, "tools", "version-engine", version);
		g_free(version);
	}
	for (guint n = 0; n < G_N_ELEMENTS(tools_names) && !g_cancellable_is_cancelled(cancel); n++)
	{
		gchar *version = tool_version(tools_names[n]);
		g_key_file_set_string(profile, "tools", tools_names[n], version ? version : "(unavailable)");
		g_free(version);
	}
	return profile;
}

/* EN: Let the user opt into each bounded variable for future checks in directory under parent.
 * RU: Позволяет выбрать переменные будущих проверок directory в окне parent. */
void insight_check_environment_configure(GtkWidget *parent, const gchar *directory)
{
	GKeyFile *policy = insight_experiment_load(directory, "check-environment", preferences);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Check environment settings…"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Cancel"), GTK_RESPONSE_CANCEL,
		insight_tr("Save"), GTK_RESPONSE_ACCEPT, NULL);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("Record these values in local check history.")), FALSE, FALSE, 8);
	GtkWidget *choices[G_N_ELEMENTS(environment_names)];
	for (guint n = 0; n < G_N_ELEMENTS(choices); n++)
	{
		const gchar *name = environment_names[n];
		choices[n] = gtk_check_button_new_with_label(name);
		gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(choices[n]),
			policy ? g_key_file_get_boolean(policy, "capture", name, NULL) : n < 4);
		gtk_box_pack_start(GTK_BOX(box), choices[n], FALSE, FALSE, 1);
	}
	gtk_widget_show_all(dialog);
	if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT)
	{
		if (!policy)
			policy = g_key_file_new();
		for (guint n = 0; n < G_N_ELEMENTS(choices); n++)
			g_key_file_set_boolean(policy, "capture", environment_names[n],
				gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(choices[n])));
		if (!insight_experiment_store(directory, "check-environment", preferences, policy))
			ui_set_statusbar(TRUE, "%s", insight_tr("Could not save the check environment settings."));
	}
	gtk_widget_destroy(dialog);
	g_clear_pointer(&policy, g_key_file_unref);
}

/* EN: Append keys in group from current and previous to text, reporting any changed value.
 * RU: Добавляет к text ключи раздела group из current и previous с указанием изменений. */
static void profile_group(GString *text, GKeyFile *current, GKeyFile *previous, const gchar *group,
	const gchar *const *keys, guint count)
{
	for (guint n = 0; n < count; n++)
	{
		gchar *value = g_key_file_get_string(current, group, keys[n], NULL);
		gchar *old = previous ? g_key_file_get_string(previous, group, keys[n], NULL) : NULL;
		if (value || old)
		{
			if (previous && g_strcmp0(value, old))
				g_string_append_printf(text, "%s · %s → %s\n", keys[n], old ? old : insight_tr("Unrecorded"),
					value ? value : insight_tr("Unrecorded"));
			else
				g_string_append_printf(text, "%s · %s\n", keys[n], value);
		}
		g_free(value);
		g_free(old);
	}
}

/* EN: Review the saved execution profile of id in directory and differences from its prior run under parent.
 * RU: Показывает профиль запуска id из directory и отличия от предшествующего запуска в parent. */
void insight_check_environment_show(GtkWidget *parent, const gchar *directory, const gchar *id)
{
	GKeyFile *record = insight_experiment_load(directory, "checks", id);
	if (!record)
		return;
	gchar *previous_id = g_key_file_get_string(record, "run", "previous", NULL);
	GKeyFile *previous = insight_experiment_load(directory, "checks", previous_id);
	if (previous && !g_key_file_has_group(previous, "profile"))
		g_clear_pointer(&previous, g_key_file_unref);
	GString *text = g_string_new(NULL);
	const gchar *fields[] = {"command", "subdir", "commit"};
	profile_group(text, record, previous, "run", fields, G_N_ELEMENTS(fields));
	if (!g_key_file_has_group(record, "profile"))
		g_string_append_printf(text, "\n%s\n", insight_tr("This older check has no saved environment profile."));
	else
	{
		g_string_append_printf(text, "\n%s\n", insight_tr("Tool versions"));
		const gchar *engine[] = {"version-engine"};
		profile_group(text, record, previous, "tools", engine, G_N_ELEMENTS(engine));
		profile_group(text, record, previous, "tools", tools_names, G_N_ELEMENTS(tools_names));
		g_string_append_printf(text, "\n%s\n", insight_tr("Recorded environment"));
		profile_group(text, record, previous, "environment", environment_names, G_N_ELEMENTS(environment_names));
	}
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Saved check environment"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE, NULL);
	gtk_window_set_default_size(GTK_WINDOW(dialog), 800, 470);
	gtk_widget_set_name(dialog, "insight-check-environment-dialog");
	GtkWidget *view = gtk_text_view_new();
	gtk_widget_set_name(view, "insight-check-environment-text");
	gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
	gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
	gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), text->str, -1);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), view);
	gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dialog))), scroll, TRUE, TRUE, 0);
	gtk_widget_show_all(dialog);
	gtk_dialog_run(GTK_DIALOG(dialog));
	gtk_widget_destroy(dialog);
	g_string_free(text, TRUE);
	g_free(previous_id);
	g_clear_pointer(&previous, g_key_file_unref);
	g_key_file_unref(record);
}
