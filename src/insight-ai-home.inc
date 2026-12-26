/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Expose the home AI wizard, sharing and remote projects in one settings window.
 * RU: Собирает мастер домашнего ИИ, общий доступ и удалённые проекты в одном окне. */
static GtkWidget *home_window;

/* EN: Reveal the existing SSH project form and close widget's launcher. data is unused.
 * RU: Показывает текущую форму проекта SSH и закрывает окно widget. data не используется. */
static void home_remote_project(GtkWidget *widget, G_GNUC_UNUSED gpointer data)
{
 gtk_widget_destroy(gtk_widget_get_toplevel(widget));
 insight_remote_ui_project();
}

/* EN: Append a named action to box and connect callback with data.
 * RU: Добавляет в box действие с name и label и связывает callback с data. */
static void home_button(GtkWidget *box, const gchar *label, const gchar *name,
 GCallback callback, gpointer data)
{
 GtkWidget *button = gtk_button_new_with_label(insight_tr(label));
 gtk_widget_set_name(button, name);
 gtk_box_pack_start(GTK_BOX(box), button, FALSE, FALSE, 0);
 g_signal_connect(button, "clicked", callback, data);
}

/* EN: Open the home AI window for widget. data is unused by either entry point.
 * RU: Открывает окно домашнего ИИ из widget. data не используется. */
void insight_ai_home_show(GtkWidget *widget, G_GNUC_UNUSED gpointer data)
{
 if (home_window)
 {
  gtk_window_present(GTK_WINDOW(home_window));
  return;
 }

 GtkWidget *parent = widget ? gtk_widget_get_toplevel(widget) : NULL;
 home_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
 gtk_widget_set_name(home_window, "insight-ai-home-window");
 gtk_window_set_title(GTK_WINDOW(home_window), insight_tr("Connect to home AI"));
 gtk_window_set_transient_for(GTK_WINDOW(home_window),
  GTK_WINDOW(GTK_IS_WINDOW(parent) ? parent : main_widgets.window));
 gtk_window_set_destroy_with_parent(GTK_WINDOW(home_window), TRUE);
 gtk_window_set_default_size(GTK_WINDOW(home_window), 430, -1);
 g_signal_connect(home_window, "destroy", G_CALLBACK(gtk_widget_destroyed), &home_window);

 GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 7);
 gtk_container_set_border_width(GTK_CONTAINER(box), 12);
 gtk_container_add(GTK_CONTAINER(home_window), box);
 insight_panel_help_attach(box, "ai-home.md");
 home_button(box, "AI runs on this computer…", "insight-ai-home-local",
  G_CALLBACK(connection_wizard), GINT_TO_POINTER(WIZARD_THIS_COMPUTER));
 home_button(box, "AI runs on another computer…", "insight-ai-home-network",
  G_CALLBACK(connection_wizard), GINT_TO_POINTER(WIZARD_OTHER_COMPUTER));
 home_button(box, "Model setup assistant…", "insight-ai-home-models",
  G_CALLBACK(connection_wizard), GINT_TO_POINTER(WIZARD_MODEL_ASSISTANT));
 home_button(box, "Share the active model…", "insight-ai-home-share",
  G_CALLBACK(share_show), NULL);
 home_button(box, "Open a remote project over SSH…", "insight-ai-home-remote-project",
  G_CALLBACK(home_remote_project), NULL);
 gtk_widget_show_all(home_window);
}
