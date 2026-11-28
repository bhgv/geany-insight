/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify HDL keyword ranges, names, prototypes, labels, escaped identifiers, malformed input and bounded expansion.
 * RU: Проверяет диапазоны HDL, имена, прототипы, метки, экранированные идентификаторы, неверный ввод и ограниченное расширение. */
#include "../core/structure_select.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* EN: Require callable range over source with expected end suffix, and the header semicolon's body offset.
 * RU: Требует диапазон функции/задачи source до ожидаемого суффикса end и тело после точки с запятой заголовка. */
static void callable(const char *source, const char *end)
{
    size_t body = 0, last = 0, length = strlen(source);
    assert(insight_function_range(source, source, length, 0, INSIGHT_FUNCTION_VERILOG, &body, &last) == 1);
    assert(body == (size_t)(strchr(source, ';') - source + 1));
    assert(last == (size_t)(strstr(source, end) - source + strlen(end)));
}

/* EN: Require named kind definition in source, or a safe refusal according to found.
 * RU: Требует именованное определение name вида kind в source либо безопасный отказ по found. */
static void named(const char *source, const char *name, const char *kind, int found)
{
    size_t body = 0, last = 0;
    assert(insight_verilog_definition(source, strlen(source), 0, name, kind, &body, &last) == found);
    if (found)
        assert(last > body && body > 0 && last <= strlen(source));
}

/* EN: Reject incomplete/ambiguous callable source without overwriting output sentinels.
 * RU: Отклоняет неполную/неоднозначную функцию source без изменения контрольных значений выхода. */
static void refused(const char *source)
{
    size_t body = 321, last = 654;
    assert(insight_function_range(source, source, strlen(source), 0, INSIGHT_FUNCTION_VERILOG, &body, &last) == 0);
    assert(body == 321 && last == 654);
}

/* EN: Run deterministic libc-only range tests including every truncation of a representative definition.
 * RU: Выполняет детерминированные проверки диапазонов без GLib, включая все обрезания характерного определения. */
int main(void)
{
    callable("function automatic int calc(input int x); begin case(x) 0: calc=1; default: calc=2; endcase end endfunction : calc\nnext", "endfunction : calc");
    callable("task do_it; fork begin run(); end begin other(); end join_any disable fork; wait fork; endtask : do_it", "endtask : do_it");
    callable("virtual function void f(); if (ok) begin : inner run(); end : inner endfunction : f", "endfunction : f");
    callable("function int f; input x; f=x; endfunction", "endfunction");
    callable("function int f(input logic [7:0] x); f={x, 8'hff}; endfunction", "endfunction");
    named("module top #(parameter W=8)(input logic [W-1:0] a); function int f; f=0; endfunction endmodule : top", "top", "module", 1);
    named("package pkg; class C; pure virtual function void proto(); extern task later(); function new(); endfunction endclass : C endpackage : pkg", "pkg", "package", 1);
    named("interface class C; pure virtual function int f(); endclass : C", "C", "class", 1);
    named("virtual class C extends Base; function int f; return 0; endfunction endclass", "C", "class", 1);
    named("interface bus(input logic clk); modport host(input clk); endinterface : bus", "bus", "interface", 1);
    named("program automatic bench; initial begin fork run(); join_none end endprogram", "bench", "program", 1);
    named("module top; assert property (ready |=> done); endmodule", "top", NULL, 1);
    named("module top; covergroup cg with function sample(input int x); endgroup endmodule", "top", NULL, 1);
    named("module top; property p; @(posedge clk) a |-> b; endproperty sequence s; a ##1 b; endsequence endmodule", "top", NULL, 1);
    named("function int \\endfunction ; \\begin = 1; endfunction : \\endfunction ", "endfunction", "function", 1);
    named("function int foo(); endfunction", "bar", NULL, 0);
    named("function int `NAME; endfunction", "int", "function", 0);
    named("function int foo(); endfunction", "foo", "task", 0);
    named("typedef class C;", "C", "class", 0);
    named("extern module M;", "M", "module", 0);
    named("virtual interface bus handle;", "bus", "interface", 0);
    named("module M; function int f; endfunction : wrong endmodule", "M", "module", 0);
    refused("extern function int f();");
    refused("pure virtual function void f();");
    refused("import         function int f();");
    refused("export         function f;");
    refused("function int f; begin run(); endfunction");
    refused("function int f; case(x) 0: run(); end endfunction");
    refused("function int f; endfunction : wrong");
    refused("function int f; endfunction :");
    refused("function int f; begin run(); end");
    refused("function int f;\n`ifdef ENABLE\nrun();\n`endif\nendfunction");
    callable("function int f; run(`VALUE); endfunction", "endfunction");
    callable("function int f(`FORMALS); run(); endfunction", "endfunction");
    callable("function int f; f=`CPU_R_START; endfunction", "endfunction");
    refused("function int f(\n`ifdef PORT\ninput x\n`endif\n); endfunction");
    const char *blocks = "module top; generate if (X) begin : gen task t; fork begin : child work(); end : child join_none endtask end : gen endgenerate endmodule";
    size_t begin = (size_t)(strstr(blocks, "work();") - blocks), end = begin;
    size_t previous = 0, count = 0, length = strlen(blocks);
    while (insight_select_suite(blocks, blocks, length, begin, end, INSIGHT_FUNCTION_VERILOG, &begin, &end) == 1)
    {
        assert(end - begin > previous);
        previous = end - begin;
        assert(++count < 16);
    }
    assert(count == 6 && begin == 0 && end == length);
    size_t body = 0, last = 0;
    const char *suite = "begin : label case(x) 0: value=1; endcase end : label";
    assert(insight_suite_range(suite, suite, strlen(suite), 0, INSIGHT_FUNCTION_VERILOG, &body, &last) == 1);
    assert(last == strlen(suite));
    const char *function = "function int f(); begin f=1; end endfunction : f";
    size_t finish = (size_t)(strstr(function, "endfunction") - function + strlen("endfunction"));
    for (size_t cut = 1; cut < finish; cut++)
        assert(insight_function_range(function, function, cut, 0, INSIGHT_FUNCTION_VERILOG, &body, &last) == 0);
    size_t a = 0, z = 0;
    assert(insight_select_suite("", "", 0, 0, 0, INSIGHT_FUNCTION_VERILOG, &a, &z) == 0);
    assert(insight_verilog_definition(NULL, 1, 0, NULL, NULL, &body, &last) == -1);
    assert(insight_verilog_definition("x", 1, 1, NULL, NULL, &body, &last) == -1);
    assert(insight_select_suite("x", "x", 1, 1, 0, INSIGHT_FUNCTION_VERILOG, &a, &z) == -1);
    char *deep = malloc(256 * 12 + 1);
    assert(deep);
    deep[0] = 0;
    for (size_t i = 0; i < 256; i++)
        strcat(deep, "begin ");
    strcat(deep, "begin ");
    assert(insight_select_suite(deep, deep, strlen(deep), strlen(deep), strlen(deep), INSIGHT_FUNCTION_VERILOG, &a, &z) == 0);
    free(deep);
    puts("HDL structure: nested blocks, full definitions, labels/names, escaped identifiers, prototype/macro/malformed guards, truncation and limits passed");
    return 0;
}
