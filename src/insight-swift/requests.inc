/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Queues Swift language actions and validates their asynchronous results.
 * RU: Ставит языковые команды Swift в очередь и проверяет асинхронные результаты. */

static gboolean swift_start(GeanyDocument *doc, gboolean report);

/* EN: Free the completion fields and item in data.
 * RU: Освобождает поля дополнения и сам элемент из data. */
static void swift_completion_free(gpointer data)
{
	InsightSwiftCompletion *item = data;
	g_free(item->label);
	g_free(item->text);
	g_free(item->detail);
	g_free(item);
}

/* EN: Free the source location in data.
 * RU: Освобождает позицию исходника из data. */
static void swift_location_free(gpointer data)
{
	SwiftLocation *location = data;
	g_free(location->uri);
	g_free(location);
}

/* EN: Release request and its owned result data. NULL is accepted.
 * RU: Освобождает request и принадлежащий ему результат. Допускает NULL. */
static void swift_request_free(SwiftRequest *request)
{
	if (!request)
		return;
	g_ptr_array_unref(request->items);
	g_free(request->hover);
	g_free(request);
}

/* EN: Capture editor, position and prefix for action. forced controls the
 * ordinary completion fallback. The caller owns the new request.
 * RU: Фиксирует editor, position и prefix для action. forced управляет
 * обычным дополнением при отказе. Вызывающий владеет новым запросом. */
static SwiftRequest *swift_request_new(SwiftAction action, GeanyEditor *editor,
	gint position, gsize prefix, gboolean forced)
{
	SwiftRequest *request = g_new0(SwiftRequest, 1);
	SwiftBuffer *buffer = swift_buffer(editor->document);
	request->action = action;
	request->document = editor->document->id;
	request->position = position;
	request->version = buffer->version;
	request->revision = swift.revision;
	request->prefix = prefix;
	request->forced = forced;
	request->items = g_ptr_array_new_with_free_func(action == SWIFT_COMPLETION ?
		swift_completion_free : swift_location_free);
	return request;
}

/* EN: Return the originating document if request still matches the open
 * workspace snapshots, active editor and caret, otherwise NULL.
 * RU: Возвращает документ запроса request при совпадении снимков проекта,
 * активного редактора и курсора, иначе NULL. */
static GeanyDocument *swift_current(const SwiftRequest *request)
{
	GeanyDocument *doc = document_find_by_id(request->document);
	SwiftBuffer *buffer = swift_buffer(doc);
	if (!buffer || buffer->version != request->version || swift.revision != request->revision ||
		doc != document_get_current() || sci_get_current_position(doc->editor->sci) != request->position)
		return NULL;
	return doc;
}

/* EN: Consume request and send it after current Swift buffers. Return false
 * if its snapshot or transport has changed, so callers can use native fallback.
 * RU: Забирает request и отправляет его после текущих буферов Swift.
 * Возвращает false при смене снимка или канала для обычного перехода или дополнения. */
static gboolean swift_submit(SwiftRequest *request)
{
	static const gchar *const methods[] = {"completion", "definition", "references", "hover"};
	GeanyDocument *doc = swift_current(request);
	gint line, column;
	if (doc && swift_lsp_point(doc->editor->sci, request->position, &line, &column))
	{
		SwiftBuffer *buffer = swift_buffer(doc);
		swift_sync_all();
		request->id = ++swift.next_request;
		guint limit = CLAMP(editor_prefs.autocompletion_max_entries, 1, 128);
		if (buffer->sent == buffer->version && insight_swift_lsp_send(swift.transport,
			g_strdup_printf("query\t%s\t%d\t%s\t%d\t%d\t%u\n", methods[request->action],
				request->id, buffer->encoded_uri, line, column, limit)))
		{
			swift_request_free(swift.requests[request->action]);
			swift.requests[request->action] = request;
			return TRUE;
		}
	}
	swift_request_free(request);
	return FALSE;
}

/* EN: Parse the four coordinate fields into span, accepting minimum for each.
 * RU: Разбирает четыре поля coordinates в span, допуская минимум minimum. */
static gboolean swift_span(gchar **coordinates, gint minimum, SwiftSpan *span)
{
	return swift_read_number(coordinates[0], minimum, &span->line) &&
		swift_read_number(coordinates[1], minimum, &span->column) &&
		swift_read_number(coordinates[2], minimum, &span->end_line) &&
		swift_read_number(coordinates[3], minimum, &span->end_column);
}

/* EN: Send method for position in doc under identifier, with optional extra
 * rename text in encoded_name. Return false if synchronization or sending fails.
 * RU: Отправляет method для position в doc с номером identifier и необязательным
 * именем encoded_name. Возвращает false при ошибке синхронизации или отправки. */
static gboolean swift_source_request(const gchar *method, GeanyDocument *doc, gint position,
	gint identifier, const gchar *encoded_name)
{
	SwiftBuffer *buffer = swift_buffer(doc);
	gint line, column;
	if (!buffer || !swift_lsp_point(doc->editor->sci, position, &line, &column) || !swift_sync_all())
		return FALSE;
	return insight_swift_lsp_send(swift.transport, g_strdup_printf("refactor\t%s\t%d\t%s\t%d\t%d%s%s\n",
		method, identifier, buffer->encoded_uri, line, column, encoded_name ? "\t" : "",
		encoded_name ? encoded_name : ""));
}

/* EN: Decode one completion from fields for request and validate its edit
 * against doc. Keep edits on the caret's line and reject invalid offsets.
 * RU: Разбирает дополнение fields для request и проверяет правку по doc.
 * Учитывает правки только на строке курсора, неверные позиции отклоняет. */
static void swift_receive_completion(SwiftRequest *request, GeanyDocument *doc, gchar **fields)
{
	SwiftSpan span;
	if (!swift_span(fields + 2, -1, &span) || request->items->len >= 128)
		return;
	ScintillaObject *sci = doc->editor->sci;
	gint start = request->position - (gint)request->prefix;
	gint end = request->position;
	if (span.line != -1)
	{
		gint line = sci_get_line_from_position(sci, request->position);
		if (span.line != line || span.end_line != line)
			return;
		start = swift_editor_point(sci, span.line, span.column);
		end = swift_editor_point(sci, span.end_line, span.end_column);
	}
	if (start < 0 || start > request->position || end < request->position)
		return;
	InsightSwiftCompletion *item = g_new0(InsightSwiftCompletion, 1);
	item->label = swift_decode(fields[6]);
	item->text = swift_decode(fields[7]);
	item->detail = swift_decode(fields[8]);
	item->start = start;
	item->end = end;
	if (item->label && *item->label && item->text && *item->text && item->detail)
		g_ptr_array_add(request->items, item);
	else
		swift_completion_free(item);
}

/* EN: Decode one file location from fields and append it to request.
 * RU: Разбирает позицию файла из fields и добавляет её в request. */
static void swift_receive_location(SwiftRequest *request, gchar **fields)
{
	SwiftSpan span;
	if (!swift_span(fields + 2, 0, &span) || request->items->len >= 512)
		return;
	gchar *uri = swift_decode(fields[6]);
	if (!uri || !g_str_has_prefix(uri, "file:"))
	{
		g_free(uri);
		return;
	}
	SwiftLocation *location = g_new(SwiftLocation, 1);
	location->uri = uri;
	location->span = span;
	g_ptr_array_add(request->items, location);
}

/* EN: Display hover contents from request at its caret in doc as a calltip.
 * RU: Показывает текст request у курсора в doc как всплывающую подсказку. */
static void swift_show_hover(GeanyDocument *doc, const SwiftRequest *request)
{
	if (!request->hover || !*request->hover)
	{
		ui_set_statusbar(FALSE, "%s", insight_tr("No Swift information at the caret"));
		return;
	}
	GString *text = g_string_new(NULL);
	gchar **lines = g_strsplit(request->hover, "\n", -1);
	for (guint i = 0; lines[i]; i++)
	{
		if (!g_str_has_prefix(lines[i], "\x60\x60\x60"))
		{
			g_string_append(text, lines[i]);
			g_string_append_c(text, '\n');
		}
	}
	g_strfreev(lines);
	g_strchomp(text->str);
	SWIFT_SCI(doc->editor->sci, SCI_CALLTIPSHOW, request->position, (sptr_t)text->str);
	g_string_free(text, TRUE);
}

/* EN: Show the source locations captured in request with the active root.
 * RU: Показывает позиции исходников из request в активном проекте. */
static void swift_show_locations(const SwiftRequest *request)
{
	swift_reveal(1);
	gtk_list_store_clear(swift.locations);
	for (guint i = 0; i < request->items->len; i++)
	{
		const SwiftLocation *location = g_ptr_array_index(request->items, i);
		swift_add_row(swift.locations, location->uri, &location->span, NULL, NULL);
	}
	gtk_widget_set_sensitive(swift.stop, swift.transport != NULL);
	if (!request->items->len)
		ui_set_statusbar(FALSE, "%s", insight_tr("No Swift source locations found"));
}

/* EN: Deliver a current request to doc. error carries a server message.
 * Definition and completion can fall back to the existing editor features.
 * RU: Передаёт актуальный request в doc. error содержит сообщение сервера.
 * Переход и дополнение могут использовать обычные возможности редактора. */
static void swift_finish_request(SwiftRequest *request, GeanyDocument *doc, const gchar *error)
{
	switch (request->action)
	{
		case SWIFT_COMPLETION:
		{
			GtkWidget *toplevel = gtk_widget_get_toplevel(GTK_WIDGET(doc->editor->sci));
			if (GTK_IS_WINDOW(toplevel) && gtk_window_get_focus(GTK_WINDOW(toplevel)) ==
				GTK_WIDGET(doc->editor->sci) && !sci_has_selection(doc->editor->sci))
			{
				if (!insight_completion_show_swift(doc->editor, request->items, request->prefix))
					insight_completion_swift_fallback(doc->editor, request->position, request->forced);
			}
			break;
		}
		case SWIFT_DEFINITION:
			if (request->items->len == 1)
			{
				const SwiftLocation *location = g_ptr_array_index(request->items, 0);
				if (swift_jump(location->uri, &location->span))
					break;
			}
			if (request->items->len > 1)
				swift_show_locations(request);
			else
			{
				swift.definition_fallback = TRUE;
				if (!insight_workbench_goto_definition())
					ui_set_statusbar(FALSE, "%s", error && *error ? error : insight_tr("No Swift definition found"));
				swift.definition_fallback = FALSE;
			}
			break;
		case SWIFT_REFERENCES:
			swift_show_locations(request);
			break;
		case SWIFT_HOVER:
			swift_show_hover(doc, request);
			break;
		default:
			break;
	}
}

/* EN: Deliver a result record from fields with count columns to a live request.
 * RU: Передаёт запись результата fields из count столбцов актуальному запросу. */
static void swift_receive_result(gchar **fields, guint count)
{
	gint identifier;
	if (count < 2 || !swift_read_number(fields[1], 1, &identifier))
		return;
	for (guint i = 0; i < SWIFT_ACTION_COUNT; i++)
	{
		SwiftRequest *request = swift.requests[i];
		if (!request || request->id != identifier)
			continue;
		GeanyDocument *doc = swift_current(request);
		if (count == 3 && g_str_equal(fields[0], "done"))
		{
			swift.requests[i] = NULL;
			if (doc)
			{
				gchar *error = swift_decode(fields[2]);
				swift_finish_request(request, doc, error);
				g_free(error);
			}
			swift_request_free(request);
		}
		else if (doc && count == 9 && i == SWIFT_COMPLETION && g_str_equal(fields[0], "completion"))
			swift_receive_completion(request, doc, fields);
		else if (doc && count == 7 && (i == SWIFT_DEFINITION || i == SWIFT_REFERENCES) &&
			g_str_equal(fields[0], "location"))
			swift_receive_location(request, fields);
		else if (doc && count == 3 && i == SWIFT_HOVER && g_str_equal(fields[0], "hover"))
		{
			g_free(request->hover);
			request->hover = swift_decode(fields[2]);
		}
		break;
	}
}

/* EN: Send the newest delayed completion. data is unused, and the timer ends.
 * RU: Отправляет последнее отложенное дополнение. data не нужен, таймер завершается. */
static gboolean swift_complete_idle(gpointer data)
{
	(void)data;
	swift.completion_timer = 0;
	swift_submit(g_steal_pointer(&swift.completion));
	return G_SOURCE_REMOVE;
}

/* EN: Cancel delayed and in-flight completion for editor. Return whether an
 * outstanding request was removed so Escape can dismiss it.
 * RU: Отменяет отложенное и отправленное дополнение editor. Возвращает признак
 * удалённого запроса, чтобы Escape мог его скрыть. */
gboolean insight_swift_language_cancel_completion(GeanyEditor *editor)
{
	if (!editor || !DOC_VALID(editor->document))
		return FALSE;
	guint id = editor->document->id;
	gboolean cancelled = FALSE;
	if (swift.completion && swift.completion->document == id)
	{
		g_clear_handle_id(&swift.completion_timer, g_source_remove);
		g_clear_pointer(&swift.completion, swift_request_free);
		cancelled = TRUE;
	}
	if (swift.requests[SWIFT_COMPLETION] && swift.requests[SWIFT_COMPLETION]->document == id)
	{
		g_clear_pointer(&swift.requests[SWIFT_COMPLETION], swift_request_free);
		cancelled = TRUE;
	}
	return cancelled;
}

/* EN: Request Swift completion for editor after prefix bytes. force enables
 * explicit requests and startup. Return false for native completion fallback.
 * RU: Запрашивает дополнение Swift для editor после prefix байт. force
 * позволяет явный запрос и запуск. Возвращает false для обычного дополнения. */
gboolean insight_swift_language_complete(GeanyEditor *editor, gsize prefix, gboolean force)
{
	GeanyDocument *doc = editor->document;
	if (!swift_named_document(doc) || sci_get_length(editor->sci) > SWIFT_DOCUMENT_MAX ||
		SWIFT_SCI(editor->sci, SCI_GETREADONLY, 0, 0) ||
		SWIFT_SCI(editor->sci, SCI_GETSELECTIONS, 0, 0) != 1 || sci_has_selection(editor->sci))
		return FALSE;
	gint position = sci_get_current_position(editor->sci);
	if (prefix > (gsize)position)
		return FALSE;
	gint start = position - (gint)prefix;
	if (!force && (!swift.ready || start <= 0 || sci_get_char_at(editor->sci, start - 1) != '.'))
		return FALSE;
	SwiftBuffer *buffer = force && swift_start(doc, FALSE) ? swift_remember(doc) : swift_buffer(doc);
	if (!buffer)
		return FALSE;
	insight_swift_language_cancel_completion(editor);
	SwiftRequest *request = swift_request_new(SWIFT_COMPLETION, editor, position, prefix, force);
	if (force)
		return swift_submit(request);
	swift.completion = request;
	swift.completion_timer = g_timeout_add(130, swift_complete_idle, NULL);
	return TRUE;
}

/* EN: Resolve a Swift definition at editor's caret, or allow lexical fallback
 * when no workspace can receive it.
 * RU: Ищет определение Swift у курсора editor или разрешает поиск по тегам,
 * если проект не может обработать запрос. */
gboolean insight_swift_language_definition(GeanyEditor *editor)
{
	GeanyDocument *doc = editor->document;
	if (swift.definition_fallback || !swift_start(doc, FALSE) || !swift_remember(doc))
		return FALSE;
	gint position = sci_get_current_position(editor->sci);
	return swift_submit(swift_request_new(SWIFT_DEFINITION, editor, position, 0, FALSE));
}
