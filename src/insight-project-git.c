/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Serial background history of persisted project files in the private Git repository.
 * RU: Последовательная фоновая история сохранённых файлов проекта в закрытом Git. */
#include "geany.h"
#include "app.h"
#include "insight-ai-change-git.h"
#include "insight-ai-drafts.h"
#include "insight-project-git.h"
#include "insight-ai-assurance.h"
#include "insight-experiment-transfer-data.h"
#include "insight-workbench.h"
#include "project.h"
#include "../insight/desktop/ai_source_plan.h"
#include "../insight/desktop/project_db.h"
#include <glib/gstdio.h>
#include <string.h>

static const gchar state_ref[] = "refs/heads/project-state";

typedef struct
{
	gchar *directory, *root, *project;
	gchar *saved;
	GBytes *contents;
	GPtrArray *paths;
	GHashTable *removed;
	GPtrArray *transfer;
	gboolean restore;
	gboolean complete;
	gint64 time;
} StateJob;

typedef struct
{
	GSubprocess *process;
	GOutputStream *stream;
	gboolean ok;
} StateImport;

static GThreadPool *queue;

/* EN: Release the job in data and its owned project paths and snapshots.
 * RU: Освобождает задачу из data вместе с путями и снимками проекта. */
static void job_free(StateJob *job)
{
	g_free(job->directory);
	g_free(job->root);
	g_free(job->project);
	g_free(job->saved);
	g_clear_pointer(&job->contents, g_bytes_unref);
	g_clear_pointer(&job->paths, g_ptr_array_unref);
	g_clear_pointer(&job->removed, g_hash_table_unref);
	g_clear_pointer(&job->transfer, g_ptr_array_unref);
	g_free(job);
}

/* EN: Return a safe Git tree path for path under root; outside and reserved paths get a stable hash.
 * RU: Возвращает безопасный путь path в дереве Git под root. Внешним и служебным путям даёт хеш. */
static gchar *tree_path(const gchar *root, const gchar *path)
{
	GFile *base = g_file_new_for_path(root);
	GFile *file = g_file_new_for_path(path);
	gchar *relative = g_file_get_relative_path(base, file);
	g_object_unref(file);
	g_object_unref(base);
	if (relative)
		g_strdelimit(relative, "\\", '/');
	gchar **parts = relative ? g_strsplit(relative, "/", -1) : NULL;
	gboolean normal = parts != NULL;
	for (guint n = 0; normal && parts[n]; n++)
		normal = insight_ai_source_component_valid(parts[n]);
	g_strfreev(parts);
	gchar *encoded;
	if (normal)
		encoded = g_strconcat("files/", relative, NULL);
	else
	{
		gchar *digest = g_compute_checksum_for_string(G_CHECKSUM_SHA256, path, -1);
		encoded = g_strconcat("other/", digest, NULL);
		g_free(digest);
	}
	g_free(relative);
	return encoded;
}

/* EN: Identify external Git administrative paths before capturing project source content.
 * RU: Распознаёт служебные пути внешнего Git до захвата исходников проекта. */
static gboolean git_admin_path(const gchar *path)
{
	gchar **parts = g_strsplit_set(path, "/\\", -1);
	gboolean administrative = FALSE;
	for (guint n = 0; parts[n] && !administrative; n++)
		administrative = !g_ascii_strcasecmp(parts[n], ".git");
	g_strfreev(parts);
	return administrative;
}

/* EN: Open a regular project file at path and get its byte length and executable bit.
 * RU: Открывает обычный файл проекта path и возвращает его длину и признак исполнения. */
static GFileInputStream *disk_stream(const gchar *path, goffset *length, gboolean *executable)
{
	gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
	GFile *file = native ? g_file_new_for_path(native) : NULL;
	GFileInputStream *stream = file && g_file_query_file_type(file,
		G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_REGULAR ? g_file_read(file, NULL, NULL) : NULL;
	GFileInfo *info = stream ? g_file_input_stream_query_info(stream,
		G_FILE_ATTRIBUTE_STANDARD_TYPE "," G_FILE_ATTRIBUTE_STANDARD_SIZE, NULL, NULL) : NULL;
	*length = info ? g_file_info_get_size(info) : -1;
	*executable = native && g_file_test(native, G_FILE_TEST_IS_EXECUTABLE);
	if (!info || g_file_info_get_file_type(info) != G_FILE_TYPE_REGULAR || *length < 0)
		g_clear_object(&stream);
	g_clear_object(&info);
	g_clear_object(&file);
	g_free(native);
	return stream;
}

/* EN: Read raw on-disk bytes for project config path, excluding links.
 * RU: Читает байты файла конфигурации проекта path с диска, исключая ссылки. */
static GBytes *disk_config(const gchar *path)
{
	gchar *native = g_filename_from_utf8(path, -1, NULL, NULL, NULL);
	GFile *file = native ? g_file_new_for_path(native) : NULL;
	GBytes *bytes = NULL;
	if (file && g_file_query_file_type(file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL) == G_FILE_TYPE_REGULAR)
		bytes = g_file_load_bytes(file, NULL, NULL, NULL);
	g_clear_object(&file);
	g_free(native);
	return bytes;
}

/* EN: Write bytes of length to stream unless a previous import operation failed.
 * RU: Пишет length байтов bytes в stream, если импорт до этого не завершился ошибкой. */
static void import_write(StateImport *state, const gchar *bytes, gsize length)
{
	if (state->ok)
		state->ok = g_output_stream_write_all(state->stream, bytes, length, NULL, NULL, NULL);
}

/* EN: Write a Git command line to state, optionally attaching raw bytes in data.
 * RU: Пишет команду line в state и при наличии добавляет байты data. */
static void import_line(StateImport *state, const gchar *line, GBytes *data)
{
	import_write(state, line, strlen(line));
	import_write(state, "\n", 1);
	if (data && state->ok)
	{
		gsize length;
		const gchar *bytes = g_bytes_get_data(data, &length);
		gchar *header = g_strdup_printf("data %" G_GSIZE_FORMAT "\n", length);
		import_write(state, header, strlen(header));
		g_free(header);
		import_write(state, bytes ? bytes : "", length);
		import_write(state, "\n", 1);
	}
}

/* EN: Store or delete path in state; executable controls file mode when data is provided.
 * RU: Записывает или удаляет path в state. executable управляет режимом записи при наличии data. */
static void import_path(StateImport *state, const gchar *path, GBytes *data, gboolean executable)
{
	gchar *line = data ? g_strdup_printf("M %s inline \"%s\"", executable ? "100755" : "100644", path) :
		g_strdup_printf("D \"%s\"", path);
	import_line(state, line, data);
	g_free(line);
}

/* EN: Append data of length bytes from a regular input stream to state without buffering the whole file.
 * RU: Добавляет к state length байтов из потока input без загрузки целого файла в память. */
static void import_disk(StateImport *state, const gchar *path, GInputStream *input,
	goffset length, gboolean executable)
{
	gchar *line = g_strdup_printf("M %s inline \"%s\"\ndata %" G_GOFFSET_FORMAT,
		executable ? "100755" : "100644", path, length);
	import_line(state, line, NULL);
	g_free(line);
	gchar buffer[65536];
	while (state->ok && length)
	{
		gssize count = g_input_stream_read(input, buffer, MIN(length, (goffset)sizeof buffer), NULL, NULL);
		if (count <= 0)
		{
			state->ok = FALSE;
			break;
		}
		import_write(state, buffer, count);
		length -= count;
	}
	import_write(state, "\n", 1);
}

/* EN: Start a streaming commit for job on the private state branch. message is its log title.
 * RU: Начинает потоковый коммит job в локальной ветке состояния. message задаёт заголовок. */
static StateImport start_import(const StateJob *job, const gchar *message)
{
	const gchar *args[] = {"fast-import", "--quiet", NULL};
	StateImport state = {0};
	state.process = insight_private_git_spawn(job->directory, args, G_SUBPROCESS_FLAGS_STDIN_PIPE |
		G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
	if (!state.process)
		return state;
	state.stream = g_subprocess_get_stdin_pipe(state.process);
	state.ok = TRUE;
	import_line(&state, "feature done", NULL);
	gchar *header = g_strdup_printf("commit %s\ncommitter Geany Insight <project-history@localhost> %" G_GINT64_FORMAT " +0000",
		state_ref, job->time);
	GBytes *title = g_bytes_new(message, strlen(message));
	import_line(&state, header, title);
	g_bytes_unref(title);
	g_free(header);

	const gchar *find[] = {"rev-parse", "--verify", state_ref, NULL};
	gchar *parent = insight_private_git_run(job->directory, find, NULL);
	if (parent)
	{
		g_strstrip(parent);
		gchar *from = g_strconcat("from ", parent, NULL);
		import_line(&state, from, NULL);
		g_free(from);
		g_free(parent);
	}
	return state;
}

/* EN: End a commit, or terminate state if any write failed. Return whether Git published it.
 * RU: Завершает коммит либо прерывает state при сбое записи. Возвращает успех публикации Git. */
static gboolean close_import(StateImport *state)
{
	if (!state->process)
		return FALSE;
	import_line(state, "\ndone", NULL);
	if (state->ok)
		state->ok = g_output_stream_close(state->stream, NULL, NULL);
	if (!state->ok)
		g_subprocess_force_exit(state->process);
	gboolean ok = g_subprocess_wait_check(state->process, NULL, NULL) && state->ok;
	g_object_unref(state->process);
	return ok;
}

/* EN: Return a set of currently tracked Git tree paths for job.
 * RU: Возвращает набор путей из текущего Git-дерева для job. */
static GHashTable *tracked_paths(const StateJob *job)
{
	GHashTable *paths = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	const gchar *args[] = {"ls-tree", "-r", "--name-only", state_ref, NULL};
	gchar *output = insight_private_git_run(job->directory, args, NULL);
	gchar **rows = output ? g_strsplit(output, "\n", -1) : NULL;
	for (guint n = 0; rows && rows[n]; n++)
		if (*rows[n])
			g_hash_table_add(paths, g_strdup(rows[n]));
	g_strfreev(rows);
	g_free(output);
	return paths;
}

/* EN: Persist the exact written bytes for job's saved document as its own project commit.
 * RU: Записывает точные сохранённые байты документа job отдельным коммитом проекта. */
static gboolean save_document(StateJob *job)
{
	gchar *path = tree_path(job->root, job->saved);
	gchar *name = g_path_get_basename(job->saved);
	gchar *message = g_strconcat("Save ", name, "\n", NULL);
	gchar *native = g_filename_from_utf8(job->saved, -1, NULL, NULL, NULL);
	gboolean executable = native && g_file_test(native, G_FILE_TEST_IS_EXECUTABLE);
	StateImport state = start_import(job, message);
	import_path(&state, path, job->contents, executable);
	gboolean ok = close_import(&state);
	g_free(native);
	g_free(message);
	g_free(name);
	g_free(path);
	return ok;
}

/* EN: Record additions and, on complete scans, removals relative to the prior project tree in job.
 * Retain existing file baselines so queued saves keep their original sequence.
 * RU: Записывает добавления и, при полном сканировании, удаления из дерева проекта job.
 * Сохраняет прежние снимки других файлов, чтобы не менять порядок сохранений. */
static gboolean reconcile_membership(StateJob *job)
{
	GHashTable *tracked = tracked_paths(job);
	GHashTable *live = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	StateImport state = {0};
	gboolean active = FALSE;
	for (guint n = 0; n < job->paths->len; n++)
	{
		const gchar *source = g_ptr_array_index(job->paths, n);
		if (git_admin_path(source))
			continue;
		gchar *path = tree_path(job->root, source);
		if (g_hash_table_contains(live, path))
		{
			g_free(path);
			continue;
		}
		g_hash_table_add(live, path);
		if (g_hash_table_contains(tracked, path))
			continue;
		gboolean executable;
		goffset length;
		GFileInputStream *input = disk_stream(source, &length, &executable);
		if (input)
		{
			if (!active)
			{
				state = start_import(job, "Update project membership\n");
				active = TRUE;
			}
			import_disk(&state, path, G_INPUT_STREAM(input), length, executable);
			g_object_unref(input);
		}
	}
	GHashTableIter iter;
	gpointer path;
	g_hash_table_iter_init(&iter, tracked);
	while ((job->complete || job->removed) && g_hash_table_iter_next(&iter, &path, NULL))
	{
		if (g_str_equal(path, "project.geany") || g_hash_table_contains(live, path) ||
			(!job->complete && !g_hash_table_contains(job->removed, path)))
			continue;
		if (!active)
		{
			state = start_import(job, "Update project membership\n");
			active = TRUE;
		}
		import_path(&state, path, NULL, FALSE);
	}
	GBytes *config = job->contents ? g_bytes_ref(job->contents) : disk_config(job->project);
	if (config)
	{
		const gchar *args[] = {"show", "refs/heads/project-state:project.geany", NULL};
		gchar *old = insight_private_git_run(job->directory, args, NULL);
		GBytes *old_bytes = old ? g_bytes_new_take(old, strlen(old)) : NULL;
		if (!old_bytes || !g_bytes_equal(config, old_bytes))
		{
			if (!active)
			{
				state = start_import(job, "Update project membership\n");
				active = TRUE;
			}
			import_path(&state, "project.geany", config, FALSE);
		}
		g_clear_pointer(&old_bytes, g_bytes_unref);
		g_bytes_unref(config);
	}
	g_hash_table_unref(live);
	g_hash_table_unref(tracked);
	return !active || close_import(&state);
}

#include "insight-project-git-transfer.inc"

/* EN: Run the recorded action in data on the serial history worker. unused is not used.
 * RU: Выполняет запись data на последовательном обработчике истории. unused не используется. */
static void run_job(gpointer data, G_GNUC_UNUSED gpointer unused)
{
	StateJob *job = data;
	if (g_mkdir_with_parents(job->directory, 0700) == 0 && insight_private_git_ensure(job->directory))
	{
		gboolean ok = FALSE;
		for (guint attempt = 0; attempt < 2 && !ok; attempt++)
			ok = job->transfer ? save_transfer(job) : job->saved ? save_document(job) : reconcile_membership(job);
		if (!ok)
			g_warning("Could not record private Git project history for %s", job->project);
	}
	job_free(job);
}

/* EN: Allocate a job for the current project if native Git is installed.
 * RU: Создаёт задачу для открытого проекта, если установлен Git. */
static StateJob *current_job(void)
{
	if (!app->project)
		return NULL;
	gchar *git = g_find_program_in_path("git");
	if (!git)
		return NULL;
	g_free(git);
	gchar *root = project_get_base_path();
	if (!root)
		return NULL;
	StateJob *job = g_new0(StateJob, 1);
	job->root = root;
	job->project = g_strdup(app->project->file_name);
	job->directory = insight_project_db_history_path(app->configdir, job->project);
	job->time = g_get_real_time() / G_USEC_PER_SEC;
	return job;
}

/* EN: Queue job behind earlier saves and membership changes. The worker takes ownership.
 * RU: Ставит job в очередь после предыдущих правок. Задача переходит во владение обработчика. */
static void submit(StateJob *job)
{
	if (!queue)
		queue = g_thread_pool_new(run_job, NULL, 1, FALSE, NULL);
	if (!queue)
		job_free(job);
	else
		g_thread_pool_push(queue, job, NULL);
}

/* EN: Queue length bytes written for path if it belongs to the project, including a draft's first save.
 * RU: Ставит в очередь length байтов bytes для path проекта, включая первое сохранение черновика. */
void insight_project_git_saved(const gchar *path, const gchar *bytes, gsize length)
{
	insight_ai_pinned_saved(path);
	if (!path || git_admin_path(path) || (!insight_workbench_path_in_project(path) && !insight_ai_drafts_project_has(path)))
		return;
	StateJob *job = current_job();
	if (!job)
		return;
	job->saved = g_strdup(path);
	job->contents = g_bytes_new(bytes, length);
	submit(job);
}

/* EN: Queue a membership snapshot of on-disk paths. complete authorizes tracking removals.
 * RU: Ставит в очередь снимок состава paths на диске. complete разрешает фиксировать удаления. */
void insight_project_git_reconcile(const GPtrArray *paths, gboolean complete)
{
	StateJob *job = current_job();
	if (!job)
		return;
	job->paths = g_ptr_array_new_with_free_func(g_free);
	for (guint n = 0; n < paths->len; n++)
		g_ptr_array_add(job->paths, g_strdup(g_ptr_array_index(paths, n)));
	job->complete = complete;
	submit(job);
}

/* EN: Queue config of length bytes with membership changes from previous to policy using known paths.
 * Enumeration supplements directory rules, while explicit file changes survive closing during a scan.
 * RU: Ставит в очередь сохранённый config длины length и известные файлы по policy.
 * Обход дополняет правила каталогов. Явные изменения сохраняются и при закрытии во время обхода. */
void insight_project_git_membership(const InsightProjectFiles *previous, const InsightProjectFiles *policy,
 const GPtrArray *known,
 const gchar *config, gsize length)
{
	StateJob *job = current_job();
	if (!job)
		return;
	job->paths = g_ptr_array_new_with_free_func(g_free);
	job->contents = g_bytes_new(config, length);
	job->complete = !policy->automatic && policy->trees->len == 0;
	GHashTable *rules = insight_project_files_exact_index(policy);
	if (!job->complete)
	{
		job->removed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
		const GPtrArray *lists[] = {known, previous->files};
		for (guint i = 0; i < G_N_ELEMENTS(lists); i++)
			for (guint n = 0; n < lists[i]->len; n++)
			{
				const gchar *path = g_ptr_array_index(lists[i], n);
				if (insight_project_files_contains_indexed(policy, job->root, path, rules))
					g_ptr_array_add(job->paths, g_strdup(path));
				else
					g_hash_table_add(job->removed, tree_path(job->root, path));
			}
	}
	for (guint n = 0; n < policy->files->len; n++)
	{
		const gchar *path = g_ptr_array_index(policy->files, n);
		if (insight_project_files_contains_indexed(policy, job->root, path, rules))
			g_ptr_array_add(job->paths, g_strdup(path));
	}
	g_hash_table_unref(rules);
	submit(job);
}

/* EN: Drain all submitted history jobs before shutting down the editor.
 * RU: Завершает все отправленные задачи истории перед закрытием редактора. */
void insight_project_git_flush(void)
{
	if (queue)
	{
		g_thread_pool_free(queue, FALSE, TRUE);
		queue = NULL;
	}
}

/* EN: Queue an immutable experiment transfer from files, reversing snapshots when restore is TRUE.
 * RU: Ставит в очередь снимок переноса files. При restore использует прежние версии. */
void insight_project_git_transfer(const GPtrArray *files, gboolean restore)
{
	StateJob *job = current_job();
	if (!job)
		return;
	job->transfer = copy_transfer(files, restore);
	job->restore = restore;
	submit(job);
}
