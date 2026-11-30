/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Restores saved shell breakpoints against an exact or uniquely matching source line.
 * RU: Восстанавливает точки оболочки в исходном тексте или по однозначному совпадению строки. */

#define SHELL_BREAKPOINT_FILE ".breakpoints"
#define SHELL_BREAKPOINT_PATH "insight-shell-breakpoint-path"
#define SHELL_BREAKPOINT_GROUP "Breakpoints"

/* EN: Return whether sci fits the shell debugger's source and physical line limits.
 * RU: Проверяет, укладывается ли sci в ограничения отладчика по размеру и числу строк. */
static gboolean shell_breakpoint_size_supported(ScintillaObject *sci)
{
	gint count = sci_get_line_count(sci);
	return sci_get_length(sci) <= SHELL_SOURCE_LIMIT &&
		(count <= 2048 || (count == 2049 &&
			sci_get_position_from_line(sci, count - 1) == sci_get_length(sci)));
}

/* EN: Return an owned digest of sci's entire buffer.
 * RU: Возвращает выделенный хеш всего буфера sci. */
static gchar *shell_source_digest(ScintillaObject *sci)
{
	gint length = sci_get_length(sci);
	gchar *text = sci_get_contents(sci, length + 1);
	gchar *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)text, length);
	g_free(text);
	return digest;
}

/* EN: Return an owned digest of the text on zero-based line in sci.
 * RU: Возвращает выделенный хеш текста в sci на строке line от нуля. */
static gchar *shell_line_digest(ScintillaObject *sci, gint line)
{
	gint start = sci_get_position_from_line(sci, line);
	gint end = sci_get_line_end_position(sci, line);
	gchar *text = start < end ? sci_get_contents_range(sci, start, end) : g_strdup("");
	gchar *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)text, end - start);
	g_free(text);
	return digest;
}

/* EN: Index line digests in sci by one-based position. Repeated text receives a zero position.
 * RU: Индексирует хеши строк sci по номерам от единицы. Повторяющиеся строки получают номер ноль. */
static GHashTable *shell_line_index(ScintillaObject *sci)
{
	GHashTable *index = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
	gint count = sci_get_line_count(sci);
	for (gint i = 0; i < count; i++)
	{
		gchar *digest = shell_line_digest(sci, i);
		gint line = g_hash_table_contains(index, digest) ? 0 : i + 1;
		g_hash_table_replace(index, digest, GINT_TO_POINTER(line));
	}
	return index;
}

/* EN: Save the breakpoint markers in doc's current saved text or remove an empty breakpoint list.
 * RU: Сохраняет метки останова в текущем сохранённом тексте doc или удаляет пустой список. */
static void shell_store_breakpoints(GeanyDocument *doc)
{
	if (!doc->real_path)
		return;
	ScintillaObject *sci = doc->editor->sci;
	gint line = SSM(sci, SCI_MARKERNEXT, 0, SHELL_BREAKPOINT_MASK);
	GKeyFile *key = NULL;
	if (line >= 0)
	{
		if (!shell_breakpoint_size_supported(sci))
			return;
		key = g_key_file_new();
		gchar *digest = shell_source_digest(sci);
		g_key_file_set_string(key, SHELL_BREAKPOINT_GROUP, "Content", digest);
		g_free(digest);
		GArray *lines = g_array_new(FALSE, FALSE, sizeof(gint));
		GPtrArray *anchors = g_ptr_array_new_with_free_func(g_free);
		GHashTable *index = shell_line_index(sci);
		while (line >= 0)
		{
			gint position = line + 1;
			g_array_append_val(lines, position);
			gchar *anchor = shell_line_digest(sci, line);
			if (!g_hash_table_lookup(index, anchor))
			{
				g_free(anchor);
				anchor = g_strdup("");
			}
			g_ptr_array_add(anchors, anchor);
			line = SSM(sci, SCI_MARKERNEXT, position, SHELL_BREAKPOINT_MASK);
		}
		g_key_file_set_integer_list(key, SHELL_BREAKPOINT_GROUP, "Lines", (gint *)lines->data, lines->len);
		g_key_file_set_string_list(key, SHELL_BREAKPOINT_GROUP, "Anchors",
			(const gchar *const *)anchors->pdata, anchors->len);
		g_hash_table_unref(index);
		g_ptr_array_unref(anchors);
		g_array_unref(lines);
	}
	GError *error = NULL;
	if (!shell_state_write(doc, SHELL_BREAKPOINT_FILE, key, &error))
	{
		ui_set_statusbar(FALSE, "%s %s", insight_tr("Could not save shell breakpoints."), error->message);
		g_error_free(error);
	}
	g_clear_pointer(&key, g_key_file_unref);
}

/* EN: Place doc's saved breakpoint markers. Exact copies use line numbers and revisions use unique anchors.
 * RU: Ставит сохранённые точки doc. Для прежнего текста использует номера, для изменённого — уникальные строки. */
static void shell_restore_breakpoints(GeanyDocument *doc)
{
	ScintillaObject *sci = doc->editor->sci;
	if (!doc->real_path || !shell_breakpoint_size_supported(sci))
		return;
	GKeyFile *key = shell_state_read(doc, SHELL_BREAKPOINT_FILE);
	if (!key)
		return;
	gsize count = 0, anchor_count = 0;
	gint *lines = g_key_file_get_integer_list(key, SHELL_BREAKPOINT_GROUP, "Lines", &count, NULL);
	gchar **anchors = g_key_file_get_string_list(key, SHELL_BREAKPOINT_GROUP, "Anchors", &anchor_count, NULL);
	gchar *before = g_key_file_get_string(key, SHELL_BREAKPOINT_GROUP, "Content", NULL);
	gchar *now = shell_source_digest(sci);
	gboolean exact = g_strcmp0(before, now) == 0;
	gint line_count = sci_get_line_count(sci);
	GHashTable *index = !exact && anchors && count == anchor_count ? shell_line_index(sci) : NULL;
	for (gsize i = 0; lines && i < count; i++)
	{
		gint line = exact ? lines[i] : index ? GPOINTER_TO_INT(g_hash_table_lookup(index, anchors[i])) : 0;
		if (line > 0 && line <= line_count && !(SSM(sci, SCI_MARKERGET, line - 1, 0) & SHELL_BREAKPOINT_MASK))
			shell_mark_breakpoint(sci, line - 1);
	}
	g_clear_pointer(&index, g_hash_table_unref);
	g_free(now);
	g_free(before);
	g_strfreev(anchors);
	g_free(lines);
	g_key_file_unref(key);
}
