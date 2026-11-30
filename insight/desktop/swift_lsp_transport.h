/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Declares the asynchronous editor-side transport for SourceKit-LSP.
 * RU: Объявляет асинхронный транспорт редактора для SourceKit-LSP. */

#ifndef INSIGHT_SWIFT_LSP_TRANSPORT_H
#define INSIGHT_SWIFT_LSP_TRANSPORT_H

#include <gio/gio.h>

typedef struct InsightSwiftLspTransport InsightSwiftLspTransport;
typedef void (*InsightSwiftLspLine)(const gchar *line, gpointer data);
typedef void (*InsightSwiftLspEnd)(const gchar *message, gpointer data);

InsightSwiftLspTransport *insight_swift_lsp_open(const gchar *python, const gchar *helper,
	const gchar *server, const gchar *workspace, InsightSwiftLspLine on_line,
	InsightSwiftLspEnd on_end, gpointer data, GError **error);
gboolean insight_swift_lsp_send(InsightSwiftLspTransport *transport, gchar *line);
void insight_swift_lsp_close(InsightSwiftLspTransport *transport);

#endif
