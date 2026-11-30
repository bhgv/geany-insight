/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Detects Bash and ash from explicit interpreter words in a shebang.
 * RU: Определяет Bash и ash по имени интерпретатора в shebang. */

/* EN: Return Bash or Ash for interpreter text after #!, or NULL otherwise.
 * RU: Возвращает Bash или Ash для interpreter после #! либо NULL. */
static GeanyFiletype *shell_shebang(const gchar *interpreter)
{
	gint count = 0;
	gchar **words = NULL;
	if (!g_shell_parse_argv(interpreter, &count, &words, NULL))
		return NULL;
	gint index = 0;
	gchar *program = g_path_get_basename(words[index]);
	if (g_str_equal(program, "env") && ++index < count)
	{
		if (g_str_equal(words[index], "-S"))
			index++;
		g_free(program);
		program = index < count ? g_path_get_basename(words[index]) : g_strdup("");
	}
	GeanyFiletype *type = NULL;
	if (g_str_equal(program, "bash"))
		type = filetypes_lookup_by_name("Bash");
	else if (g_str_equal(program, "ash") ||
		(g_str_equal(program, "busybox") && index + 1 < count && g_str_equal(words[index + 1], "ash")))
		type = filetypes_lookup_by_name("Ash");
	g_free(program);
	g_strfreev(words);
	return type;
}
