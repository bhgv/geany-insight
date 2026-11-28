/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Validate, optionally save and launch one external command with frozen bulk inputs.
 * RU: Проверяет, при необходимости сохраняет файлы и запускает команду с зафиксированным массовым набором. */

/* EN: Report error for v after a save attempt; fallback covers missing errors and completed writes are never described as rolled back.
 * RU: Показывает error для v после попытки записи; fallback покрывает отсутствие ошибки, выполненные записи не считаются отменёнными. */
static void run_after_save_error(CommandView *v, GError *error, const gchar *fallback)
{
    gchar *message = g_strdup_printf("%s %s", error ? insight_tr(error->message) : insight_tr(fallback),
        insight_tr("Any completed saves remain on disk."));
    note(v, message);
    g_free(message);
}

/* EN: Sample current command/context, materialize its optional selection, and launch one process; button is unused.
 * data is retained during save hooks; preparation blocks reentrant launches. Failed validation/write/spawn releases the plan; successful runs own it until finished.
 * RU: Фиксирует команду/контекст, создаёт необязательный снимок и запускает один процесс; button не используется.
 * data удерживается при хуках сохранения; подготовка блокирует повторный вход. Ошибка проверки/записи/запуска освобождает план; успешный запуск владеет им до finished.
 */
static void run(GtkWidget *button, gpointer data)
{
    (void)button;
    CommandView *v = data;
    if (v->process || v->preparing)
        return;
    view_ref(v);
    v->preparing = TRUE;
    output_reset(v);
    controls(v);
    gchar **argv = NULL;
    gchar *directory = NULL;
    GHashTable *map = NULL;
    InsightCustomSelection *selection = NULL;
    GRegex *regex = NULL;
    GPtrArray *files = NULL;
    InsightCustomSaveMode mode = gtk_combo_box_get_active(GTK_COMBO_BOX(v->save_mode));
    GError *error = NULL;
    if (!prepare(v, &argv, &directory, &map, &selection, &regex, &error))
    {
        note(v, error ? error->message : "Invalid custom command template");
        goto done;
    }
    if (mode != INSIGHT_COMMAND_SAVE_NONE)
    {
        files = command_files(map);
        if (!save_before_run(v, mode, &error))
        {
            run_after_save_error(v, error, "Command preparation cancelled");
            goto done;
        }
        g_clear_pointer(&argv, g_strfreev);
        g_clear_pointer(&directory, g_free);
        g_clear_pointer(&map, g_hash_table_unref);
        g_clear_pointer(&selection, insight_custom_selection_free);
        g_clear_pointer(&regex, g_regex_unref);
        if (!prepare_using_files(v, &argv, &directory, &map, &selection, &regex, files, &error))
        {
            run_after_save_error(v, error, "Invalid custom command template");
            goto done;
        }
    }
    if (selection && !insight_custom_selection_create(selection, &error))
    {
        if (mode != INSIGHT_COMMAND_SAVE_NONE)
            run_after_save_error(v, error, "Command preparation cancelled");
        else
            note(v, error->message);
        goto done;
    }
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_set_cwd(launcher, directory);
    v->process = g_subprocess_launcher_spawnv(launcher, (const gchar *const *)argv, &error);
    g_object_unref(launcher);
    if (!v->process)
    {
        if (mode != INSIGHT_COMMAND_SAVE_NONE)
            run_after_save_error(v, error, "Command preparation cancelled");
        else
            note(v, error->message);
        goto done;
    }
    g_clear_pointer(&v->launch_regex, g_regex_unref);
    v->launch_regex = regex;
    regex = NULL;
    v->launch_parse = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(v->parse_on_finish));
    v->launch_buffer = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(v->open_stdout));
    v->launch_beep = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(v->beep));
    v->completion_pending = TRUE;
    g_free(v->launch_name);
    v->launch_name = g_strdup(gtk_entry_get_text(GTK_ENTRY(v->name)));
    v->target = output_target_capture();
    v->selection = selection;
    selection = NULL;
    cancel_follow(v);
    stop_scroll(v->output);
    stop_scroll(v->links_view);
    gtk_list_store_clear(v->links);
    link_count(v);
    g_free(v->launch_directory);
    v->launch_directory = g_filename_to_utf8(directory, -1, NULL, NULL, NULL);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(v->output)), "", 0);
    gchar *shown = display_argv(argv);
    append(v, shown, -1);
    append(v, "\n", 1);
    v->output_start = gtk_text_buffer_get_char_count(gtk_text_view_get_buffer(GTK_TEXT_VIEW(v->output)));
    g_free(shown);
    v->received = 0;
    v->lines = 0;
    v->line_bytes = 0;
    v->limited = FALSE;
    v->stopped = FALSE;
    v->cancel = g_cancellable_new();
    v->readers = 2;
    v->reading = TRUE;
    v->waiting = TRUE;
    v->preparing = FALSE;
    note(v, "Command running");
    controls(v);
    quick_remember(v);
    g_subprocess_wait_async(v->process, NULL, waited, view_ref(v));
    output_read_start(v, g_subprocess_get_stdout_pipe(v->process), TRUE);
    output_read_start(v, g_subprocess_get_stderr_pipe(v->process), FALSE);
done:
    v->preparing = FALSE;
    controls(v);
    if (files)
        g_ptr_array_unref(files);
    if (regex)
        g_regex_unref(regex);
    insight_custom_selection_free(selection);
    g_clear_error(&error);
    g_strfreev(argv);
    g_free(directory);
    if (map)
        g_hash_table_unref(map);
    view_unref(v);
}
