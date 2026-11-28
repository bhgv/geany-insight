/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Perform snapshotted completion actions once after process exit and full output drain; never replace source text.
 * RU: Однократно выполняет зафиксированные действия после выхода и полного чтения вывода; не заменяет исходный текст. */

/* EN: Open v's eligible stdout in a new unsaved named buffer using the captured profile name, sanitized as a portable filename.
 * RU: Открывает допустимый stdout v новым несохранённым именованным буфером с зафиксированным именем профиля в переносимом имени файла. */
static void completion_buffer(CommandView *v)
{
    if (!output_ready(v))
        return;
    const gchar *name = v->launch_name && *v->launch_name ? v->launch_name : "Custom command";
    gchar *leaf = g_utf8_substring(name, 0, MIN((glong)48, g_utf8_strlen(name, -1)));
    for (gchar *p = leaf; *p; p++)
        if ((guchar)*p < 32 || strchr("/\\:*?\"<>|", *p))
            *p = '_';
    gchar *filename = g_strdup_printf("Command output - %s.txt", leaf);
    gchar *payload = g_strndup((const gchar *)v->stdout_bytes->data, v->stdout_bytes->len);
    GeanyDocument *doc = document_new_file(filename, NULL, payload);
    if (doc)
    {
        g_object_set_data(G_OBJECT(doc->editor->sci), "insight-command-output", GINT_TO_POINTER(1));
        SEND(doc->editor->sci, SCI_EMPTYUNDOBUFFER, 0, 0);
        document_set_text_changed(doc, TRUE);
    }
    g_free(payload);
    g_free(filename);
    g_free(leaf);
}

/* EN: Consume v's completion once, opening successful stdout and optionally beeping for normal success/failure exits.
 * Stop, output/read errors and tool closure suppress both actions; options are captured at launch.
 * RU: Однократно обрабатывает завершение v: успешный stdout и необязательный сигнал при обычном успехе/ошибке выхода.
 * Stop, ошибки вывода/чтения и закрытие окна отменяют оба действия; настройки фиксируются при запуске. */
static void completion_actions(CommandView *v)
{
    if (!v->completion_pending)
        return;
    v->completion_pending = FALSE;
    if (v->closed || v->stopped || v->limited)
        return;
    gboolean beep = v->launch_beep;
    if (v->launch_buffer)
        completion_buffer(v);
    if (!v->closed && beep && gdk_display_get_default())
        gdk_display_beep(gdk_display_get_default());
}
