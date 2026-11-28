/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Build saved pre-launch save and post-completion output/notification controls.
 * RU: Создаёт сохраняемые настройки записи перед запуском и вывода/уведомления при завершении. */

/* EN: Append a named translated checkbox to page for v; return borrowed control, locked during preparation/process execution.
 * RU: Добавляет именованный переведённый флажок на page для v; заимствованный элемент блокируется при подготовке/выполнении. */
static GtkWidget *launch_check(CommandView *v, GtkWidget *page, const gchar *name, const gchar *label)
{
    GtkWidget *check = gtk_check_button_new_with_label("");
    gtk_widget_set_name(check, name);
    insight_i18n_key(G_OBJECT(check), "label", label);
    gtk_box_pack_start(GTK_BOX(page), check, FALSE, FALSE, 0);
    g_ptr_array_add(v->locked, check);
    return check;
}

/* EN: Add saved launch options to page for v; defaults preserve legacy no-save/manual-output behavior.
 * RU: Добавляет сохраняемые настройки запуска на page для v; по умолчанию прежние отсутствие записи и ручной вывод. */
static void launch_options(CommandView *v, GtkWidget *page)
{
    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    insight_i18n_key(G_OBJECT(label), "label", "Save before launch");
    gtk_box_pack_start(GTK_BOX(page), label, FALSE, FALSE, 0);
    v->save_mode = gtk_combo_box_text_new();
    gtk_widget_set_name(v->save_mode, "insight-custom-save-mode");
    const gchar *labels[] = {"Do not save files", "Save modified current file", "Save all modified files"};
    for (guint i = 0; i < G_N_ELEMENTS(labels); i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(v->save_mode), insight_tr(labels[i]));
    gtk_combo_box_set_active(GTK_COMBO_BOX(v->save_mode), INSIGHT_COMMAND_SAVE_NONE);
    insight_i18n_key(G_OBJECT(v->save_mode), "tooltip-text",
        "Run only: preflight writable absolute filenames, then use normal editor saving. Preview never saves.");
    gtk_box_pack_start(GTK_BOX(page), v->save_mode, FALSE, FALSE, 0);
    g_ptr_array_add(v->locked, v->save_mode);
    v->open_stdout = launch_check(v, page, "insight-custom-auto-stdout", "Open successful stdout in a new buffer on completion");
    insight_i18n_key(G_OBJECT(v->open_stdout), "tooltip-text",
        "Complete nonempty UTF-8 stdout up to 1 MiB, exit 0 only. Stop, Clear and closing the tool suppress automatic buffers.");
    v->beep = launch_check(v, page, "insight-custom-beep", "Beep when command finishes");
}

/* EN: Repaint save choices for v on language changes, preserving the selected mode and editing state.
 * RU: Обновляет варианты сохранения v при смене языка, сохраняя выбранный режим и состояние редактирования. */
static void launch_options_locale(CommandView *v)
{
    gint at = gtk_combo_box_get_active(GTK_COMBO_BOX(v->save_mode));
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(v->save_mode));
    const gchar *labels[] = {"Do not save files", "Save modified current file", "Save all modified files"};
    for (guint i = 0; i < G_N_ELEMENTS(labels); i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(v->save_mode), insight_tr(labels[i]));
    gtk_combo_box_set_active(GTK_COMBO_BOX(v->save_mode), at);
}
