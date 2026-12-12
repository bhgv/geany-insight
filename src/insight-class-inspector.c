/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Own modeless class-inspection windows and immutable worker reports; source editing and interpreter execution are excluded.
 * RU: Управляет немодальными окнами исследования классов и неизменяемыми отчётами; правка исходников и исполнение интерпретатора не выполняются. */
#include "geany.h"
#include "insight-class-inspector.h"
#include "insight-workbench.h"
#include "insight-i18n.h"
#include "insight-ai-search.h"
#include "insight-help.h"
#include "document.h"
#include "filetypes.h"
#include "highlighting.h"
#include "sciwrappers.h"
#include "project.h"
#include "utils.h"
#include "ui_utils.h"
#include "navqueue.h"
#include "../insight/desktop/class_report.h"
#include "../insight/desktop/clang_backend.h"
#include "../insight/desktop/class_python.h"
#include "../insight/desktop/replace_files.h"
#include <string.h>
#define CLASS_STATE "insight-class-inspector-state"
#define SEND(s,m,w,l) scintilla_send_message(s,m,w,l)
enum { CLASS_NAME, CLASS_OWNER, CLASS_SIGNATURE, CLASS_STATUS, CLASS_LOCATION, CLASS_ROW, CLASS_COLUMNS };
enum { CLASS_PAGE_COUNT = INSIGHT_CLASS_DATA + 1 };
typedef struct {
    GtkWidget *window, *query, *inspect, *stop, *status, *friends, *open, *drill, *filter, *preview_label, *tabs;
    GtkWidget *descendants, *tables[CLASS_PAGE_COUNT];
    GtkTreeStore *tree;
    GtkListStore *lists[CLASS_PAGE_COUNT - 1];
    ScintillaObject *preview;
    InsightClassReport *report;
    InsightClassRow *selected;
    GHashTable *inputs;
    gchar *origin, *project;
    guint origin_id, caret;
    gboolean python, busy, closed, setting, dirty;
    InsightClassPage initial_page;
    guint64 serial;
    guint retry_source;
    gint64 retry_until;
    GCancellable *cancel;
} ClassView;
typedef struct {
    gchar *origin, *query, *root, *resources, *member_filter;
    GPtrArray *paths;
    GHashTable *inputs;
    guint64 serial;
    guint caret;
    gboolean python, prefer_methods;
    InsightClassReport *report;
    InsightReportSnapshot *scope;
} ClassJob;
static void class_inspect(GtkWidget *, gpointer);

/* EN: Display translated text in view if its native window is still live.
 * RU: Показывает переведённый text в view, если нативное окно ещё живо. */
static void class_status(ClassView *view, const gchar *text)
{
    if (!view->closed)
        gtk_label_set_text(GTK_LABEL(view->status), insight_tr(text));
}

/* EN: Update view's worker/navigation controls and expose busy state for native integration checks.
 * RU: Обновляет действия работника/навигации view и публикует занятость для нативных интеграционных проверок. */
static void class_controls(ClassView *view)
{
    if (view->closed)
        return;
    gboolean pending = view->busy || view->retry_source;
    gtk_widget_set_sensitive(view->inspect, !pending);
    gtk_widget_set_sensitive(view->stop, pending);
    gboolean target = !pending && !view->dirty && view->selected && view->selected->path;
    gtk_widget_set_sensitive(view->open, target);
    gboolean type = target && (!strcmp(view->selected->state, "Selected class") ||
        !strcmp(view->selected->state, "Base class") || !strcmp(view->selected->state, "MRO entry") ||
        !strcmp(view->selected->state, "Friend class"));
    gtk_widget_set_sensitive(view->drill, type);
    if (view->descendants)
        gtk_widget_set_sensitive(view->descendants, !pending && !view->dirty && view->report && view->project);
    g_object_set_data(G_OBJECT(view->window), "insight-class-inspector-busy", GINT_TO_POINTER(pending));
}

/* EN: Free owned view data after asynchronous references to its window have completed.
 * RU: Освобождает собственные данные view data после завершения асинхронных ссылок на окно. */
static void class_view_free(gpointer data)
{
    ClassView *view = data;
    insight_class_report_free(view->report);
    if (view->inputs)
        g_hash_table_unref(view->inputs);
    g_clear_object(&view->cancel);
    g_free(view->origin);
    g_free(view->project);
    g_free(view);
}

/* EN: Remove view's automatic retry and cancel any running worker.
 * RU: Снимает автоматический повтор view и отменяет запущенный анализ. */
static void class_cancel(ClassView *view)
{
    if (view->retry_source)
    {
        g_source_remove(view->retry_source);
        view->retry_source = 0;
    }
    view->retry_until = 0;
    if (view->cancel)
        g_cancellable_cancel(view->cancel);
}

/* EN: Mark window's view closed and cancel analysis; data is unused and retained jobs never touch destroyed child widgets.
 * RU: Отмечает view окна window закрытым и отменяет анализ; data не используется, оставшиеся задачи не обращаются к уничтоженным виджетам. */
static void class_destroyed(GtkWidget *window, gpointer data)
{
    (void)data;
    ClassView *view = g_object_get_data(G_OBJECT(window), CLASS_STATE);
    view->closed = TRUE;
    class_cancel(view);
}

/* EN: Invalidate view on class-query edits; editable is unused and pending results are cancelled/discarded.
 * RU: Делает view устаревшим при смене класса; editable не используется, ожидающие результаты отменяются/отбрасываются. */
static void class_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    ClassView *view = data;
    view->dirty = TRUE;
    view->serial++;
    class_cancel(view);
    class_status(view, "Enter a class name or leave it empty for the captured caret, then Inspect / Refresh.");
    class_controls(view);
}

/* EN: Cancel view's current request; widget is unused and no source buffer is changed.
 * RU: Отменяет текущий запрос view; widget не используется, исходные буферы не меняются. */
static void class_stop(GtkWidget *widget, gpointer data)
{
    (void)widget;
    ClassView *view = data;
    view->dirty = TRUE;
    view->serial++;
    class_cancel(view);
    class_status(view, "Class inspection cancelled. Sources are unchanged.");
    class_controls(view);
}

#include "insight-class-inspector/sources.inc"
#include "insight-class-inspector/review.inc"
#include "insight-class-inspector/project-definitions.inc"
#include "insight-class-inspector/jobs.inc"
#include "insight-class-inspector/window.inc"

/* EN: Install one inspector command in navigation menu and the editor popup; Python remains available without the optional Clang backend.
 * RU: Устанавливает инспектор в menu навигации и меню редактора; Python доступен без необязательного backend Clang. */
void insight_class_inspector_init(GtkWidget *menu)
{
    GtkWidget *parents[] = {menu, main_widgets.editor_menu};
    for (guint n = 0; n < G_N_ELEMENTS(parents); n++)
    {
        if (!parents[n])
            continue;
        GtkWidget *item = gtk_menu_item_new_with_label(insight_tr("Inspect C++ / Python Class…"));
        insight_i18n_key(G_OBJECT(item), "label", "Inspect C++ / Python Class…");
        gtk_widget_set_name(item, n ? "insight-class-inspector-popup" : "insight-class-inspector-menu");
        g_signal_connect(item, "activate", G_CALLBACK(class_open), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(parents[n]), item);
        gtk_widget_show(item);
    }
}
