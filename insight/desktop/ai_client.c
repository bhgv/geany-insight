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

/* EN: Run python helper for r with optional probe support, honoring cancel. Return a reply or error.
 * RU: Запускает helper через python для r с поддержкой probe по выбору и отменой cancel. Возвращает ответ или error. */
InsightAiAnswer *insight_ai_request_with_probe(const gchar *python, const gchar *helper, const InsightAiRequest *r,
 gboolean probe, GCancellable *cancel, GError **error)
{
 const gchar *names[]={"endpoint","model","key","question","context","code","history","location","attachments","workspace"};const gchar *values[]={r->endpoint,r->model,r->key,r->question,r->context,r->code,r->history,r->location,r->attachments,r->workspace};const gsize limits[]={2048,256,8192,16384,65536,131072,65536,16384,786432,786432};GString *input=g_string_new("{");
 for(guint i=0;i<G_N_ELEMENTS(names);i++) { if(values[i] && (strlen(values[i])>limits[i] || !g_utf8_validate(values[i],-1,NULL))) { g_string_free(input,TRUE);g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_INVALID_ARGUMENT,"Assistant input exceeds its UTF-8 size limit.");return NULL; }if(i) g_string_append_c(input,',');quoted(input,names[i]);g_string_append_c(input,':');quoted(input,values[i]); }
 if (r->source_files)
  g_string_append(input, ",\"source_files\":true");
 if (probe)
  g_string_append(input, ",\"debug_probe\":true");
 g_string_append_c(input, '}');
 const gchar *argv[]={python,"-I",helper,NULL};GSubprocess *p=g_subprocess_newv(argv,G_SUBPROCESS_FLAGS_STDIN_PIPE|G_SUBPROCESS_FLAGS_STDOUT_PIPE|G_SUBPROCESS_FLAGS_STDERR_SILENCE,error);if(!p) { g_string_free(input,TRUE);return NULL; }
 gboolean ok=g_output_stream_write_all(g_subprocess_get_stdin_pipe(p),input->str,input->len,NULL,cancel,error) && g_output_stream_close(g_subprocess_get_stdin_pipe(p),cancel,error);memset(input->str,0,input->len);g_string_free(input,TRUE);GString *out=g_string_new(NULL);gchar buffer[8192];
 while(ok) { gssize n=g_input_stream_read(g_subprocess_get_stdout_pipe(p),buffer,sizeof buffer,cancel,error);if(n<0) { ok=FALSE;break; }if(!n) break;if(out->len+(gsize)n>2u*1024u*1024u) { g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_NO_SPACE,"Assistant response exceeds the transport limit.");ok=FALSE;break; }g_string_append_len(out,buffer,n); }
 if(!ok) g_subprocess_force_exit(p);
 if(ok) { ok=g_subprocess_wait(p,cancel,error); }
 if(!ok) { g_subprocess_force_exit(p);g_subprocess_wait(p,NULL,NULL); }else if(!g_subprocess_get_successful(p)) { g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_FAILED,"AI helper failed. Check the configured Python 3 interpreter.");ok=FALSE; }g_object_unref(p);
 InsightAiAnswer *a=NULL;GKeyFile *key=g_key_file_new();if(ok) ok=g_key_file_load_from_data(key,out->str,out->len,G_KEY_FILE_NONE,error);g_string_free(out,TRUE);
 if(ok) { a=g_new0(InsightAiAnswer,1);a->explanation=decoded(key,"explanation",262144,error);if(a->explanation) a->command=decoded(key,"command",4096,error);if(a->command) a->replacement=decoded(key,"replacement",131072,error);if(!a->replacement) { insight_ai_answer_free(a);a=NULL; }else if(g_key_file_get_boolean(key,"response","error",NULL)) { g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_FAILED,a->explanation);insight_ai_answer_free(a);a=NULL; }else { a->has_replacement=g_key_file_get_boolean(key,"response","has_replacement",NULL);if(!insight_ai_command_valid(a->command)) g_clear_pointer(&a->command,g_free); } }
 if (a && r->source_files && r->workspace)
 {
  a->operation = decoded(key, "operation", 65536, NULL);
  if (a->operation && !*a->operation)
   g_clear_pointer(&a->operation, g_free);
 }
 if (a && !decode_files(key, a, r->source_files))
 {
  g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid AI file attachment");
  insight_ai_answer_free(a);
  a = NULL;
 }
 g_key_file_unref(key);return a;
}


/* EN: Run python helper for r with cancellation and return a reply or error.
 * RU: Запускает helper через python для r с отменой cancel и возвращает ответ или error. */
InsightAiAnswer *insight_ai_request(const gchar *python, const gchar *helper, const InsightAiRequest *r,
 GCancellable *cancel, GError **error)
{
 return insight_ai_request_with_probe(python, helper, r, FALSE, cancel, error);
}
