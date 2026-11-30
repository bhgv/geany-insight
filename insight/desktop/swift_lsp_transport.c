/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Pumps tab-separated Swift packets through a pipe without blocking GTK.
 * RU: Обменивается табличными пакетами Swift через канал, не блокируя GTK. */

#include "swift_lsp_transport.h"

#include <string.h>

#define MAX_INCOMING (2u * 1024u * 1024u)
#define MAX_QUEUED (24u * 1024u * 1024u)

struct InsightSwiftLspTransport
{
	guint refs;
	GSubprocess *process;
	GCancellable *cancel;
	GString *incoming;
	GQueue outgoing;
	GBytes *writing;
	gsize queued;
	gboolean closing;
	InsightSwiftLspLine on_line;
	InsightSwiftLspEnd on_end;
	gpointer data;
};

/* EN: Retain transport for one asynchronous operation and return it.
 * RU: Удерживает transport на время одной асинхронной операции и возвращает его. */
static InsightSwiftLspTransport *retain(InsightSwiftLspTransport *transport)
{
	transport->refs++;
	return transport;
}

/* EN: Release one transport reference and free it when all operations finish.
 * RU: Освобождает ссылку transport, уничтожая его после всех операций. */
static void release(InsightSwiftLspTransport *transport)
{
	if (--transport->refs)
		return;
	g_assert(g_queue_is_empty(&transport->outgoing));
	g_clear_pointer(&transport->writing, g_bytes_unref);
	g_string_free(transport->incoming, TRUE);
	g_object_unref(transport->process);
	g_object_unref(transport->cancel);
	g_free(transport);
}

/* EN: Report one fatal transport message. The owner can close transport here.
 * RU: Сообщает одну критическую ошибку message. Владелец может закрыть transport. */
static void ended(InsightSwiftLspTransport *transport, const gchar *message)
{
	InsightSwiftLspEnd callback = transport->on_end;
	transport->on_end = NULL;
	if (callback && !transport->closing)
		callback(message, transport->data);
}

/* EN: Extract complete messages from transport. Return false after close or
 * a malformed packet, leaving any incomplete packet buffered.
 * RU: Извлекает полные сообщения transport. Возвращает false при закрытии
 * или ошибке пакета, оставляя незавершённый пакет в буфере. */
static gboolean messages(InsightSwiftLspTransport *transport)
{
	GString *incoming = transport->incoming;
	gsize offset = 0;
	while (offset < incoming->len)
	{
		const gchar *start = incoming->str + offset;
		const gchar *end = memchr(start, '\n', incoming->len - offset);
		if (!end)
			break;
		gsize length = end - start;
		if (length > MAX_INCOMING || !g_utf8_validate(start, length, NULL))
		{
			ended(transport, "Invalid Swift language server packet");
			return FALSE;
		}
		gchar *line = g_strndup(start, length);
		transport->on_line(line, transport->data);
		g_free(line);
		if (transport->closing)
			return FALSE;
		offset += length + 1;
	}
	g_string_erase(incoming, 0, offset);
	if (incoming->len > MAX_INCOMING)
	{
		ended(transport, "Swift language server packet exceeds the size limit");
		return FALSE;
	}
	return TRUE;
}

/* EN: Finish the read from object described by result, then receive again or
 * report EOF for the transport in data.
 * RU: Завершает чтение object по result и продолжает приём либо сообщает EOF
 * для transport из data. */
static void read_ready(GObject *object, GAsyncResult *result, gpointer data)
{
	InsightSwiftLspTransport *transport = data;
	GInputStream *stream = G_INPUT_STREAM(object);
	GError *error = NULL;
	GBytes *chunk = g_input_stream_read_bytes_finish(stream, result, &error);
	if (!transport->closing)
	{
		gsize length = 0;
		const gchar *bytes = chunk ? g_bytes_get_data(chunk, &length) : NULL;
		if (length)
		{
			g_string_append_len(transport->incoming, bytes, length);
			if (messages(transport))
				g_input_stream_read_bytes_async(stream, 8192, G_PRIORITY_DEFAULT,
					transport->cancel, read_ready, retain(transport));
		}
		else
			ended(transport, error ? error->message : "Swift language server exited");
	}
	g_clear_error(&error);
	g_clear_pointer(&chunk, g_bytes_unref);
	release(transport);
}

static void write_next(InsightSwiftLspTransport *transport);

/* EN: Reclaim the write on object from result for transport in data, then
 * drain the next packet, report failure, or close the editor pipe.
 * RU: Завершает запись object по result для transport из data, отправляет
 * следующий пакет, сообщает ошибку либо закрывает канал редактора. */
static void write_ready(GObject *object, GAsyncResult *result, gpointer data)
{
	InsightSwiftLspTransport *transport = data;
	GOutputStream *stream = G_OUTPUT_STREAM(object);
	GError *error = NULL;
	gboolean written = g_output_stream_write_all_finish(stream, result, NULL, &error);
	transport->queued -= g_bytes_get_size(transport->writing);
	g_clear_pointer(&transport->writing, g_bytes_unref);
	if (transport->closing)
		g_output_stream_close(stream, NULL, NULL);
	else if (written)
		write_next(transport);
	else
		ended(transport, error ? error->message : "Could not write to Swift language server");
	g_clear_error(&error);
	release(transport);
}

/* EN: Start one FIFO write for transport when no packet is in flight.
 * RU: Начинает одну упорядоченную запись transport при отсутствии текущего пакета. */
static void write_next(InsightSwiftLspTransport *transport)
{
	if (transport->writing || g_queue_is_empty(&transport->outgoing))
		return;
	transport->writing = g_queue_pop_head(&transport->outgoing);
	gsize length = 0;
	const void *bytes = g_bytes_get_data(transport->writing, &length);
	GOutputStream *stream = g_subprocess_get_stdin_pipe(transport->process);
	g_output_stream_write_all_async(stream, bytes, length, G_PRIORITY_DEFAULT, transport->cancel,
		write_ready, retain(transport));
}

/* EN: Spawn python with helper, server and workspace as separate arguments.
 * on_line and on_end receive data on the main context. Return an owned
 * transport, or NULL with error if the helper cannot start.
 * RU: Запускает python с отдельными аргументами helper, server и workspace.
 * on_line и on_end получают data в главном контексте. Возвращает transport
 * во владение вызывающего либо NULL с error при отказе запуска. */
InsightSwiftLspTransport *insight_swift_lsp_open(const gchar *python, const gchar *helper,
	const gchar *server, const gchar *workspace, InsightSwiftLspLine on_line,
	InsightSwiftLspEnd on_end, gpointer data, GError **error)
{
	const gchar *argv[] = {python, "-I", "-u", helper, server, workspace, NULL};
	GSubprocess *process = g_subprocess_newv(argv, G_SUBPROCESS_FLAGS_STDIN_PIPE |
		G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, error);
	if (!process)
		return NULL;

	InsightSwiftLspTransport *transport = g_new0(InsightSwiftLspTransport, 1);
	transport->refs = 1;
	transport->process = process;
	transport->cancel = g_cancellable_new();
	transport->incoming = g_string_new(NULL);
	transport->on_line = on_line;
	transport->on_end = on_end;
	transport->data = data;
	g_input_stream_read_bytes_async(g_subprocess_get_stdout_pipe(process), 8192, G_PRIORITY_DEFAULT,
		transport->cancel, read_ready, retain(transport));
	return transport;
}

/* EN: Consume line and queue it for transport. Return false on a closed pipe
 * or when the bounded queue cannot accept another write.
 * RU: Забирает line и ставит его в очередь transport. Возвращает false для
 * закрытого канала или при заполнении ограниченной очереди записи. */
gboolean insight_swift_lsp_send(InsightSwiftLspTransport *transport, gchar *line)
{
	gsize length = strlen(line);
	if (!transport || transport->closing || length > MAX_QUEUED - transport->queued)
	{
		g_free(line);
		return FALSE;
	}
	g_queue_push_tail(&transport->outgoing, g_bytes_new_take(line, length));
	transport->queued += length;
	write_next(transport);
	return TRUE;
}

/* EN: Stop callbacks and release ownership of transport. Closing stdin lets
 * the helper shut SourceKit-LSP down even after the UI has gone away.
 * RU: Отключает обработчики и освобождает владение transport. Закрытие stdin
 * позволяет помощнику завершить SourceKit-LSP после закрытия интерфейса. */
void insight_swift_lsp_close(InsightSwiftLspTransport *transport)
{
	if (!transport)
		return;
	transport->closing = TRUE;
	transport->on_line = NULL;
	transport->on_end = NULL;
	for (GBytes *part = g_queue_pop_head(&transport->outgoing); part;
		part = g_queue_pop_head(&transport->outgoing))
	{
		transport->queued -= g_bytes_get_size(part);
		g_bytes_unref(part);
	}
	g_cancellable_cancel(transport->cancel);
	if (!transport->writing)
		g_output_stream_close(g_subprocess_get_stdin_pipe(transport->process), NULL, NULL);
	release(transport);
}
