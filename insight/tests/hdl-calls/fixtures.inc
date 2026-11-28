/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Seed and inspect an isolated HDL project across cold, warm and old-call-cache application runs.
 * RU: Создаёт и проверяет отдельный HDL-проект при холодном, повторном и миграционном запуске приложения. */
static const gchar *verilog =
    "module CallDemo;\n"
    " task pulse;\n"
    "  // empty task body\n"
    " endtask\n"
    " function integer compute(input integer x);\n"
    "  // pulse; ignored();\n"
    "  compute = helper(x);\n"
    "  pulse;\n"
    "  pkg::pulse();\n"
    "  obj.pulse;\n"
    "  $display(\"pulse; ignored()\");\n"
    "  \\odd.name ();\n"
    " endfunction : compute\n"
    " initial begin\n"
    "  pulse;\n"
    " end\n"
    " child instance0(.pulse(signal), .data(port_value()));\n"
    "endmodule\n";
static const gchar *systemverilog =
    "`include \"helpers.inc\"\n"
    "class Worker;\n"
    " extern function int prototype();\n"
    " function int choose(input int x);\n"
    "  choose=first_callee(x);\n"
    "  pulse;\n"
    " endfunction : choose\n"
    "endclass\n"
    "class Other;\n"
    " function int choose(input int x);\n"
    "  choose=second_callee(x);\n"
    " endfunction : choose\n"
    "endclass\n";
static const gchar *included = "task inc_runner;\n pulse;\nendtask : inc_runner\n";
static gchar *directory, *root, *profile, *project, *v, *sv, *inc;

/* EN: Build global fixture paths under directory; no files are read or modified.
 * RU: Создаёт глобальные пути примера внутри directory; файлы не читает и не изменяет. */
static void fixture_paths(void)
{
    root = g_build_filename(directory, "src", NULL);
    profile = g_build_filename(directory, "profile", NULL);
    project = g_build_filename(directory, "calls.geany", NULL);
    v = g_build_filename(root, "calls.v", NULL);
    sv = g_build_filename(root, "classes.sv", NULL);
    inc = g_build_filename(root, "helpers.inc", NULL);
}

/* EN: Write isolated configuration and HDL sources; fail immediately if any file cannot be created.
 * RU: Записывает отдельные настройки и HDL-исходники; немедленно завершается при ошибке создания файла. */
static void fixture_seed(void)
{
    g_assert_cmpint(g_mkdir_with_parents(root, 0700), ==, 0);
    gchar *folder = g_build_filename(profile, "insight", NULL);
    g_assert_cmpint(g_mkdir_with_parents(folder, 0700), ==, 0);
    gchar *settings = g_build_filename(folder, "workbench.conf", NULL);
    g_assert_true(g_file_set_contents(settings,
        "[workbench]\nversion=1\nfollow=false\nrelation-follow=false\nproject-visible=true\n", -1, NULL));
    gchar *config = g_build_filename(profile, "geany.conf", NULL);
    g_assert_true(g_file_set_contents(config, "[geany]\nconfirm_exit=false\n", -1, NULL));
    gchar *description = g_strdup_printf("[project]\nname=HDL calls\nbase_path=%s\n", root);
    g_assert_true(g_file_set_contents(project, description, -1, NULL));
    g_assert_true(g_file_set_contents(v, verilog, -1, NULL));
    g_assert_true(g_file_set_contents(sv, systemverilog, -1, NULL));
    g_assert_true(g_file_set_contents(inc, included, -1, NULL));
    g_free(description);
    g_free(config);
    g_free(settings);
    g_free(folder);
}

/* EN: Read the real saved project database, verify call rows/digests/languages, and optionally downgrade only HDL call stamps.
 * RU: Читает настоящую базу проекта, проверяет вызовы/дайджесты/языки и при downgrade понижает только метки HDL-вызовов. */
static void fixture_database(gboolean downgrade)
{
    gchar *path = insight_project_db_path(profile, project);
    InsightProjectDb db = {0};
    GError *error = NULL;
    g_assert_true(insight_project_db_load(path, project, root, NULL, &db, &error));
    g_assert_no_error(error);
    g_assert_cmpuint(g_hash_table_size(db.files), ==, 3);
    g_assert_cmpuint(insight_index_query(db.calls, "pulse", TRUE, NULL, "@call", NULL, 0, NULL, 0), ==, 6);
    g_assert_cmpuint(insight_index_query(db.calls, "pulse", TRUE, NULL, "@call", inc, 0, NULL, 0), ==, 1);
    const gchar *paths[] = {v, sv, inc};
    for (guint n = 0; n < G_N_ELEMENTS(paths); n++)
    {
        const gchar *stamp = g_hash_table_lookup(db.files, paths[n]);
        g_assert_nonnull(stamp);
        g_assert_true(g_str_has_prefix(stamp, n ? "SystemVerilog:" : "Verilog:"));
        g_assert_true(g_str_has_suffix(stamp, "-hdl-calls2"));
        const InsightSymbol *coverage = NULL;
        g_assert_cmpuint(insight_index_query(db.calls, "@file", TRUE, NULL, "@file", paths[n], 0, &coverage, 1), ==, 1);
        gchar *text = NULL;
        g_assert_true(g_file_get_contents(paths[n], &text, NULL, NULL));
        gchar *digest = g_compute_checksum_for_string(G_CHECKSUM_SHA256, text, -1);
        g_assert_cmpstr(coverage->inheritance, ==, digest);
        g_free(digest);
        g_free(text);
        if (downgrade)
        {
            gchar *old = g_strndup(stamp, strlen(stamp) - strlen("-hdl-calls2"));
            g_hash_table_replace(db.files, g_strdup(paths[n]), old);
        }
    }
    if (downgrade)
    {
        g_assert_true(insight_project_db_save(path, project, root, db.policy, &db, NULL, &error));
        g_assert_no_error(error);
    }
    insight_project_db_clear(&db);
    g_free(path);
}
