/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Verify lexical HDL calls, bare task enables, receiver/scope chains and declaration/control/connection exclusions.
 * RU: Проверяет лексические вызовы HDL, задачи без скобок, цепочки получателей/областей и исключение объявлений/управления/подключений. */
#include "../core/structure_select.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    const char *mask;
    const char *expected;
    size_t count, previous;
    int stop;
} Calls;

/* EN: Compare emitted first/last name against the next comma-separated expectation in owned state data; return whether to continue.
 * RU: Сравнивает переданное имя first/last со следующим ожиданием через запятую в data; возвращает признак продолжения. */
static int visit(size_t first, size_t last, void *data)
{
    Calls *calls = data;
    const char *end = strchr(calls->expected, ',');
    if (!end)
        end = calls->expected + strlen(calls->expected);
    if ((size_t)(end - calls->expected) != last - first || memcmp(calls->mask + first, calls->expected, last - first))
    {
        fprintf(stderr, "Expected [%.*s], got [%.*s] at %zu\n", (int)(end - calls->expected), calls->expected,
            (int)(last - first), calls->mask + first, first);
        assert(0);
    }
    assert(first >= calls->previous && last > first);
    calls->previous = last;
    calls->expected = *end ? end + 1 : end;
    calls->count++;
    return !calls->stop;
}

/* EN: Require exact ordered lexical names from mask; no match is silently skipped and no extra name is accepted.
 * RU: Требует точные упорядоченные имена из mask; ни одно совпадение не пропускается и лишние имена не допускаются. */
static void check(const char *mask, const char *names)
{
    Calls calls = {mask, names, 0, 0, 0};
    assert(insight_verilog_calls(mask, strlen(mask), 0, strlen(mask), visit, &calls) == 0);
    if (*calls.expected)
    {
        fprintf(stderr, "Missing calls: %s\n", calls.expected);
        assert(0);
    }
}

/* EN: Run real-source-shaped masked inputs, callback stop/bounds checks and representative task/call expression forms.
 * RU: Проверяет похожие на реальные маски исходников, остановку/границы обработчика и характерные формы задач/выражений вызова. */
int main(void)
{
    check("module M(input logic clk); function int f(input int x); return plus(x, inner()); endfunction endmodule", "plus,inner");
    check("task run; first(); pulse; $display(1); $finish; endtask : run", "first,pulse,$display,$finish");
    check("initial begin : body pkg::pulse; obj.pulse; arr[idx].pulse(); end : body", "pulse,pulse,pulse");
    check("initial begin if (ready()) pulse; else other(); for(int i=0; test(i); i=step(i)) tick; end", "ready,pulse,other,test,step,tick");
    check("always_ff @(posedge clk) begin : body $display(compute()); end : body", "$display,compute");
    check("initial begin #1 pulse; #(delay_fn()) later(); @event_name event_task; @(negedge clk) edge_task; end", "pulse,delay_fn,later,event_task,edge_task");
    check("task t; case(selector()) 0: pulse; default: other(); endcase repeat(count()) tick; endtask", "selector,pulse,other,count,tick");
    check("module M; child u0(.a(actual()), .b(signal)); child #(.W(width())) u1(.p(other())); endmodule", "actual,width,other");
    check("module M; child a(), b(.p(value())); assign x=f(y); endmodule", "value,f");
    check("task t; integer x; wire y; Foo value; Bar item = make(); x=calc(); return x; endtask", "make,calc");
    check("class C; extern function int proto(); pure virtual task later(); function new(); call(); endfunction endclass", "call");
    check("import         function int dpi(input int x); export          function visible;", "");
    check("interface I(input x); modport p(input x); endinterface", "");
    check("interface I; modport p(import task t()); initial run(); endinterface", "run");
    check("module M; assert property (check_it()); cover property (x |-> sample()); endmodule", "check_it,sample");
    check("module M; initial begin fork begin one; end begin two(); end join_any disable fork; wait fork; end endmodule", "one,two");
    check("task t; obj.randomize(); std::randomize(x); void'(consume()); value=type_t'(factory()); endtask", "randomize,randomize,consume,factory");
    check("task t; \\odd.name (); \\bare.name ; endtask", "odd.name,bare.name");
    check("`define FAKE fake(); \\\n ignored();\nmodule M; initial begin real_call(`CPU_R_START); `MACRO(args); pulse; end endmodule", "real_call,pulse");
    check("module M; (* attribute = 1 *) wire signal; initial run(); endmodule", "run");
    check("module M; task t; begin : label pulse; end : label next_task; endtask : t endmodule : M", "pulse,next_task");
    check("task t; if(x) #1 pulse; do next_task; while(ready()); forever tick; endtask", "pulse,next_task,ready,tick");
    check("task t; case(x) 0: first; endcase next_task; endtask", "first,next_task");
    check("\357\273\277module M(input x); initial f(); endmodule", "f");
    check("task t; this.pulse; super.other(); x=combine(f(.arg(helper())), arr[i].method()); endtask", "pulse,other,combine,f,helper,method");
    check("task t; assert(check_it()) pass; else fail; endtask", "check_it,pass,fail");
    check("initial begin #1.5 pulse; #10ns later; #1e-3 tick; #8'd1 base_task; end", "pulse,later,tick,base_task");
    const char *source = "function int f(); return one(two()); endfunction task t; pulse; endtask";
    size_t begin = (size_t)(strstr(source, " return") - source);
    size_t end = (size_t)(strstr(source, " endfunction") - source);
    Calls calls = {source, "one,two", 0, 0, 0};
    assert(insight_verilog_calls(source, strlen(source), begin, end, visit, &calls) == 0 && !*calls.expected);
    calls = (Calls){"a(); b();", "a", 0, 0, 1};
    assert(insight_verilog_calls(calls.mask, strlen(calls.mask), 0, strlen(calls.mask), visit, &calls) == 1);
    assert(calls.count == 1);
    assert(insight_verilog_calls(NULL, 0, 0, 0, visit, &calls) == -1);
    assert(insight_verilog_calls("x", 1, 1, 0, visit, &calls) == -1);
    assert(insight_verilog_calls("x", 1, 0, 1, NULL, &calls) == -1);
    puts("HDL calls: task/function/system calls, bare/scoped/member forms, nested expressions, labels/delays, declarations/connections/macros, ranges and visitor stop passed");
    return 0;
}
