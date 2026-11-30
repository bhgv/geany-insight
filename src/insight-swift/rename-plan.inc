/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Stages SourceKit-LSP text edits against UTF-8 snapshots and applies them to editor buffers.
 * RU: Готовит правки SourceKit-LSP по снимкам UTF-8 и применяет их к буферам редактора. */

#define SWIFT_RENAME_FILES 64
#define SWIFT_RENAME_EDITS 4096
#define SWIFT_RENAME_BYTES (16u * 1024u * 1024u)

typedef struct
{
	gchar *uri;
	gchar *path;
	gchar *disk;
	guint document;
	gint version;
	GArray *lines;
	InsightReplacePlan *plan;
	gchar *after;
} SwiftRenameFile;

typedef struct
{
	GPtrArray *files;
	guint edits;
	gsize bytes;
} SwiftRenamePlan;

/* EN: Free the staged replacement hit in data.
 * RU: Освобождает подготовленную правку из data. */
static void swift_rename_hit_free(gpointer data)
{
	InsightReplaceHit *hit = data;
	g_free(hit->replacement);
	g_free(hit);
}

/* EN: Free the staged source, edits and path information in data.
 * RU: Освобождает подготовленный исходник, правки и путь из data. */
static void swift_rename_file_free(gpointer data)
{
	SwiftRenameFile *file = data;
	g_free(file->uri);
	g_free(file->path);
	g_free(file->disk);
	g_free(file->after);
	g_clear_pointer(&file->lines, g_array_unref);
	insight_replace_plan_free(file->plan);
	g_free(file);
}

/* EN: Return an empty rename plan owned by the caller.
 * RU: Возвращает пустой план переименования, которым владеет вызывающий. */
static SwiftRenamePlan *swift_rename_plan_new(void)
{
	SwiftRenamePlan *plan = g_new0(SwiftRenamePlan, 1);
	plan->files = g_ptr_array_new_with_free_func(swift_rename_file_free);
	return plan;
}

/* EN: Release plan and all captured files.
 * RU: Освобождает plan и все захваченные файлы. */
static void swift_rename_plan_free(SwiftRenamePlan *plan)
{
	g_ptr_array_unref(plan->files);
	g_free(plan);
}

/* EN: Resolve uri to an owned local Swift source path in the current workspace.
 * Return NULL for missing paths, other projects and non-file URIs.
 * RU: Преобразует uri в путь к локальному исходнику Swift текущего проекта.
 * Возвращает NULL для отсутствующих путей, других проектов и URI, отличных от файловых. */
static gchar *swift_rename_path(const gchar *uri)
{
	gchar *host = NULL;
	gchar *native = g_filename_from_uri(uri, &host, NULL);
	gchar *real = native && (!host || g_ascii_strcasecmp(host, "localhost") == 0) ?
		utils_get_real_path(native) : NULL;
	g_free(native);
	g_free(host);
	if (!real)
		return NULL;
	gsize length = strlen(real);
	gchar *root = swift_workspace_root(real);
	if (!g_path_is_absolute(real) || length < 6 || g_ascii_strcasecmp(real + length - 6, ".swift") ||
		utils_filenamecmp(root, swift.root) != 0)
		g_clear_pointer(&real, g_free);
	g_free(root);
	return real;
}

/* EN: Snapshot the writable editor doc as UTF-8 or return NULL if it cannot
 * participate in the workspace edit.
 * RU: Делает снимок редактируемого doc в UTF-8 либо возвращает NULL,
 * если doc не подходит для правки проекта. */
static gchar *swift_rename_snapshot(GeanyDocument *doc)
{
	if (!swift_named_document(doc) || doc->readonly || SWIFT_SCI(doc->editor->sci, SCI_GETREADONLY, 0, 0))
		return NULL;
	gint length = sci_get_length(doc->editor->sci);
	if (length > INSIGHT_REPLACE_FILE_LIMIT)
		return NULL;
	gchar *text = sci_get_contents(doc->editor->sci, length + 1);
	if (!g_utf8_validate(text, length, NULL))
		g_clear_pointer(&text, g_free);
	return text;
}

/* EN: Index byte offsets at the start of each LSP line in text, treating CRLF
 * as one line break. Return an owned array.
 * RU: Индексирует байтовые начала строк LSP в text, считая CRLF одним переводом
 * строки. Возвращает массив, которым владеет вызывающий. */
static GArray *swift_rename_lines(const gchar *text)
{
	GArray *lines = g_array_new(FALSE, FALSE, sizeof(guint));
	guint start = 0;
	g_array_append_val(lines, start);
	for (const gchar *cursor = text; *cursor; cursor++)
	{
		if (*cursor != '\n' && *cursor != '\r')
			continue;
		if (*cursor == '\r' && cursor[1] == '\n')
			cursor++;
		start = cursor + 1 - text;
		g_array_append_val(lines, start);
	}
	return lines;
}

/* EN: Resolve line and UTF-16 column to a byte offset in file, rejecting
 * offsets past the line or inside a surrogate pair.
 * RU: Преобразует line и столбец UTF-16 column в байтовое смещение в file.
 * Отклоняет позицию за концом строки или внутри суррогатной пары. */
static gint swift_rename_offset(const SwiftRenameFile *file, gint line, gint column)
{
	if ((guint)line >= file->lines->len)
		return -1;
	const gchar *text = file->plan->before;
	const gchar *cursor = text + g_array_index(file->lines, guint, line);
	while (*cursor && *cursor != '\n' && *cursor != '\r' && column > 0)
	{
		column -= g_utf8_get_char(cursor) > 0xffff ? 2 : 1;
		cursor = g_utf8_next_char(cursor);
	}
	return column == 0 ? cursor - text : -1;
}

/* EN: Find or stage uri in batch for a server text edit with version (0 when
 * unversioned). Return NULL if the source, version, encoding or limits fail.
 * RU: Ищет или подготавливает uri в batch для правки с version (0 без версии).
 * Возвращает NULL при ошибке исходника, версии, кодировки или ограничений. */
static SwiftRenameFile *swift_rename_file(SwiftRenamePlan *batch, const gchar *uri, gint version)
{
	for (guint i = 0; i < batch->files->len; i++)
	{
		SwiftRenameFile *file = g_ptr_array_index(batch->files, i);
		if (g_str_equal(uri, file->uri))
			return file->version == version ? file : NULL;
	}
	if (batch->files->len >= SWIFT_RENAME_FILES)
		return NULL;
	gchar *path = swift_rename_path(uri);
	if (!path)
		return NULL;
	for (guint i = 0; i < batch->files->len; i++)
	{
		SwiftRenameFile *file = g_ptr_array_index(batch->files, i);
		if (utils_filenamecmp(path, file->path) == 0)
		{
			g_free(path);
			return NULL;
		}
	}

	GeanyDocument *doc = document_find_by_real_path(path);
	SwiftBuffer *buffer = swift_buffer(doc);
	gboolean matches = (!DOC_VALID(doc) || buffer) && (!version || (buffer && buffer->version == version));
	gchar *disk = matches ? insight_replace_read(path, NULL, NULL) : NULL;
	gchar *text = disk ? (DOC_VALID(doc) ? swift_rename_snapshot(doc) : g_strdup(disk)) : NULL;
	gsize bytes = text ? strlen(text) + strlen(disk) : 0;
	if (!text || batch->bytes + bytes > SWIFT_RENAME_BYTES)
	{
		g_free(text);
		g_free(disk);
		g_free(path);
		return NULL;
	}
	SwiftRenameFile *file = g_new0(SwiftRenameFile, 1);
	file->uri = g_strdup(uri);
	file->path = path;
	file->disk = disk;
	file->document = DOC_VALID(doc) ? doc->id : 0;
	file->version = version;
	file->lines = swift_rename_lines(text);
	file->plan = g_new0(InsightReplacePlan, 1);
	file->plan->before = text;
	file->plan->hits = g_ptr_array_new_with_free_func(swift_rename_hit_free);
	batch->bytes += bytes;
	g_ptr_array_add(batch->files, file);
	return file;
}

/* EN: Add one rename edit from fields to batch. Return false on any invalid
 * target, span, text, or exceeded limit. The caller discards a failed batch.
 * RU: Добавляет в batch правку из fields. Возвращает false при неверной цели,
 * диапазоне, тексте или превышении лимита. Вызывающий отбрасывает пакет. */
static gboolean swift_rename_add(SwiftRenamePlan *batch, gchar **fields)
{
	SwiftSpan span;
	gint version;
	if (batch->edits >= SWIFT_RENAME_EDITS || !swift_read_number(fields[3], 0, &version) ||
		!swift_span(fields + 4, 0, &span))
		return FALSE;

	gchar *uri = swift_decode(fields[2]);
	gchar *replacement = swift_decode(fields[8]);
	SwiftRenameFile *file = uri && replacement ? swift_rename_file(batch, uri, version) : NULL;
	g_free(uri);
	gint begin = file ? swift_rename_offset(file, span.line, span.column) : -1;
	gint end = file ? swift_rename_offset(file, span.end_line, span.end_column) : -1;
	if (begin < 0 || end < begin)
	{
		g_free(replacement);
		return FALSE;
	}
	if (strlen(replacement) == (gsize)(end - begin) &&
		memcmp(file->plan->before + begin, replacement, end - begin) == 0)
	{
		g_free(replacement);
		return TRUE;
	}
	InsightReplaceHit *hit = g_new0(InsightReplaceHit, 1);
	hit->begin = begin;
	hit->end = end;
	hit->line = span.line + 1;
	guint line_start = g_array_index(file->lines, guint, span.line);
	hit->column = g_utf8_strlen(file->plan->before + line_start, begin - line_start) + 1;
	hit->replacement = replacement;
	hit->selected = TRUE;
	g_ptr_array_add(file->plan->hits, hit);
	batch->edits++;
	return TRUE;
}

/* EN: Compare the byte offsets of hit pointers left and right for the stable sort.
 * RU: Сравнивает байтовые смещения правок по указателям left и right для стабильной сортировки. */
static gint swift_rename_compare(gconstpointer left, gconstpointer right)
{
	const InsightReplaceHit *a = *(InsightReplaceHit *const *)left;
	const InsightReplaceHit *b = *(InsightReplaceHit *const *)right;
	if (a->begin != b->begin)
		return a->begin < b->begin ? -1 : 1;
	return 0;
}

/* EN: Sort and render each affected file in batch, rejecting overlaps and
 * oversized results before any target can be edited.
 * RU: Сортирует и собирает каждый затронутый файл batch, отклоняя
 * пересечения и слишком большие результаты до начала редактирования. */
static gboolean swift_rename_render(SwiftRenamePlan *batch)
{
	for (guint i = batch->files->len; i > 0; i--)
	{
		SwiftRenameFile *file = g_ptr_array_index(batch->files, i - 1);
		g_clear_pointer(&file->lines, g_array_unref);
		GPtrArray *hits = file->plan->hits;
		if (!hits->len)
		{
			g_ptr_array_remove_index(batch->files, i - 1);
			continue;
		}

		/* EN: Same-position insertions keep the server's order in the stable sort.
		 * RU: Вставки в одной позиции сохраняют порядок сервера при стабильной сортировке. */
		g_ptr_array_sort(hits, swift_rename_compare);
		gsize end = 0;
		for (guint j = 0; j < hits->len; j++)
		{
			InsightReplaceHit *hit = g_ptr_array_index(hits, j);
			if (hit->begin < end)
				return FALSE;
			end = hit->end;
		}
		file->after = insight_replace_render(file->plan, NULL, NULL);
		if (!file->after)
			return FALSE;
	}
	return TRUE;
}

/* EN: Return true if file still matches its disk snapshot and captured buffer
 * or, for an unopened file, its canonical path and original bytes.
 * RU: Проверяет совпадение file со снимками диска и буфера либо, для
 * неоткрытого файла, с каноническим путём и исходными байтами. */
static gboolean swift_rename_fresh(const SwiftRenameFile *file)
{
	gchar *path = swift_rename_path(file->uri);
	gboolean same_path = path && utils_filenamecmp(path, file->path) == 0;
	g_free(path);
	if (!same_path)
		return FALSE;
	gchar *disk = insight_replace_read(file->path, NULL, NULL);
	gboolean same = disk && g_str_equal(disk, file->disk);
	g_free(disk);
	if (!same)
		return FALSE;
	GeanyDocument *doc = document_find_by_real_path(file->path);
	if (!DOC_VALID(doc))
		return file->document == 0;
	if (file->document && doc->id != file->document)
		return FALSE;
	gchar *text = swift_rename_snapshot(doc);
	same = text && g_str_equal(text, file->plan->before);
	g_free(text);
	return same;
}

/* EN: Preflight batch, open remaining targets, then recheck all snapshots.
 * closed signals cancellation during GTK callbacks. Return false before edits
 * if the workspace changes while opening targets or any target is unavailable.
 * RU: Проверяет batch, открывает оставшиеся цели и заново проверяет снимки.
 * closed отмечает отмену из обработчика GTK. Возвращает false до правок при
 * смене проекта во время открытия или недоступной цели. */
static gboolean swift_rename_preflight(SwiftRenamePlan *batch, const gboolean *closed)
{
	guint64 edits = swift.edit_revision;
	for (guint i = 0; i < batch->files->len; i++)
		if (!swift_rename_fresh(g_ptr_array_index(batch->files, i)))
			return FALSE;
	for (guint i = 0; i < batch->files->len; i++)
	{
		SwiftRenameFile *file = g_ptr_array_index(batch->files, i);
		if (!file->document)
		{
			GeanyDocument *doc = document_open_file(file->path, FALSE, NULL, NULL);
			if (*closed || swift.edit_revision != edits || !DOC_VALID(doc))
				return FALSE;
			file->document = doc->id;
		}
	}
	for (guint i = 0; i < batch->files->len; i++)
		if (!swift_rename_fresh(g_ptr_array_index(batch->files, i)))
			return FALSE;
	return TRUE;
}

/* EN: Replace the smallest covering range of file in one Undo group.
 * Return false if the captured file changed or the editor rejected the write.
 * RU: Заменяет наименьший диапазон, покрывающий правки file, одной операцией Undo.
 * Возвращает false, если файл изменился или редактор отклонил запись. */
static gboolean swift_rename_apply_file(const SwiftRenameFile *file)
{
	if (!swift_rename_fresh(file))
		return FALSE;
	GeanyDocument *doc = document_find_by_id(file->document);
	ScintillaObject *sci = g_object_ref(doc->editor->sci);
	GPtrArray *hits = file->plan->hits;
	const InsightReplaceHit *first = g_ptr_array_index(hits, 0);
	const InsightReplaceHit *last = g_ptr_array_index(hits, hits->len - 1);
	gsize suffix = strlen(file->plan->before + last->end);
	gsize length = strlen(file->after) - first->begin - suffix;
	sci_start_undo_action(sci);
	SWIFT_SCI(sci, SCI_SETTARGETRANGE, first->begin, last->end);
	sptr_t written = SWIFT_SCI(sci, SCI_REPLACETARGET, length, (sptr_t)(file->after + first->begin));
	sci_end_undo_action(sci);
	g_object_unref(sci);
	return written >= 0 && (gsize)written == length;
}
