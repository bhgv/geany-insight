/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Persist verified HDL function owners and query bounded, explicitly lexical caller/callee branches.
 * RU: Сохраняет проверенных владельцев HDL-вызовов и запрашивает ограниченные явно лексические ветки вызывающих/вызываемых. */
#ifndef INSIGHT_HDL_CALLS_H
#define INSIGHT_HDL_CALLS_H
#include <gio/gio.h>
#include "../core/index.h"
typedef struct {
    const gchar *name, *scope, *signature;
    gulong line;
} InsightHdlFunction;
gchar *insight_hdl_function_id(const gchar *, const gchar *, const gchar *, gulong);
gboolean insight_hdl_calls_update(InsightIndex *, const gchar *, const gchar *, const InsightHdlFunction *,
    gsize, GCancellable *, GError **);
/* Owned array of owned InsightSymbol rows; total includes rows beyond limit. NULL/error on cancellation/invalid input.
 * @hdledge is a lexical candidate, @hdlampiguous/@hdlunknown never assert resolved callee identity. */
GPtrArray *insight_hdl_calls_branch(const InsightIndex *, const gchar *, gboolean, guint,
    gsize *, GCancellable *, GError **);
#endif
