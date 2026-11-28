/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify real HDL comment/string masking and preprocessor barriers before definition range selection.
 * RU: Проверяет настоящее маскирование комментариев/строк HDL и барьеры препроцессора перед выделением определений. */
#include "../desktop/source_mask.h"
#include "../core/structure_select.h"
#include <string.h>

/* EN: Resolve a masked definition in source by name/kind and compare its exact end to suffix; source remains unchanged.
 * RU: Находит маскированное определение source по name/kind и сравнивает точный конец с suffix; исходник не меняется. */
static void definition(const gchar *source, const gchar *name, const gchar *kind, const gchar *suffix)
{
    GError *error = NULL;
    gchar *mask = insight_source_code_mask(source, strlen(source), INSIGHT_CODE_VERILOG, &error);
    g_assert_no_error(error);
    g_assert_nonnull(mask);
    size_t body = 0, last = 0;
    g_assert_cmpint(insight_verilog_definition(mask, strlen(source), 0, name, kind, &body, &last), ==, 1);
    g_assert_cmpuint(last, ==, g_strrstr(source, suffix) - source + strlen(suffix));
    g_free(mask);
}

/* EN: Exercise lexical masking boundaries using actual source-mask code and UTF-8/CRLF HDL input.
 * RU: Проверяет границы лексической маски настоящим source-mask кодом и HDL с UTF-8/CRLF. */
int main(void)
{
    definition("function int f(input int x);\r\n string s=\"endfunction : wrong\";\r\n // endtask\r\n /* begin endmodule */\r\n f=8'hff;\r\nendfunction : f\r\n", "f", "function", "endfunction : f");
    definition("(* note=\"function endfunction\" *) module M;\n initial begin : x\n  $display(\"end endmodule\");\n end : x\nendmodule : M", "M", "module", "endmodule : M");
    definition("task \\odd.endtask ;\n \\begin/end//not_comment = 1;\nendtask : \\odd.endtask \n", "odd.endtask", "task", "endtask : \\odd.endtask");
    definition("module M;\n // комментарий endmodule\n initial begin\n  string x=\"\\\" endmodule\";\n end\nendmodule", "M", "module", "endmodule");
    const gchar *source = "`define FAKE function bad; \\\n endfunction\nmodule M;\n function int f;\n  f=1;\n endfunction\nendmodule\n";
    gchar *mask = insight_source_code_mask(source, strlen(source), INSIGHT_CODE_VERILOG, NULL);
    size_t body, last;
    g_assert_cmpint(insight_verilog_definition(mask, strlen(source), 0, "bad", NULL, &body, &last), ==, 0);
    size_t start = strstr(source, "module M") - source;
    g_assert_cmpint(insight_verilog_definition(mask, strlen(source), start, "M", NULL, &body, &last), ==, 1);
    start = strstr(source, " function int f") - source;
    g_assert_cmpint(insight_function_range(source, mask, strlen(source), start, INSIGHT_FUNCTION_VERILOG, &body, &last), ==, 1);
    g_free(mask);
    const gchar *conditional = "module M;\n`ifdef ON\n function int f; endfunction\n`else\n task t; endtask\n`endif\nendmodule";
    mask = insight_source_code_mask(conditional, strlen(conditional), INSIGHT_CODE_VERILOG, NULL);
    g_assert_cmpint(insight_verilog_definition(mask, strlen(conditional), 0, "M", NULL, &body, &last), ==, 0);
    start = strstr(conditional, " function int f") - conditional;
    g_assert_cmpint(insight_verilog_definition(mask, strlen(conditional), start, "f", NULL, &body, &last), ==, 1);
    g_free(mask);
    g_print("HDL masked ranges: comments/strings, attributes, escaped identifiers, CRLF, Unicode and logical macro lines passed\n");
    return 0;
}
