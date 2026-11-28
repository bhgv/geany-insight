/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Own modeless compiler-bound rename review windows and native command entry points.
 * RU: Управляет немодальными окнами предпросмотра переименования по компилятору и нативными командами. */
#include "geany.h"
#include "insight-rename.h"
#include "insight-workbench.h"
#include "insight-i18n.h"
#include "insight-help.h"
#include "document.h"
#include "filetypes.h"
#include "highlighting.h"
#include "sciwrappers.h"
#include "project.h"
#include "ui_utils.h"
#include "../insight/desktop/semantic_rename.h"
#include <string.h>
#define RENAME_STATE "insight-rename-state"
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
typedef struct {
    GtkWidget *window, *name, *preview, *stop, *apply, *status, *hits;
    GtkListStore *model;
    ScintillaObject *code[2];
    gchar *origin, *origin_text, *project_file;
    guint origin_id, offset;
    guint64 serial;
    gboolean closed, busy, dirty;
    GCancellable *cancel;
    InsightRenameBatch *batch;
} RenameView;
typedef struct {
    InsightRenameBatch *batch;
    guint64 serial;
} RenameJob;
enum { RENAME_PATH, RENAME_LINE, RENAME_COLUMN, RENAME_FILE, RENAME_HIT, RENAME_COLUMNS };
static void rename_preview(GtkWidget *, gpointer);
static void rename_apply(GtkWidget *, gpointer);

/* EN: Display translated message in view without retaining the supplied string.
 * RU: Показывает переведённое message в view без сохранения переданной строки. */
static void rename_status(RenameView *view, const gchar *message)
{
    if (!view->closed)
        gtk_label_set_text(GTK_LABEL(view->status), insight_tr(message));
}

/* EN: Refresh view's action sensitivity and expose busy state to native integration checks.
 * RU: Обновляет доступность действий view и публикует занятость для нативных интеграционных проверок. */
static void rename_controls(RenameView *view)
{
    if (view->closed)
        return;
    gtk_widget_set_sensitive(view->preview, !view->busy);
    gtk_widget_set_sensitive(view->stop, view->busy);
    gtk_widget_set_sensitive(view->apply, !view->busy && !view->dirty && view->batch && view->batch->hits);
    g_object_set_data(G_OBJECT(view->window), "insight-rename-busy", GINT_TO_POINTER(view->busy));
}

/* EN: Release owned window state data after every asynchronous window reference has gone away.
 * RU: Освобождает собственное состояние окна data после исчезновения всех асинхронных ссылок на окно. */
static void rename_view_free(gpointer data)
{
    RenameView *view = data;
    insight_rename_batch_free(view->batch);
    g_clear_object(&view->cancel);
    g_free(view->origin);
    g_free(view->origin_text);
    g_free(view->project_file);
    g_free(view);
}

/* EN: Mark widget's view closed, cancel pending work, and prevent callbacks from touching destroyed children; data is unused.
 * RU: Помечает view окна widget закрытым, отменяет работу и запрещает доступ к уничтоженным детям; data не используется. */
static void rename_destroyed(GtkWidget *widget, gpointer data)
{
    (void)data;
    RenameView *view = g_object_get_data(G_OBJECT(widget), RENAME_STATE);
    view->closed = TRUE;
    if (view->cancel)
        g_cancellable_cancel(view->cancel);
}

/* EN: Invalidate view on new-name edits; editable is unused and an in-flight proof request is cancelled.
 * RU: Делает view устаревшим при смене имени; editable не используется, текущий запрос доказательств отменяется. */
static void rename_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    RenameView *view = data;
    view->serial++;
    view->dirty = TRUE;
    if (view->cancel)
        g_cancellable_cancel(view->cancel);
    rename_status(view, "Choose a fresh identifier, then Preview the complete rename.");
    rename_controls(view);
}

/* EN: Stop view's pending analysis; widget is unused and no editor source is changed.
 * RU: Останавливает текущий анализ view; widget не используется, исходники редактора не меняются. */
static void rename_stop(GtkWidget *widget, gpointer data)
{
    (void)widget;
    RenameView *view = data;
    view->serial++;
    view->dirty = TRUE;
    if (view->cancel)
        g_cancellable_cancel(view->cancel);
    rename_status(view, "Rename cancelled. Nothing changed.");
    rename_controls(view);
}

#include "insight-rename/capture.inc"
#include "insight-rename/review.inc"
#include "insight-rename/jobs.inc"
#include "insight-rename/apply.inc"
#include "insight-rename/window.inc"

/* EN: Install menu and editor-popup rename actions; menu is the native Clang submenu, and unavailable backends disable both.
 * RU: Устанавливает переименование в menu подменю Clang и контекстное меню редактора; без backend обе команды недоступны. */
void insight_rename_init(GtkWidget *menu)
{
    GtkWidget *parents[] = {menu, main_widgets.editor_menu};
    for (guint n = 0; n < G_N_ELEMENTS(parents); n++)
    {
        if (!parents[n])
            continue;
        GtkWidget *item = gtk_menu_item_new_with_label(insight_tr("Rename C/C++ Symbol…"));
        insight_i18n_key(G_OBJECT(item), "label", "Rename C/C++ Symbol…");
        gtk_widget_set_name(item, n ? "insight-rename-popup" : "insight-rename-menu");
        gtk_widget_set_sensitive(item, insight_clang_available());
        g_signal_connect(item, "activate", G_CALLBACK(rename_open), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(parents[n]), item);
        gtk_widget_show(item);
    }
}
