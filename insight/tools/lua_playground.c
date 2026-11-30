/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs the saved Playground snapshot in an isolated Lua process and streams watch values.
 * RU: Запускает снимок Playground в отдельном процессе Lua и передаёт значения watch. */

#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

#define WATCH_BYTES (96u * 1024u)
#define WATCH_TEXT 512
#define WATCH_CHILDREN 6

typedef struct
{
	FILE *stream;
	gsize remaining;
} WatchOutput;

/* EN: Append a quoted, bounded Lua string of size bytes from text to preview.
 * RU: Добавляет в preview ограниченную строку Lua из size байтов text в кавычках. */
static void append_string(GString *preview, const gchar *text, gsize size)
{
	gsize length = MIN(size, 96u);
	gchar *valid = g_utf8_make_valid(text, length);
	g_string_append_c(preview, '"');
	for (const gchar *cursor = valid; *cursor; cursor++)
	{
		if (*cursor == '"' || *cursor == '\\')
			g_string_append_c(preview, '\\');
		switch (*cursor)
		{
			case '\n':
				g_string_append(preview, "\\n");
				break;
			case '\r':
				g_string_append(preview, "\\r");
				break;
			case '\t':
				g_string_append(preview, "\\t");
				break;
			default:
				g_string_append_c(preview, (guchar)*cursor < 0x20 ? ' ' : *cursor);
				break;
		}
	}
	g_string_append_c(preview, '"');
	if (size > length)
		g_string_append(preview, "…");
	g_free(valid);
}

static void append_value(lua_State *lua, int index, guint depth, GString *preview);

/* EN: Append a shallow preview of lua's table at index and depth, restoring the stack.
 * RU: Добавляет в preview краткое содержимое таблицы lua по index на глубине depth, сохраняя стек. */
static void append_table(lua_State *lua, int index, guint depth, GString *preview)
{
	if (depth >= 2)
	{
		g_string_append(preview, "{…}");
		return;
	}
	index = lua_absindex(lua, index);
	g_string_append_c(preview, '{');
	lua_pushnil(lua);
	guint children = 0;
	while (lua_next(lua, index))
	{
		if (children)
			g_string_append(preview, ", ");
		if (children == WATCH_CHILDREN || preview->len >= WATCH_TEXT)
		{
			g_string_append(preview, "…");
			lua_pop(lua, 2);
			break;
		}
		g_string_append_c(preview, '[');
		append_value(lua, -2, depth + 1, preview);
		g_string_append(preview, "] = ");
		append_value(lua, -1, depth + 1, preview);
		lua_pop(lua, 1);
		children++;
	}
	g_string_append_c(preview, '}');
}

/* EN: Append the raw Lua value at index to preview at the given depth, avoiding metamethods.
 * RU: Добавляет в preview значение Lua по index на глубине depth без вызова метаметодов. */
static void append_value(lua_State *lua, int index, guint depth, GString *preview)
{
	int type = lua_type(lua, index);
	switch (type)
	{
		case LUA_TNIL:
			g_string_append(preview, "nil");
			break;
		case LUA_TBOOLEAN:
			g_string_append(preview, lua_toboolean(lua, index) ? "true" : "false");
			break;
		case LUA_TNUMBER:
			lua_pushvalue(lua, index);
			g_string_append(preview, lua_tostring(lua, -1));
			lua_pop(lua, 1);
			break;
		case LUA_TSTRING:
		{
			size_t length;
			const char *text = lua_tolstring(lua, index, &length);
			append_string(preview, text, length);
			break;
		}
		case LUA_TTABLE:
			append_table(lua, index, depth, preview);
			break;
		default:
			g_string_append_printf(preview, "<%s>", lua_typename(lua, type));
			break;
	}
}

/* EN: Record arguments from a call in the snapshot and return all of lua's original arguments.
 * RU: Записывает аргументы вызова из снимка и возвращает исходные аргументы lua. */
static int watch_value(lua_State *lua)
{
	int count = lua_gettop(lua);
	WatchOutput *output = lua_touserdata(lua, lua_upvalueindex(1));
	lua_Debug caller;
	if (!count || !output->stream || !output->remaining || !lua_getstack(lua, 1, &caller) ||
		!lua_getinfo(lua, "Sl", &caller) || caller.currentline <= 0 ||
		g_strcmp0(caller.source, lua_tostring(lua, lua_upvalueindex(2))))
		return count;

	GString *preview = g_string_new(NULL);
	for (int i = 1; i <= count && i <= WATCH_CHILDREN; i++)
	{
		if (i > 1)
			g_string_append(preview, ", ");
		append_value(lua, i, 0, preview);
	}
	if (count > WATCH_CHILDREN)
		g_string_append(preview, ", …");
	if (preview->len > WATCH_TEXT)
	{
		const gchar *end = g_utf8_find_prev_char(preview->str, preview->str + WATCH_TEXT);
		g_string_truncate(preview, end - preview->str);
		g_string_append(preview, "…");
	}
	gchar *value = g_base64_encode((const guchar *)preview->str, preview->len);
	g_string_free(preview, TRUE);
	gchar *record = g_strdup_printf("%d\t\t%s\n", caller.currentline, value);
	gsize bytes = strlen(record);
	if (bytes > output->remaining || fwrite(record, 1, bytes, output->stream) != bytes ||
		fflush(output->stream) == EOF)
		output->remaining = 0;
	else
		output->remaining -= bytes;
	g_free(record);
	g_free(value);
	return count;
}

/* EN: Convert the current error on lua's stack to a readable traceback.
 * RU: Превращает ошибку на стеке lua в читаемую трассировку стека. */
static int stack_trace(lua_State *lua)
{
	const char *message = lua_tostring(lua, 1);
	luaL_traceback(lua, lua, message ? message : "Lua raised a non-string error", 1);
	return 1;
}

/* EN: Execute snapshot under its displayed filename, sending watches to events if given.
 * Return a shell status and report errors on stderr.
 * RU: Выполняет snapshot с отображаемым именем filename и передаёт watch в events при наличии.
 * Возвращает код процесса и сообщает ошибки в stderr. */
static int execute(const gchar *snapshot, const gchar *filename, const gchar *events)
{
	GError *error = NULL;
	gchar *source = NULL;
	gsize length = 0;
	if (!g_file_get_contents(snapshot, &source, &length, &error))
	{
		fprintf(stderr, "%s\n", error->message);
		g_error_free(error);
		return 1;
	}

	WatchOutput output = {*events ? g_fopen(events, "ab") : NULL, WATCH_BYTES};
	lua_State *lua = luaL_newstate();
	gboolean ready = lua && (!*events || output.stream);
	int status = LUA_ERRRUN;
	if (ready)
	{
		gchar *chunk = g_strconcat("@", filename, NULL);
		luaL_openlibs(lua);
		lua_newtable(lua);
		lua_pushstring(lua, filename);
		lua_rawseti(lua, -2, 0);
		lua_setglobal(lua, "arg");
		lua_pushlightuserdata(lua, &output);
		lua_pushstring(lua, chunk);
		lua_pushcclosure(lua, watch_value, 2);
		lua_setglobal(lua, "watch");

		/* EN: Preserve the first line for scripts with an interpreter directive.
		 * RU: Сохраняет номер первой строки скрипта с директивой интерпретатора. */
		gchar *script = source;
		if (length >= 3 && memcmp(script, "\357\273\277", 3) == 0)
			script += 3;
		if (g_str_has_prefix(script, "#!"))
		{
			for (gchar *cursor = script; *cursor && *cursor != '\n' && *cursor != '\r'; cursor++)
				*cursor = ' ';
		}
		lua_pushcfunction(lua, stack_trace);
		status = luaL_loadbufferx(lua, script, length - (script - source), chunk, "t");
		if (status == LUA_OK)
			status = lua_pcall(lua, 0, 0, 1);
		if (status != LUA_OK)
		{
			const char *message = lua_tostring(lua, -1);
			fprintf(stderr, "%s\n", message ? message : "Lua execution failed");
		}
		g_free(chunk);
	}
	else
		fprintf(stderr, "Could not initialize Lua Playground\n");
	if (lua)
		lua_close(lua);
	if (output.stream)
		fclose(output.stream);
	g_free(source);
	return status == LUA_OK ? 0 : 1;
}

/* EN: Run with argc and argv from the editor. Convert native arguments to UTF-8 on Windows.
 * RU: Запускается с argc и argv от редактора. На Windows получает аргументы в UTF-8. */
int main(int argc, char **argv)
{
	gchar **native_arguments = NULL;
#ifdef G_OS_WIN32
	native_arguments = g_win32_get_command_line();
	if (native_arguments)
	{
		argv = native_arguments;
		argc = g_strv_length(native_arguments);
	}
#endif
	setvbuf(stdout, NULL, _IONBF, 0);
	int status = 2;
	if (argc == 4)
		status = execute(argv[1], argv[2], argv[3]);
	else
		fprintf(stderr, "Usage: geany-insight-lua-playground SNAPSHOT FILENAME EVENTS\n");
	g_strfreev(native_arguments);
	return status;
}
