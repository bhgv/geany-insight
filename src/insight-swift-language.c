/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Connects Swift workspaces, open editor buffers and native language actions.
 * RU: Связывает проекты Swift, открытые буферы и языковые команды редактора. */

#include "geany.h"

#include <string.h>

#include "document.h"
#include "filetypes.h"
#include "geanyobject.h"
#include "insight-help.h"
#include "insight-i18n.h"
#include "insight-swift-language.h"
#include "insight-swift-playground.h"
#include "insight-workbench.h"
#include "msgwindow.h"
#include "navqueue.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "utils.h"
#include "../insight/desktop/replace_files.h"
#include "../insight/desktop/swift_lsp_transport.h"

#define SWIFT_DOCUMENT_MAX (2 * 1024 * 1024)
#define SWIFT_SESSION_DOCUMENTS 64
#define SWIFT_DIAGNOSTIC_ERROR 30
#define SWIFT_DIAGNOSTIC_WARNING 31
#define SWIFT_SCI(sci, message, wparam, lparam) scintilla_send_message(sci, message, wparam, lparam)

typedef struct
{
	gint line;
	gint column;
	gint end_line;
	gint end_column;
} SwiftSpan;

typedef struct
{
	gchar *uri;
	SwiftSpan span;
} SwiftLocation;

typedef enum
{
	SWIFT_COMPLETION,
	SWIFT_DEFINITION,
	SWIFT_REFERENCES,
	SWIFT_HOVER,
	SWIFT_ACTION_COUNT
} SwiftAction;

typedef struct
{
	guint id;
	gchar *uri;
	gchar *encoded_uri;
	gint version;
	gint sent;
} SwiftBuffer;

typedef struct
{
	SwiftAction action;
	gint id;
	guint document;
	gint position;
	gint version;
	guint64 revision;
	gsize prefix;
	gboolean forced;
	gchar *hover;
	GPtrArray *items;
} SwiftRequest;

static struct
{
	InsightSwiftLspTransport *transport;
	GHashTable *buffers;
	SwiftRequest *requests[SWIFT_ACTION_COUNT];
	SwiftRequest *completion;
	gchar *root;
	gint next_version;
	gint next_request;
	guint64 revision;
	guint64 edit_revision;
	guint sync_timer;
	guint completion_timer;
	gulong handlers[5];
	gboolean ready;
	gboolean definition_fallback;
	GtkWidget *page;
	GtkWidget *tabs;
	GtkWidget *status;
	GtkWidget *workspace;
	GtkWidget *stop;
	GtkListStore *diagnostics;
	GtkListStore *locations;
} swift;

#include "insight-swift/positions.inc"
#include "insight-swift/display.inc"

/* EN: Release the URI fields and buffer information in data.
 * RU: Освобождает поля URI и сведения о буфере из data. */
static void swift_buffer_free(gpointer data)
{
	SwiftBuffer *buffer = data;
	g_free(buffer->uri);
	g_free(buffer->encoded_uri);
	g_free(buffer);
}

/* EN: Return whether doc is an open Swift buffer backed by a named local file.
 * RU: Проверяет, открыт ли doc как буфер Swift локального файла. */
static gboolean swift_named_document(const GeanyDocument *doc)
{
	return DOC_VALID(doc) && doc->real_path && g_path_is_absolute(doc->real_path) &&
		doc->file_type == filetypes_lookup_by_name("Swift");
}

/* EN: Find the closest Package.swift above filename, or return its directory
 * for a standalone file. The caller owns the returned native path.
 * RU: Ищет ближайший Package.swift над filename или возвращает каталог файла
 * для одиночного исходника. Вызывающий владеет полученным путём. */
static gchar *swift_workspace_root(const gchar *filename)
{
	gchar *directory = g_path_get_dirname(filename);
	gchar *candidate = g_strdup(directory);
	for (;;)
	{
		gchar *manifest = g_build_filename(candidate, "Package.swift", NULL);
		gboolean package = g_file_test(manifest, G_FILE_TEST_IS_REGULAR);
		g_free(manifest);
		if (package)
		{
			g_free(directory);
			return candidate;
		}
		gchar *parent = g_path_get_dirname(candidate);
		gboolean at_root = g_str_equal(parent, candidate);
		g_free(candidate);
		candidate = parent;
		if (at_root)
			break;
	}
	g_free(candidate);
	return directory;
}

/* EN: Look up doc in the active session without registering it.
 * RU: Ищет doc в активном сеансе без регистрации. */
static SwiftBuffer *swift_buffer(const GeanyDocument *doc)
{
	return swift.buffers && DOC_VALID(doc) ?
		g_hash_table_lookup(swift.buffers, GUINT_TO_POINTER(doc->id)) : NULL;
}

/* EN: Register doc when it belongs to the active Swift workspace. Return
 * its live record or NULL if the document is unavailable or outside the root.
 * RU: Регистрирует doc в активном проекте Swift. Возвращает запись буфера
 * либо NULL, если документ недоступен или находится за пределами проекта. */
static SwiftBuffer *swift_remember(GeanyDocument *doc)
{
	SwiftBuffer *buffer = swift_buffer(doc);
	if (buffer || !swift.buffers || !swift_named_document(doc) ||
		g_hash_table_size(swift.buffers) >= SWIFT_SESSION_DOCUMENTS)
		return buffer;
	gchar *root = swift_workspace_root(doc->real_path);
	gboolean belongs = g_str_equal(root, swift.root);
	g_free(root);
	if (!belongs)
		return NULL;
	gchar *uri = g_filename_to_uri(doc->real_path, NULL, NULL);
	if (!uri)
		return NULL;
	buffer = g_new0(SwiftBuffer, 1);
	buffer->uri = uri;
	buffer->encoded_uri = g_base64_encode((const guchar *)uri, strlen(uri));
	buffer->id = doc->id;
	buffer->version = ++swift.next_version;
	swift.revision++;
	g_hash_table_insert(swift.buffers, GUINT_TO_POINTER(buffer->id), buffer);
	return buffer;
}

/* EN: Queue a text snapshot for buffer at its current version. Return false
 * if the document, UTF-8 text or transport queue is unavailable.
 * RU: Ставит снимок текста buffer текущей версии в очередь. Возвращает false,
 * если документ, текст UTF-8 либо очередь недоступны. */
static gboolean swift_sync(SwiftBuffer *buffer)
{
	if (buffer->sent == buffer->version)
		return TRUE;
	GeanyDocument *doc = document_find_by_id(buffer->id);
	if (!swift_named_document(doc))
		return FALSE;
	ScintillaObject *sci = doc->editor->sci;
	gint length = sci_get_length(sci);
	if (length > SWIFT_DOCUMENT_MAX)
		return FALSE;
	gchar *text = sci_get_contents(sci, length + 1);
	if (!g_utf8_validate(text, length, NULL))
	{
		g_free(text);
		return FALSE;
	}
	gchar *encoded = g_base64_encode((const guchar *)text, length);
	g_free(text);
	gboolean sent = insight_swift_lsp_send(swift.transport,
		g_strdup_printf("sync\t%s\t%d\t%s\n", buffer->encoded_uri, buffer->version, encoded));
	g_free(encoded);
	if (sent)
		buffer->sent = buffer->version;
	return sent;
}

/* EN: Queue dirty snapshots for all tracked Swift buffers. Return whether all were queued.
 * RU: Ставит изменившиеся снимки отслеживаемых буферов Swift в очередь. Возвращает успех для всех. */
static gboolean swift_sync_all(void)
{
	GHashTableIter iterator;
	gpointer value;
	gboolean complete = TRUE;
	g_hash_table_iter_init(&iterator, swift.buffers);
	while (g_hash_table_iter_next(&iterator, NULL, &value))
		if (!swift_sync(value))
			complete = FALSE;
	return complete;
}

/* EN: Flush debounced document updates. data is unused and the timer ends.
 * RU: Отправляет отложенные изменения. data не используется, таймер завершается. */
static gboolean swift_sync_idle(gpointer data)
{
	(void)data;
	swift.sync_timer = 0;
	swift_sync_all();
	return G_SOURCE_REMOVE;
}

/* EN: Forget doc and send didClose when the server has seen that buffer.
 * RU: Удаляет запись doc и отправляет didClose, если сервер получил буфер. */
static void swift_forget(GeanyDocument *doc)
{
	SwiftBuffer *buffer = swift_buffer(doc);
	if (!buffer)
		return;
	if (buffer->sent)
		insight_swift_lsp_send(swift.transport, g_strdup_printf("close\t%s\n", buffer->encoded_uri));
	swift_clear_diagnostics(buffer);
	g_hash_table_remove(swift.buffers, GUINT_TO_POINTER(doc->id));
	swift.revision++;
}

#include "insight-swift/requests.inc"
#include "insight-swift/calls.inc"
#include "insight-swift/rename-plan.inc"
#include "insight-swift/rename.inc"
#include "insight-swift/session.inc"
