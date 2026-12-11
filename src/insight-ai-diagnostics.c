/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Captures build console output for the source assistant.
 * RU: Собирает вывод консоли сборки для помощника исходников. */

#include "geany.h"
#include "app.h"
#include "build.h"
#include "document.h"
#include "editor.h"
#include "insight-ai.h"
#include "insight-ai-workspace.h"
#include "insight-editor-ai.h"
#include "insight-i18n.h"
#include "msgwindow.h"
#include "project.h"
#include "sciwrappers.h"
#include "ui_utils.h"
#include "utils.h"

/* EN: Capture the selected compiler row and surrounding output, then open a repair request.
 * RU: Собирает выделенную строку и окружающий вывод компилятора, затем открывает запрос исправления. */
void insight_ai_open_compiler_errors(void)
{
	GtkTreeModel *model = GTK_TREE_MODEL(msgwindow.store_compiler);
	if (!model || !gtk_tree_model_iter_n_children(model, NULL))
	{
		ui_set_statusbar(TRUE, "%s", insight_tr("The compiler console has no diagnostics."));
		return;
	}
	GString *text = g_string_new(NULL);
	GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(msgwindow.tree_compiler));
	GtkTreeIter iter;
	gint end = gtk_tree_model_iter_n_children(model, NULL);
	gint start = MAX(0, end - 180);
	if (gtk_tree_selection_get_selected(selection, NULL, &iter))
	{
		GtkTreePath *path = gtk_tree_model_get_path(model, &iter);
		gint row = gtk_tree_path_get_indices(path)[0];
		start = MAX(0, row - 6);
		end = MIN(end, row + 24);
		gtk_tree_path_free(path);
	}
	for (gint i = start; i < end; i++)
	{
		if (!gtk_tree_model_iter_nth_child(model, &iter, NULL, i))
			continue;
		gchar *row = NULL;
		gtk_tree_model_get(model, &iter, 1, &row, -1);
		if (row && text->len + strlen(row) + 1 <= 56000)
			g_string_append_printf(text, "%s\n", row);
		g_free(row);
	}
	gchar *directory = build_info.dir ? utils_get_utf8_from_locale(build_info.dir) : NULL;
	insight_ai_open_console_errors(text->str, directory);
	g_free(directory);
	g_string_free(text, TRUE);
}

/* EN: Match console text under directory, then open a scoped diagnosis and fix request.
 * RU: Сопоставляет text консоли с directory и открывает запрос диагностики и исправления. */
void insight_ai_open_console_errors(const gchar *text,const gchar *directory)
{
 gchar *valid=g_utf8_make_valid(text ? text:"",-1);
 gsize size=strlen(valid);
 const gchar *tail=valid+(size>56000 ? size-56000:0);
 while(((guchar)*tail&0xc0)==0x80)
  tail++;
 gint line=0;
 gchar *root=app->project ? project_get_base_path():NULL;
 GeanyDocument *current=document_get_current();
 gchar *buffer_directory=DOC_VALID(current) && current->file_name ?
  g_path_get_dirname(current->file_name):NULL;
 gchar *path=insight_ai_diagnostics_anchor(tail,directory ? directory : root ? root : buffer_directory,
  root,&line);
 const gchar *question=insight_tr("Find the source of these errors, explain the cause and propose a fix.");
 if(app->project)
 {
  if(path)
  {
   gchar *local=g_filename_from_utf8(path,-1,NULL,NULL,NULL);
   GeanyDocument *doc=local ? document_open_file(local,FALSE,NULL,NULL):NULL;
   if(DOC_VALID(doc))
    editor_goto_pos(doc->editor,sci_get_position_from_line(doc->editor->sci,
     MIN(line,sci_get_line_count(doc->editor->sci))-1),TRUE);
   g_free(local);
  }
  gchar *context=path ? g_strdup_printf("%s:%d\n\n%s",path,line,tail):g_strdup(tail);
  insight_ai_open_source_diagnostics(context,question);
  g_free(context);
 }
 else
  insight_editor_ai_open_diagnostics(path,line,tail,question);
 g_free(path);
 g_free(buffer_directory);
 g_free(root);
 g_free(valid);
}
