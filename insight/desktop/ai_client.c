/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Runs the AI transport helper and decodes bounded replies.
 * RU: Запускает транспорт ИИ и декодирует ответы с ограничением размера. */
#include "ai_client.h"
#include <string.h>
/* EN: Release the file and its optional edit digest from p.
 * RU: Освобождает файл и необязательный хеш правки из p. */
void insight_ai_file_free(gpointer p) { InsightAiFile *f=p;g_free(f->name);g_free(f->mime);g_free(f->base_sha256);g_bytes_unref(f->data);g_free(f); }
/* EN: Release reply a, including its optional operation and attachments.
 * RU: Освобождает ответ a, включая необязательное действие и вложения. */
void insight_ai_answer_free(InsightAiAnswer *a)
{
 if (!a)
  return;
 g_free(a->explanation);
 g_free(a->command);
 g_free(a->replacement);
 g_free(a->operation);
 g_clear_pointer(&a->files, g_ptr_array_unref);
 g_free(a);
}
gboolean insight_ai_command_valid(const gchar *text) { if(!text || !*text || strlen(text)>4096 || !g_utf8_validate(text,-1,NULL)) return FALSE;for(const gchar *p=text;*p;p++) if((guchar)*p<32 || *p==127) return FALSE;return TRUE; }
static void quoted(GString *s,const gchar *text) { g_string_append_c(s,'"');for(const guchar *p=(const guchar *)(text ? text:"");*p;p++) { if(*p=='"' || *p=='\\') { g_string_append_c(s,'\\');g_string_append_c(s,*p); }else if(*p<32) g_string_append_printf(s,"\\u%04x",*p);else g_string_append_c(s,*p); }g_string_append_c(s,'"'); }
static gchar *decoded(GKeyFile *key,const gchar *name,gsize maximum,GError **error) { gchar *encoded=g_key_file_get_string(key,"response",name,error);if(!encoded) return NULL;gsize n;guchar *raw=g_base64_decode(encoded,&n);g_free(encoded);if(!raw) raw=(guchar *)g_strdup("");if(n>maximum || memchr(raw,0,n) || !g_utf8_validate((const gchar *)raw,n,NULL)) { g_free(raw);g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_INVALID_DATA,"Invalid AI response text.");return NULL; }gchar *s=g_strndup((const gchar *)raw,n);g_free(raw);return s; }
/* EN: Decode the files in key into answer, respecting the request's source_mode.
 * RU: Декодирует файлы из key в answer с учётом режима source_mode. */
static gboolean decode_files(GKeyFile *key, InsightAiAnswer *answer, gboolean source_mode)
{
	gint count = g_key_file_get_integer(key, "response", "files", NULL);
	answer->files = g_ptr_array_new_with_free_func(insight_ai_file_free);
	if (count < 0 || count > (source_mode ? 16 : 4))
		return FALSE;

	gsize total = 0;
	for (gint i = 0; i < count; i++)
	{
		gchar *group = g_strdup_printf("attachment-%d", i);
		gchar *name = g_key_file_get_string(key, group, "name", NULL);
		gchar *mime = g_key_file_get_string(key, group, "mime", NULL);
		gchar *encoded = g_key_file_get_string(key, group, "data", NULL);
		gchar *digest = source_mode ? g_key_file_get_string(key, group, "base-sha256", NULL) : NULL;
		gsize size = 0;
		guchar *raw = encoded ? g_base64_decode(encoded, &size) : NULL;
		if (encoded && !*encoded && !raw)
			raw = g_malloc0(1);
		gchar *canonical = raw ? g_base64_encode(raw, size) : NULL;
		gboolean valid = name && *name && strlen(name) <= (source_mode ? 512 : 120) &&
			!strpbrk(name, source_mode ? "\\:\r\n" : "/\\:\r\n") &&
			strcmp(name, ".") && strcmp(name, "..") && g_utf8_validate(name, -1, NULL) &&
			mime && strlen(mime) <= 128 && raw && !g_strcmp0(canonical, encoded) &&
			size <= 262144 - total;
		if (valid && source_mode)
			valid = size <= 131072 && !memchr(raw, 0, size) &&
				g_utf8_validate((const gchar *)raw, size, NULL) &&
				(!digest || (strlen(digest) == 64 && strspn(digest, "0123456789abcdef") == 64));
		g_free(group);
		g_free(encoded);
		g_free(canonical);
		if (!valid)
		{
			g_free(raw);
			g_free(name);
			g_free(mime);
			g_free(digest);
			return FALSE;
		}
		InsightAiFile *file = g_new0(InsightAiFile, 1);
		file->name = name;
		file->mime = mime;
		file->base_sha256 = digest;
		file->data = g_bytes_new_take(raw, size);
		g_ptr_array_add(answer->files, file);
		total += size;
	}
	return TRUE;
}

/* EN: Return the transport ID for provider. Generic compatible presets share the default transport.
 * RU: Возвращает ID транспорта для provider. Общие провайдеры используют транспорт по умолчанию. */
const gchar *insight_ai_provider_id(InsightAiProvider provider)
{
 static const gchar *ids[INSIGHT_AI_PROVIDER_COUNT] = {
  [INSIGHT_AI_LM_STUDIO] = "lm-studio",
  [INSIGHT_AI_OLLAMA] = "ollama",
  [INSIGHT_AI_STRATA] = "strata",
  [INSIGHT_AI_GEANY_SHARE] = "geany-share"
 };
 return provider >= 0 && provider < INSIGHT_AI_PROVIDER_COUNT ? ids[provider] : NULL;
}

/* EN: Run helper through python for r. probe allows debugger observations. cancel stops the subprocess.
 * Return a decoded reply or set error on invalid data, cancellation or transport failure.
 * RU: Запускает helper через python для r. probe разрешает команды отладки. cancel останавливает процесс.
 * Возвращает ответ либо задаёт error при неверных данных, отмене или сбое транспорта. */
InsightAiAnswer *insight_ai_request_with_probe(const gchar *python, const gchar *helper, const InsightAiRequest *r,
 gboolean probe, GCancellable *cancel, GError **error)
{
 if (g_cancellable_set_error_if_cancelled(cancel, error))
  return NULL;

 const gchar *names[] = { "endpoint", "model", "key", "question", "context", "code", "history",
  "location", "attachments", "workspace" };
 const gchar *values[] = { r->endpoint, r->model, r->key, r->question, r->context, r->code, r->history,
  r->location, r->attachments, r->workspace };
 const gsize limits[] = { 2048, 256, 8192, 16384, 65536, 131072, 65536, 16384, 786432, 786432 };
 for (guint i = 0; i < G_N_ELEMENTS(names); i++)
 {
  if (values[i] && (strlen(values[i]) > limits[i] || !g_utf8_validate(values[i], -1, NULL)))
  {
   g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
    "Assistant input exceeds its UTF-8 size limit.");
   return NULL;
  }
 }

 const gchar *argv[] = { python, "-I", helper, NULL };
 GSubprocess *process = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDIN_PIPE |
  G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, error);
 if (!process)
  return NULL;

 GString *input = g_string_new("{");
 for (guint i = 0; i < G_N_ELEMENTS(names); i++)
 {
  if (i)
   g_string_append_c(input, ',');
  quoted(input, names[i]);
  g_string_append_c(input, ':');
  quoted(input, values[i]);
 }
 const gchar *provider_id = insight_ai_provider_id(r->provider);
 if (provider_id)
  g_string_append_printf(input, ",\"provider\":\"%s\"", provider_id);
 if (r->connection_operation == INSIGHT_AI_LIST_MODELS)
  g_string_append(input, ",\"connection_operation\":\"models\"");
 else if (r->connection_operation == INSIGHT_AI_TEST_CONNECTION)
  g_string_append(input, ",\"connection_operation\":\"test\"");
 else if (r->connection_operation == INSIGHT_AI_DISCOVER_LOCAL)
  g_string_append(input, ",\"connection_operation\":\"discover-local\"");
 else if (r->connection_operation == INSIGHT_AI_DOWNLOAD_MODEL)
  g_string_append(input, ",\"connection_operation\":\"download-model\"");
 else if (r->connection_operation == INSIGHT_AI_LOAD_MODEL)
  g_string_append(input, ",\"connection_operation\":\"load-model\"");
 if (r->context_tokens)
  g_string_append_printf(input, ",\"context_tokens\":%u", r->context_tokens);
 if (r->include_editor_help)
  g_string_append(input, ",\"include_editor_help\":true");
 if (r->source_files)
  g_string_append(input, ",\"source_files\":true");
 if (probe)
  g_string_append(input, ",\"debug_probe\":true");
 g_string_append_c(input, '}');

 GOutputStream *stdin_pipe = g_subprocess_get_stdin_pipe(process);
 gboolean ok = g_output_stream_write_all(stdin_pipe, input->str, input->len, NULL, cancel, error) &&
  g_output_stream_close(stdin_pipe, cancel, error);
 memset(input->str, 0, input->len);
 g_string_free(input, TRUE);

 GString *output = g_string_new(NULL);
 gchar buffer[8192];
 while (ok)
 {
  gssize n = g_input_stream_read(g_subprocess_get_stdout_pipe(process), buffer, sizeof buffer, cancel, error);
  if (n <= 0)
  {
   ok = n == 0;
   break;
  }
  if (output->len + (gsize)n > 2u * 1024u * 1024u)
  {
   g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Assistant response exceeds the transport limit.");
   ok = FALSE;
   break;
  }
  g_string_append_len(output, buffer, n);
 }
 if (ok)
  ok = g_subprocess_wait(process, cancel, error);
 if (!ok)
 {
  g_subprocess_force_exit(process);
  g_subprocess_wait(process, NULL, NULL);
 }
 else if (!g_subprocess_get_successful(process))
 {
  g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
   "AI helper failed. Check the configured Python 3 interpreter.");
  ok = FALSE;
 }
 g_object_unref(process);

 GKeyFile *key = g_key_file_new();
 if (ok)
  ok = g_key_file_load_from_data(key, output->str, output->len, G_KEY_FILE_NONE, error);
 g_string_free(output, TRUE);
 if (!ok)
 {
  g_key_file_unref(key);
  return NULL;
 }

 InsightAiAnswer *answer = g_new0(InsightAiAnswer, 1);
 answer->explanation = decoded(key, "explanation", 262144, error);
 if (answer->explanation)
  answer->command = decoded(key, "command", 4096, error);
 if (answer->command)
  answer->replacement = decoded(key, "replacement", 131072, error);
 if (!answer->replacement)
  g_clear_pointer(&answer, insight_ai_answer_free);
 else if (g_key_file_get_boolean(key, "response", "error", NULL))
 {
  g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, answer->explanation);
  g_clear_pointer(&answer, insight_ai_answer_free);
 }
 if (answer)
 {
  answer->context_reduced = g_key_file_get_boolean(key, "response", "context_reduced", NULL);
  answer->has_replacement = g_key_file_get_boolean(key, "response", "has_replacement", NULL);
  if (!insight_ai_command_valid(answer->command))
   g_clear_pointer(&answer->command, g_free);
  if (r->source_files && r->workspace)
  {
   answer->operation = decoded(key, "operation", 65536, NULL);
   if (answer->operation && !*answer->operation)
    g_clear_pointer(&answer->operation, g_free);
  }
  if (!decode_files(key, answer, r->source_files))
  {
   g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid AI file attachment");
   g_clear_pointer(&answer, insight_ai_answer_free);
  }
 }
 g_key_file_unref(key);
 return answer;
}

/* EN: Run python helper for r with cancellation and return a reply or error.
 * RU: Запускает helper через python для r с отменой cancel и возвращает ответ или error. */
InsightAiAnswer *insight_ai_request(const gchar *python, const gchar *helper, const InsightAiRequest *r,
 GCancellable *cancel, GError **error)
{
 return insight_ai_request_with_probe(python, helper, r, FALSE, cancel, error);
}
