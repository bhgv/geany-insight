/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Launch and stop the authenticated home chat share for a frozen connection profile.
 * RU: Запускает и останавливает общий доступ к чату на выбранном профиле подключения. */
typedef struct
{
 GtkWidget *dialog, *bind, *port, *address, *key, *start, *stop, *copy, *status;
 GSubprocess *process;
 GCancellable *cancel;
 gboolean closed;
} AiShare;

typedef struct
{
 GSubprocess *process;
 gchar *packet, *address, *name;
} ShareStart;

static GtkWidget *share_window;

/* EN: Release request data, wiping the upstream configuration and credentials.
 * RU: Освобождает данные запуска data и обнуляет настройки и секреты подключения. */
static void share_start_free(gpointer data)
{
 ShareStart *job = data;
 g_object_unref(job->process);
 secret_free(job->packet);
 g_free(job->address);
 g_free(job->name);
 g_free(job);
}

/* EN: Write startup data to the helper and return its readiness line. object is unused.
 * cancel interrupts startup; task receives a startup error if the child exits early.
 * RU: Отправляет данные запуска помощнику и возвращает строку готовности. object не используется.
 * cancel прерывает запуск, task получает ошибку, если процесс завершился раньше времени. */
static void share_worker(GTask *task, G_GNUC_UNUSED gpointer object, gpointer data, GCancellable *cancel)
{
 ShareStart *job = data;
 GError *error = NULL;
 gboolean ok = g_output_stream_write_all(g_subprocess_get_stdin_pipe(job->process), job->packet,
  strlen(job->packet), NULL, cancel, &error);
 g_clear_pointer(&job->packet, secret_free);
 if (!ok)
 {
  g_task_return_error(task, error);
  return;
 }

 GDataInputStream *output = g_data_input_stream_new(g_subprocess_get_stdout_pipe(job->process));
 g_data_input_stream_set_newline_type(output, G_DATA_STREAM_NEWLINE_TYPE_ANY);
 gchar *line = g_data_input_stream_read_line(output, NULL, cancel, &error);
 g_object_unref(output);
 if (line)
  g_task_return_pointer(task, line, (GDestroyNotify)secret_free);
 else if (error)
  g_task_return_error(task, error);
 else
  g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "The AI sharing helper exited during startup.");
}

/* EN: Clear share credentials and enable the listening form for a new session.
 * RU: Очищает ключи share и включает поля адреса для нового сеанса. */
static void share_reset(AiShare *share)
{
 gtk_entry_set_text(GTK_ENTRY(share->address), "");
 gtk_entry_set_text(GTK_ENTRY(share->key), "");
 gtk_widget_set_sensitive(share->start, TRUE);
 gtk_widget_set_sensitive(share->bind, TRUE);
 gtk_widget_set_sensitive(share->port, TRUE);
 gtk_widget_set_sensitive(share->stop, FALSE);
 gtk_widget_set_sensitive(share->copy, FALSE);
}

/* EN: Stop the child and cancel pending startup in share, which may be closing.
 * RU: Останавливает процесс и отменяет запуск в share, в том числе при закрытии окна. */
static void share_shutdown(AiShare *share)
{
 if (share->cancel)
  g_cancellable_cancel(share->cancel);
 if (share->process)
  g_subprocess_force_exit(share->process);
 g_clear_object(&share->cancel);
 g_clear_object(&share->process);
}

/* EN: Reflect unexpected process exit process/result in the live window dialog.
 * RU: Показывает неожиданный выход process/result в открытом окне dialog. */
static void share_exited(GObject *process, GAsyncResult *result, gpointer dialog)
{
 AiShare *share = g_object_get_data(G_OBJECT(dialog), "insight-ai-share");
 g_subprocess_wait_finish(G_SUBPROCESS(process), result, NULL);
 if (!share->closed && G_OBJECT(share->process) == process)
 {
  share_shutdown(share);
  share_reset(share);
  gtk_label_set_text(GTK_LABEL(share->status), insight_tr("The AI share has stopped."));
 }
 g_object_unref(dialog);
}

/* EN: Publish the URL and fresh token when startup result for object is ready. data is unused.
 * RU: Показывает адрес и новый ключ по результату запуска result окна object. data не используется. */
static void share_ready(GObject *object, GAsyncResult *result, G_GNUC_UNUSED gpointer data)
{
 AiShare *share = g_object_get_data(object, "insight-ai-share");
 GTask *task = G_TASK(result);
 ShareStart *job = g_task_get_task_data(task);
 GError *error = NULL;
 gchar *line = g_task_propagate_pointer(task, &error);
 if (!share->closed && share->process == job->process)
 {
  gchar **reply = line ? g_strsplit(line, "\t", 3) : NULL;
  gboolean ready = reply && g_strv_length(reply) == 3 && !strcmp(reply[0], "READY") &&
   *reply[1] && *reply[2];
  if (ready)
  {
   gboolean ipv6 = strchr(job->address, ':') != NULL;
   gchar *url = g_strdup_printf(ipv6 ? "http://[%s]:%s" : "http://%s:%s", job->address, reply[1]);
   gtk_entry_set_text(GTK_ENTRY(share->address), url);
   gtk_entry_set_text(GTK_ENTRY(share->key), reply[2]);
   gtk_widget_set_sensitive(share->copy, TRUE);
   gchar *status = g_strdup_printf(insight_tr("Sharing %s while this window is open."), job->name);
   gtk_label_set_text(GTK_LABEL(share->status), status);
   g_free(status);
   g_subprocess_wait_async(share->process, NULL, share_exited, g_object_ref(object));
   g_free(url);
  }
  else
  {
   share_shutdown(share);
   share_reset(share);
   gtk_label_set_text(GTK_LABEL(share->status), insight_tr(!g_strcmp0(line, "INVALID") ?
    "Check the selected model, upstream URL and private listening address." :
    !g_strcmp0(line, "LISTEN_FAILED") ? "Could not listen on that address and port." :
    "The AI sharing helper exited during startup."));
  }
  if (ready)
   memset(reply[2], 0, strlen(reply[2]));
  g_strfreev(reply);
 }
 secret_free(line);
 g_clear_error(&error);
}

/* EN: Start sharing the currently active local model from share. button is unused.
 * RU: Запускает общий доступ share к активной локальной модели. button не используется. */
static void share_start(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
 AiShare *share = data;
 init();
 Profile *profile = active < profiles->len ? g_ptr_array_index(profiles, active) : NULL;
 if (!profile || !*profile->model)
 {
  gtk_label_set_text(GTK_LABEL(share->status), insight_tr("Activate a saved AI model profile before sharing."));
  return;
 }

 const gchar *host = gtk_entry_get_text(GTK_ENTRY(share->bind));
 GInetAddress *address = g_inet_address_new_from_string(host);
 if (!address)
 {
  gtk_label_set_text(GTK_LABEL(share->status), insight_tr("Enter a numeric loopback or private listening address."));
  return;
 }
 gchar *listen = g_inet_address_to_string(address);
 g_object_unref(address);
 guint port = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(share->port));
 const gchar *generic_ids[] = { "openai", "xai", "deepseek", "qwen", "compatible" };
 const gchar *provider_id = insight_ai_provider_id(profile->provider);
 if (!provider_id)
  provider_id = generic_ids[profile->provider];
 const gchar *upstream[] = { profile->endpoint, profile->model, profile_key(profile) };
 gchar *encoded[G_N_ELEMENTS(upstream)];
 for (guint i = 0; i < G_N_ELEMENTS(upstream); i++)
 {
  if (!bounded(upstream[i], limits[i == 2 ? 4 : i + 1]))
  {
   for (guint n = 0; n < i; n++)
    secret_free(encoded[n]);
   g_free(listen);
   gtk_label_set_text(GTK_LABEL(share->status), insight_tr("AI connection fields exceed their size limits"));
   return;
  }
  encoded[i] = g_base64_encode((const guchar *)upstream[i], strlen(upstream[i]));
 }
 gchar *packet = g_strdup_printf("%s\t%s\t%u\t%s\t%s\t%s\n",
  provider_id, listen, port, encoded[0], encoded[1], encoded[2]);
 for (guint i = 0; i < G_N_ELEMENTS(encoded); i++)
  secret_free(encoded[i]);

 gchar *helper = g_build_filename(app->datadir, "insight", "tools", "ai_share.py", NULL);
 const gchar *args[] = { profile->python, "-I", helper, NULL };
 GError *error = NULL;
 share->process = g_subprocess_newv(args, G_SUBPROCESS_FLAGS_STDIN_PIPE |
  G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, &error);
 g_free(helper);
 if (!share->process)
 {
  gtk_label_set_text(GTK_LABEL(share->status),
   insight_tr("Could not start Python. Select a working Python 3 executable."));
  g_clear_error(&error);
  secret_free(packet);
  g_free(listen);
  return;
 }

 share->cancel = g_cancellable_new();
 ShareStart *job = g_new0(ShareStart, 1);
 job->process = g_object_ref(share->process);
 job->packet = packet;
 job->address = listen;
 job->name = g_strdup(profile->name);
 gtk_widget_set_sensitive(share->start, FALSE);
 gtk_widget_set_sensitive(share->bind, FALSE);
 gtk_widget_set_sensitive(share->port, FALSE);
 gtk_widget_set_sensitive(share->stop, TRUE);
 gtk_label_set_text(GTK_LABEL(share->status), insight_tr("Starting the AI share…"));
 GTask *task = g_task_new(share->dialog, share->cancel, share_ready, NULL);
 g_task_set_task_data(task, job, share_start_free);
 g_task_run_in_thread(task, share_worker);
 g_object_unref(task);
}

/* EN: Stop sharing from share and revoke access for the current key. button is unused.
 * RU: Останавливает доступ share и отзывает текущий ключ. button не используется. */
static void share_stop(G_GNUC_UNUSED GtkButton *button, gpointer data)
{
 AiShare *share = data;
 share_shutdown(share);
 share_reset(share);
 gtk_label_set_text(GTK_LABEL(share->status), insight_tr("The AI share has stopped."));
}

/* EN: Copy the active share key into the clipboard selected by button.
 * RU: Копирует активный ключ share в буфер обмена, выбранный кнопкой button. */
static void share_copy(GtkButton *button, gpointer data)
{
 AiShare *share = data;
 GtkClipboard *clipboard = gtk_widget_get_clipboard(GTK_WIDGET(button), GDK_SELECTION_CLIPBOARD);
 gtk_clipboard_set_text(clipboard, gtk_entry_get_text(GTK_ENTRY(share->key)), -1);
}

/* EN: Make pending callbacks harmless and stop the child when widget closes.
 * RU: Отключает ожидающие обработчики и останавливает процесс при закрытии widget. */
static void share_destroyed(G_GNUC_UNUSED GtkWidget *widget, gpointer data)
{
 AiShare *share = data;
 share->closed = TRUE;
 share_shutdown(share);
 share_window = NULL;
}

/* EN: Add field with label to row in grid and make the label focus its control.
 * RU: Добавляет field с label в строку row сетки grid и связывает подпись с полем. */
static void share_field(GtkWidget *grid, guint row, const gchar *label, GtkWidget *field)
{
 GtkWidget *title = gtk_label_new(insight_tr(label));
 gtk_label_set_xalign(GTK_LABEL(title), 0);
 gtk_label_set_mnemonic_widget(GTK_LABEL(title), field);
 gtk_widget_set_hexpand(field, TRUE);
 gtk_grid_attach(GTK_GRID(grid), title, 0, row, 1, 1);
 gtk_grid_attach(GTK_GRID(grid), field, 1, row, 1, 1);
}

/* EN: Open the share settings under widget. data is unused. Listening begins only when Start is clicked.
 * RU: Открывает общий доступ из widget. data не используется. Прослушивание начинается по кнопке запуска. */
static void share_show(GtkWidget *widget, G_GNUC_UNUSED gpointer data)
{
 if (share_window)
 {
  gtk_window_present(GTK_WINDOW(share_window));
  return;
 }
 AiShare *share = g_new0(AiShare, 1);
 GtkWidget *parent = gtk_widget_get_toplevel(widget);
 share_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
 share->dialog = share_window;
 gtk_widget_set_name(share_window, "insight-ai-share-window");
 gtk_window_set_title(GTK_WINDOW(share_window), insight_tr("Share AI"));
 gtk_window_set_transient_for(GTK_WINDOW(share_window), GTK_WINDOW(parent));
 gtk_window_set_destroy_with_parent(GTK_WINDOW(share_window), TRUE);
 gtk_window_set_default_size(GTK_WINDOW(share_window), 560, -1);
 g_object_set_data_full(G_OBJECT(share_window), "insight-ai-share", share, g_free);
 g_signal_connect(share_window, "destroy", G_CALLBACK(share_destroyed), share);

 GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
 gtk_container_set_border_width(GTK_CONTAINER(box), 12);
 gtk_container_add(GTK_CONTAINER(share_window), box);
 insight_panel_help_attach(box, "ai-home.md");
 wizard_label(box, insight_tr("The share uses the active AI profile at startup. The profile’s provider receives the client prompts."));
 GtkWidget *grid = gtk_grid_new();
 gtk_grid_set_row_spacing(GTK_GRID(grid), 5);
 gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
 gtk_box_pack_start(GTK_BOX(box), grid, FALSE, FALSE, 0);

 share->bind = gtk_entry_new();
 gtk_widget_set_name(share->bind, "insight-ai-share-bind");
 gtk_entry_set_max_length(GTK_ENTRY(share->bind), 64);
 gtk_entry_set_text(GTK_ENTRY(share->bind), "127.0.0.1");
 share_field(grid, 0, "Listening IP", share->bind);
 share->port = gtk_spin_button_new_with_range(0, 65535, 1);
 gtk_widget_set_name(share->port, "insight-ai-share-port");
 gtk_spin_button_set_value(GTK_SPIN_BUTTON(share->port), 8765);
 share_field(grid, 1, "Port (0: choose automatically)", share->port);
 share->address = gtk_entry_new();
 gtk_widget_set_name(share->address, "insight-ai-share-address");
 gtk_editable_set_editable(GTK_EDITABLE(share->address), FALSE);
 share_field(grid, 2, "Share address", share->address);
 share->key = gtk_entry_new();
 gtk_widget_set_name(share->key, "insight-ai-share-key");
 gtk_entry_set_visibility(GTK_ENTRY(share->key), FALSE);
 gtk_editable_set_editable(GTK_EDITABLE(share->key), FALSE);
 share_field(grid, 3, "Sharing key", share->key);

 GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
 share->start = gtk_button_new_with_label(insight_tr("Start sharing"));
 gtk_widget_set_name(share->start, "insight-ai-share-start");
 share->stop = gtk_button_new_with_label(insight_tr("Stop sharing"));
 gtk_widget_set_name(share->stop, "insight-ai-share-stop");
 share->copy = gtk_button_new_with_label(insight_tr("Copy sharing key"));
 g_signal_connect(share->start, "clicked", G_CALLBACK(share_start), share);
 g_signal_connect(share->stop, "clicked", G_CALLBACK(share_stop), share);
 g_signal_connect(share->copy, "clicked", G_CALLBACK(share_copy), share);
 gtk_box_pack_start(GTK_BOX(bar), share->start, FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(bar), share->stop, FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(bar), share->copy, FALSE, FALSE, 0);
 gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
 share->status = wizard_label(box, insight_tr("Use loopback for an SSH tunnel or a private IP for a trusted home network."));
 gtk_widget_set_name(share->status, "insight-ai-share-status");
 share_reset(share);
 gtk_widget_show_all(share_window);
}
