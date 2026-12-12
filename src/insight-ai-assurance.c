/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Compare tested experiment branches by checks, time, heap and changed lines.
 * RU: Сравнивает проверенные ветки эксперимента по проверкам, времени, куче и строкам правки. */
#include "geany.h"
#include "insight-ai-assurance.h"
#include "insight-ai-change-git.h"
#include "insight-ai-e2e-report.h"
#include "insight-experiment-graph.h"
#include "insight-i18n.h"
#include <string.h>

enum { ASSURANCE_PIN = 1, ASSURANCE_GRAPH = 2, ASSURANCE_E2E = 3, ASSURANCE_COLUMNS = 8 };
typedef struct
{
	gchar *group, *commit, *id;
	guint64 duration, heap, lines;
	gboolean measured_patch, passed, binary;
	gchar *cases;
} Choice;
typedef struct
{
	GtkListStore *rows;
	GtkWidget *limits[3];
	Choice choices[4];
	guint count;
	gboolean comparable;
} Comparison;

/* EN: Count added plus removed source lines between base and choice. Binary changes are reported separately.
 * RU: Считает добавленные и удалённые строки между base и choice. Бинарные правки отмечаются отдельно. */
static void count_patch(const gchar *directory, const gchar *base, Choice *choice)
{
	if (!insight_private_git_object_id(base) || !insight_private_git_object_id(choice->commit))
		return;
	const gchar *args[] = {"diff", "--numstat", "--no-renames", "--no-ext-diff", "--no-textconv", base, choice->commit,
		"--", "files", NULL};
	gchar *result = insight_private_git_run(directory, args, NULL);
	if (!result)
		return;
	gchar **rows = g_strsplit(result, "\n", -1);
	for (guint n = 0; rows[n] && *rows[n]; n++)
	{
		gchar **parts = g_strsplit(rows[n], "\t", 3);
		if (g_strv_length(parts) == 3)
		{
			choice->binary |= !strcmp(parts[0], "-");
			choice->lines += g_ascii_strtoull(parts[0], NULL, 10) + g_ascii_strtoull(parts[1], NULL, 10);
		}
		g_strfreev(parts);
	}
	choice->measured_patch = TRUE;
	g_strfreev(rows);
	g_free(result);
}

/* EN: Return the three metrics' limits verdict for choice. Zero limit leaves that metric unconstrained.
 * RU: Возвращает пригодность choice по трём лимитам. Ноль оставляет показатель без ограничения. */
static const gchar *limit_result(const Choice *choice, const guint64 limits[3])
{
	if (!choice->passed)
		return "Failed";
	gboolean unknown = (limits[0] && !choice->duration) || (limits[1] && !choice->heap) ||
		(limits[2] && (!choice->measured_patch || choice->binary));
	gboolean over = (limits[0] && choice->duration > limits[0]) || (limits[1] && choice->heap > limits[1]) ||
		(limits[2] && choice->lines > limits[2]);
	return over ? "Over limit" : unknown ? "Unavailable" : "Within limits";
}

/* EN: Determine whether an eligible comparison contains a candidate no worse in all three measured metrics.
 * RU: Проверяет, есть ли подходящий вариант без ухудшения по всем трём измеренным показателям. */
static const gchar *tradeoff(const Comparison *comparison, const Choice *choice)
{
	if (!comparison->comparable || !choice->passed || !choice->duration || !choice->heap || !choice->measured_patch || choice->binary)
		return "Unavailable";
	gboolean peer = FALSE;
	for (guint n = 0; n < comparison->count; n++)
	{
		const Choice *other = &comparison->choices[n];
		if (other == choice || !other->passed || !other->duration || !other->heap || !other->measured_patch || other->binary)
			continue;
		peer = TRUE;
		if (other->duration <= choice->duration && other->heap <= choice->heap && other->lines <= choice->lines &&
			(other->duration < choice->duration || other->heap < choice->heap || other->lines < choice->lines))
			return "Another variant is at least as good";
	}
	return peer ? "Trade-off" : "Unavailable";
}

/* EN: Refresh data's metric and limit table. spin is unused and can be NULL for the initial refresh.
 * RU: Обновляет таблицу метрик и лимитов data. spin не используется и может быть NULL при первом выводе. */
static void refresh(G_GNUC_UNUSED GtkSpinButton *spin, gpointer data)
{
	Comparison *comparison = data;
	guint64 limits[3];
	for (guint n = 0; n < G_N_ELEMENTS(limits); n++)
		limits[n] = (guint64)gtk_spin_button_get_value(GTK_SPIN_BUTTON(comparison->limits[n]));
	limits[0] *= 1000;
	limits[1] *= 1024 * 1024;
	gtk_list_store_clear(comparison->rows);
	for (guint n = 0; n < comparison->count; n++)
	{
		const Choice *choice = &comparison->choices[n];
		gchar *label = n ? g_strdup_printf("%s %u · %.12s", insight_tr("Attempt"), n, choice->commit ? choice->commit : "") :
			g_strdup_printf("%s · %.12s", insight_tr("Baseline"), choice->commit ? choice->commit : "");
		gchar *time = choice->duration ? g_strdup_printf("%.2f", choice->duration / 1000.) : g_strdup("—");
		gchar *heap = choice->heap ? g_strdup_printf("%.2f", choice->heap / 1048576.) : g_strdup("—");
		gchar *patch = choice->measured_patch ? g_strdup_printf("%" G_GUINT64_FORMAT "%s", choice->lines, choice->binary ? " + binary" : "") : g_strdup("—");
		GtkTreeIter row;
		gtk_list_store_insert_with_values(comparison->rows, &row, -1, 0, label,
			1, insight_tr(choice->passed ? "Passed" : "Failed"), 2, time, 3, heap, 4, patch,
			5, insight_tr(limit_result(choice, limits)), 6, insight_tr(tradeoff(comparison, choice)),
			7, choice->cases ? choice->cases : "", -1);
		g_free(label);
		g_free(time);
		g_free(heap);
		g_free(patch);
	}
}

/* EN: Read the currently selected row of table and return its index or -1.
 * RU: Возвращает индекс выбранной строки table либо -1. */
static gint choice_index(GtkTreeView *table)
{
	GtkTreeModel *model;
	GtkTreeIter row;
	if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(table), &model, &row))
		return -1;
	GtkTreePath *path = gtk_tree_model_get_path(model, &row);
	gint index = gtk_tree_path_get_indices(path)[0];
	gtk_tree_path_free(path);
	return index;
}

/* EN: List branch checks and budgets from record in the project under parent. selected identifies the initial row.
 * RU: Показывает проверки веток и лимиты из record проекта в окне parent. selected задаёт начальную строку. */
void insight_ai_assurance_show(GtkWidget *parent, const gchar *root,
	const gchar *directory, GKeyFile *record, const gchar *selected)
{
	Comparison comparison = {0};
	comparison.count = CLAMP(g_key_file_get_integer(record, "run", "count", NULL), 0, 4);
	comparison.comparable = g_key_file_has_key(record, "run", "environment-sha", NULL) &&
		!g_key_file_get_boolean(record, "run", "environment-changed", NULL);
	gchar *base = g_key_file_get_string(record, "run", "base", NULL);
	guint selected_row = 0;
	gchar *common_matrix = NULL;
	for (guint n = 0; n < comparison.count; n++)
	{
		Choice *choice = &comparison.choices[n];
		choice->group = g_strdup_printf("trial-%u", n);
		choice->commit = g_key_file_get_string(record, choice->group, "commit", NULL);
		choice->id = g_key_file_get_string(record, choice->group, "id", NULL);
		choice->duration = g_key_file_get_uint64(record, choice->group, "median", NULL);
		choice->heap = g_key_file_get_uint64(record, choice->group, "peak-heap", NULL);
		choice->passed = g_key_file_get_boolean(record, choice->group, "passed", NULL);
		choice->cases = g_key_file_get_string(record, choice->group, "cases", NULL);
		gchar *matrix = g_key_file_get_string(record, choice->group, "matrix-environment", NULL);
		if (choice->passed && !common_matrix)
			common_matrix = g_strdup(matrix ? matrix : "");
		else if (choice->passed && g_strcmp0(common_matrix, matrix ? matrix : ""))
			comparison.comparable = FALSE;
		g_free(matrix);
		count_patch(directory, base, choice);
		if (selected && !g_strcmp0(selected, choice->commit))
			selected_row = n;
	}
	g_free(common_matrix);
	GtkWidget *dialog = gtk_dialog_new_with_buttons(insight_tr("Checks and trade-offs"), GTK_WINDOW(parent),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, insight_tr("Close"), GTK_RESPONSE_CLOSE,
		insight_tr("Pinned checks…"), ASSURANCE_PIN, insight_tr("Review impact…"), ASSURANCE_GRAPH,
		insight_tr("End-to-end trace"), ASSURANCE_E2E, NULL);
	gtk_widget_set_name(dialog, "insight-ai-assurance");
	gtk_window_set_default_size(GTK_WINDOW(dialog), 1100, 470);
	GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
	GtkWidget *limits = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	gtk_box_pack_start(GTK_BOX(box), limits, FALSE, FALSE, 8);
	const gchar *units[] = {"Time limit (ms)", "Heap limit (MiB)", "Changed line limit"};
	for (guint n = 0; n < G_N_ELEMENTS(units); n++)
	{
		gtk_box_pack_start(GTK_BOX(limits), gtk_label_new(insight_tr(units[n])), FALSE, FALSE, 0);
		comparison.limits[n] = gtk_spin_button_new_with_range(0, 2000000, 1);
		gtk_box_pack_start(GTK_BOX(limits), comparison.limits[n], FALSE, FALSE, 0);
		g_signal_connect(comparison.limits[n], "value-changed", G_CALLBACK(refresh), &comparison);
	}
	gtk_box_pack_start(GTK_BOX(limits), gtk_label_new(insight_tr("0 means no limit")), FALSE, FALSE, 0);
	if (!comparison.comparable)
		gtk_box_pack_start(GTK_BOX(box), gtk_label_new(insight_tr("The measurements have different or missing environments.")), FALSE, FALSE, 4);
	comparison.rows = gtk_list_store_new(ASSURANCE_COLUMNS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
		G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
	GtkWidget *table = gtk_tree_view_new_with_model(GTK_TREE_MODEL(comparison.rows));
	gtk_widget_set_name(table, "insight-ai-assurance-table");
	const gchar *columns[] = {"Revision", "Checks", "Median time (ms)", "Peak heap (MiB)", "Changed lines", "Limits", "Trade-off", "Recorded cases"};
	for (guint n = 0; n < G_N_ELEMENTS(columns); n++)
		gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(table), -1, insight_tr(columns[n]),
			gtk_cell_renderer_text_new(), "text", n, NULL);
	GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
	gtk_container_add(GTK_CONTAINER(scroll), table);
	gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
	refresh(NULL, &comparison);
	GtkTreePath *initial = gtk_tree_path_new_from_indices(selected_row, -1);
	gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(table)), initial);
	gtk_tree_path_free(initial);
	gtk_widget_show_all(dialog);
	for (gint response = gtk_dialog_run(GTK_DIALOG(dialog)); response > 0; response = gtk_dialog_run(GTK_DIALOG(dialog)))
	{
		gint index = choice_index(GTK_TREE_VIEW(table));
		if (index < 0 || !comparison.choices[index].commit)
			continue;
		Choice *choice = &comparison.choices[index];
		if (response == ASSURANCE_PIN)
			insight_ai_pinned_checks(dialog, directory, record, choice->group);
		else if (response == ASSURANCE_GRAPH && base && strcmp(base, choice->commit))
			insight_experiment_graph_show(dialog, directory, base, choice->commit, choice->id, root, TRUE);
		else if (response == ASSURANCE_E2E)
		{
			gchar *log = g_key_file_get_string(record, choice->group, "log", NULL);
			insight_ai_e2e_report(dialog, root, directory, choice->commit, log);
			g_free(log);
		}
	}
	gtk_widget_destroy(dialog);
	g_object_unref(comparison.rows);
	for (guint n = 0; n < comparison.count; n++)
	{
		g_free(comparison.choices[n].group);
		g_free(comparison.choices[n].commit);
		g_free(comparison.choices[n].id);
		g_free(comparison.choices[n].cases);
	}
	g_free(base);
}
