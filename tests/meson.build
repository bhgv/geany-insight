test_deps = declare_dependency(compile_args: geany_cflags + [ '-DG_LOG_DOMAIN="Geany"' ],
                               dependencies: [deps, dep_libgeany],
                               include_directories: '..')

ctags_tests = [
	'ctags/1795612.js.tags',
	'ctags/1850914.js.tags',
	'ctags/1878155.js.tags',
	'ctags/1880687.js.tags',
	'ctags/2023624.js.tags',
	'ctags/3184782.sql.tags',
	'ctags/3470609.js.tags',
	'ctags/3526726.tex.tags',
	'ctags/68hc11.asm.tags',
	'ctags/actionscript/as-first-token.as.tags',
	'ctags/actionscript/classes.as.tags',
	'ctags/actionscript/const2.as.tags',
	'ctags/actionscript/const.as.tags',
	'ctags/actionscript/method-attributes.as.tags',
	'ctags/actionscript/packages.as.tags',
	'ctags/actionscript/sampler.as.tags',
	'ctags/ada-adb.adb.tags',
	'ctags/ada-ads.ads.tags',
	'ctags/ada-expression-function.adb.tags',
	'ctags/ada-expression-function-generic.adb.tags',
	'ctags/ada-overriding.ads.tags',
	'ctags/ada-package-generic.ads.tags',
	'ctags/ada-task.adb.tags',
	'ctags/angle_bracket.cpp.tags',
	'ctags/anonymous_functions.php.tags',
	'ctags/arraylist.js.tags',
	'ctags/array_ref_and_out.cs.tags',
	'ctags/array_spec.f90.tags',
	'ctags/array-spec.f90.tags',
	'ctags/attributes.cs.tags',
	'ctags/auto.f.tags',
	'ctags/backslashes.c.tags',
	'ctags/bit_field.c.tags',
	'ctags/block.f90.tags',
	'ctags/bracematch.js.tags',
	'ctags/bug1020715.cpp.tags',
	'ctags/bug1020715.c.tags',
	'ctags/bug1086609.c.tags',
	'ctags/bug1093123.cpp.tags',
	'ctags/bug1111214-j-chan.v.tags',
	'ctags/bug1111214.v.tags',
	'ctags/bug1201689.c.tags',
	'ctags/bug1447756.java.tags',
	'ctags/bug1458930.c.tags',
	'ctags/bug1466117.c.tags',
	'ctags/bug1491666.c.tags',
	'ctags/bug1515910.cs.tags',
	'ctags/bug1548443.cpp.tags',
	'ctags/bug1563476.cpp.tags',
	'ctags/bug1570779.sql.tags',
	'ctags/bug1575055.cpp.tags',
	'ctags/bug1585745.cpp.tags',
	'ctags/bug1611054.cs.tags',
	'ctags/bug1691412.java.tags',
	'ctags/bug1742588.rb.tags',
	'ctags/bug1743330.v.tags',
	'ctags/bug1764143.h.tags',
	'ctags/bug1764148.py.tags',
	'ctags/bug1770479.cpp.tags',
	'ctags/bug1773926.cpp.tags',
	'ctags/bug1777344.java.tags',
	'ctags/bug1799340.cpp.tags',
	'ctags/bug1799343-1.cpp.tags',
	'ctags/bug1799343-2.cpp.tags',
	'ctags/bug1800065.cs.tags',
	'ctags/bug1809024.py.tags',
	'ctags/bug1830343.cs.tags',
	'ctags/bug1830344.cs.tags',
	'ctags/bug1856363.py.tags',
	'ctags/bug1906062.py.tags',
	'ctags/bug1907083.cpp.tags',
	'ctags/bug1924919.cpp.tags',
	'ctags/bug1938565.sql.tags',
	'ctags/bug1944150.sql.tags',
	'ctags/bug1950327.js.tags',
	'ctags/bug1988026.py.tags',
	'ctags/bug1988027.py.tags',
	'ctags/bug1988130.py.tags',
	'ctags/bug2049723.java.tags',
	'ctags/bug2075402.py.tags',
	'ctags/bug2117073.java.tags',
	'ctags/bug2374109.vhd.tags',
	'ctags/bug2411878.cs.tags',
	'ctags/bug2747828.v.tags',
	'ctags/bug2777310.js.tags',
	'ctags/bug2781264.rb.tags',
	'ctags/bug2886870.tex.tags',
	'ctags/bug2888482.js.tags',
	'ctags/bug3036476.js.tags',
	'ctags/bug3168705.py.tags',
	'ctags/bug3571233.js.tags',
	'ctags/bug507864.c.tags',
	'ctags/bug538629.asm.tags',
	'ctags/bug556645.c.tags',
	'ctags/bug556646.c.tags',
	'ctags/bug565813.f90.tags',
	'ctags/bug612019.pas.tags',
	'ctags/bug612621.pl.tags',
	'ctags/bug620288.f.tags',
	'ctags/bug639639.h.tags',
	'ctags/bug639644.hpp.tags',
	'ctags/bug665086.cpp.tags',
	'ctags/bug670433.f90.tags',
	'ctags/bug699171.py.tags',
	'ctags/bug722501.sql.tags',
	'ctags/bug726712.f90.tags',
	'ctags/bug726875.f90.tags',
	'ctags/bug734933.f90.tags',
	'ctags/bug762027.v.tags',
	'ctags/bug814263.java.tags',
	'ctags/bug823000.sql.tags',
	'ctags/bug842077.pl.tags',
	'ctags/bug849591.cpp.tags',
	'ctags/bug852368.cpp.tags',
	'ctags/bug858165.f90.tags',
	'ctags/bug872494.cpp.tags',
	'ctags/bug877956.f90.tags',
	'ctags/bug960316.v.tags',
	'ctags/bug961001.v.tags',
	'ctags/byte.f.tags',
	'ctags/c-digraphs.c.tags',
	'ctags/c-trigraphs.c.tags',
	'ctags/case_sensitivity.php.tags',
	'ctags/char-selector.f90.tags',
	'ctags/classes.php.tags',
	'ctags/class.ps1.tags',
	'ctags/cobol/helloworld.cbl.tags',
	'ctags/cobol/helloworld2.cbl.tags',
	'ctags/cobol/levels.cbl.tags',
	'ctags/cobol/quoted-program-id.cbl.tags',
	'ctags/cobol/simple.cbl.tags',
	'ctags/combined.html.tags',
	'ctags/combined.php.tags',
	'ctags/common.f.tags',
	'ctags/comment-in-js-2.html.tags',
	'ctags/complex-return.js.tags',
	'ctags/continuation.f90.tags',
	'ctags/continuation.mak.tags',
	'ctags/countall.sql.tags',
	'ctags/cpp_destructor.cpp.tags',
	'ctags/css-at-rules.css.tags',
	'ctags/css-at-supports.css.tags',
	'ctags/css-attribute-selectors.css.tags',
	'ctags/css-comma-no-space.css.tags',
	'ctags/css-namespace-selectors.css.tags',
	'ctags/css-pseudo-classes.css.tags',
	'ctags/css-simple.css.tags',
	'ctags/css-singlequote-in-comment-issue2.css.tags',
	'ctags/css-tag-types.css.tags',
	'ctags/css-trivial.css.tags',
	'ctags/cython_sample.pyx.tags',
	'ctags/cython_sample2.pyx.tags',
	'ctags/cxx11enum.cpp.tags',
	'ctags/cxx11-final.cpp.tags',
	'ctags/cxx11-noexcept.cpp.tags',
	'ctags/cxx11-override.cpp.tags',
	'ctags/cxx11-raw-strings.cpp.tags',
	'ctags/cxx14-combined.cpp.tags',
	'ctags/db-trig.sql.tags',
	'ctags/debian_432872.f90.tags',
	'ctags/directives.c.tags',
	'ctags/dopbl2.f.tags',
	'ctags/dotted-names.json.tags',
	'ctags/echo-tag.php.tags',
	'ctags/enum.c.tags',
	'ctags/enum.f90.tags',
	'ctags/enum.java.tags',
	'ctags/enum.ps1.tags',
	'ctags/enumerators.f90.tags',
	'ctags/events.cs.tags',
	'ctags/extern_variable.h.tags',
	'ctags/forall_module.f90.tags',
	'ctags/format.pl.tags',
	'ctags/fortran_associate.f90.tags',
	'ctags/fortran_line_continuation.f90.tags',
	'ctags/func_typedef.h.tags',
	'ctags/geany.nsi.tags',
	'ctags/general.cs.tags',
	'ctags/hex2dec.sql.tags',
	'ctags/implied_program.f.tags',
	'ctags/indexer.cs.tags',
	'ctags/infinite_loop.java.tags',
	'ctags/ingres_procedures.sql.tags',
	'ctags/initialization.f90.tags',
	'ctags/interface_indexers.cs.tags',
	'ctags/interface_properties.cs.tags',
	'ctags/interfaces.f90.tags',
	'ctags/internal.cs.tags',
	'ctags/intro_orig.tex.tags',
	'ctags/intro.tex.tags',
	'ctags/invalid_name.f90.tags',
	'ctags/java_enum.java.tags',
	'ctags/js-broken-strings.js.tags',
	'ctags/js-class-related-unterminated.js.tags',
	'ctags/js-const.js.tags',
	'ctags/js-implicit-semicolons.js.tags',
	'ctags/js-let.js.tags',
	'ctags/js-scope.js.tags',
	'ctags/js-signature.js.tags',
	'ctags/js-string-continuation.js.tags',
	'ctags/js-sub-block-scope.js.tags',
	'ctags/js-unknown-construct-nesting.js.tags',
	'ctags/julia-corner_cases.jl.tags',
	'ctags/jsFunc_tutorial.js.tags',
	'ctags/keyword_abstract.cs.tags',
	'ctags/keyword_catch_try.cs.tags',
	'ctags/keyword_class.cs.tags',
	'ctags/keyword_const.cs.tags',
	'ctags/keyword_delegate.cs.tags',
	'ctags/keyword_enum.cs.tags',
	'ctags/keyword_event.cs.tags',
	'ctags/keyword_explicit.cs.tags',
	'ctags/keyword_extern.cs.tags',
	'ctags/keyword_implicit.cs.tags',
	'ctags/keyword_interface.cs.tags',
	'ctags/keyword_namespace.cs.tags',
	'ctags/keyword_names.f90.tags',
	'ctags/keyword_out.cs.tags',
	'ctags/keyword_override.cs.tags',
	'ctags/keyword_params.cs.tags',
	'ctags/keyword_private.cs.tags',
	'ctags/keyword_protected.cs.tags',
	'ctags/keyword_public.cs.tags',
	'ctags/keyword_sealed.cs.tags',
	'ctags/keyword_static.cs.tags',
	'ctags/keyword_struct.cs.tags',
	'ctags/keyword_virtual.cs.tags',
	'ctags/keyword_volatile.cs.tags',
	'ctags/labels.sql.tags',
	'ctags/lanus.for.tags',
	'ctags/line_directives.c.tags',
	'ctags/local.c.tags',
	'ctags/macros.c.tags',
	'ctags/make-comment-in-rule.mak.tags',
	'ctags/make-gnumake-pattern-rules.mak.tags',
	'ctags/make-multi-target.mak.tags',
	'ctags/make-parentheses.mak.tags',
	'ctags/make-target-with-parentheses.mak.tags',
	'ctags/make-variable-on-cmdline.mak.tags',
	'ctags/masm.asm.tags',
	'ctags/matlab_backtracking.m.tags',
	'ctags/matlab_test.m.tags',
	'ctags/maze.erl.tags',
	'ctags/members.f90.tags',
	'ctags/misc_types.f90.tags',
	'ctags/misc_types.f.tags',
	'ctags/mode.php.tags',
	'ctags/moniker.x68.asm.tags',
	'ctags/namelist.f.tags',
	'ctags/namespace.bas.tags',
	'ctags/namespace.cpp.tags',
	'ctags/namespaces2.php.tags',
	'ctags/namespaces.php.tags',
	'ctags/nested_anon.c.tags',
	'ctags/no_terminator.js.tags',
	'ctags/non-ascii-ident1.php.tags',
	'ctags/numlib.f90.tags',
	'ctags/objectivec_implementation.mm.tags',
	'ctags/objectivec_interface.mm.tags',
	'ctags/objectivec_property.mm.tags',
	'ctags/objectivec_protocol.mm.tags',
	'ctags/oop.sv.tags',
	'ctags/Package.pm.tags',
	'ctags/php5_5_class_kw.php.tags',
	'ctags/parenthesis-rvalue.js.tags',
	'ctags/preprocessor.f90.tags',
	'ctags/procedure_pointer_module.f90.tags',
	'ctags/procpoint.f90.tags',
	'ctags/property.cs.tags',
	'ctags/prototype.h.tags',
	'ctags/pure_elem.f95.tags',
	'ctags/py_constructor_arglist.py.tags',
	'ctags/py-skipped-string.py.tags',
	'ctags/python-anonymous-nestlevel_ctags-bug-356.py.tags',
	'ctags/python-comments.py.tags',
	'ctags/qualified_types.f90.tags',
	'ctags/random.sql.tags',
	'ctags/readlob.sql.tags',
	'ctags/readlong.sql.tags',
	'ctags/recursive.f95.tags',
	'ctags/refcurs.sql.tags',
	'ctags/regexp.js.tags',
	'ctags/return-hint.zep.tags',
	'ctags/return-types.go.tags',
	'ctags/ruby-block-call.rb.tags',
	'ctags/ruby-doc.rb.tags',
	'ctags/ruby-namespaced-class.rb.tags',
	'ctags/ruby-scope-after-anonymous-class.rb.tags',
	'ctags/ruby-sf-bug-364.rb.tags',
	'ctags/rules.t2t.tags',
	'ctags/sample.t2t.tags',
	'ctags/secondary_fcn_name.js.tags',
	'ctags/semicolon.f90.tags',
	'ctags/shebang.js.tags',
	'ctags/signature.cpp.tags',
	'ctags/simple.abc.tags',
	'ctags/simple.asciidoc.tags',
	'ctags/simple.au3.tags',
	'ctags/simple.bas.tags',
	'ctags/simple.bat.tags',
	'ctags/simple.clj.tags',
	'ctags/simple.conf.tags',
	'ctags/simple.d.tags',
	'ctags/simple.diff.tags',
	'ctags/simple.docbook.tags',
	'ctags/simple.fth.tags',
	'ctags/simple.hs.tags',
	'ctags/simple.hx.tags',
	'ctags/simple.html.tags',
	'ctags/simple.inp.tags',
	'ctags/simple.js.tags',
	'ctags/simple.json.tags',
	'ctags/simple.ksh.tags',
	'ctags/simple.lisp.tags',
	'ctags/simple.lua.tags',
	'ctags/simple.mak.tags',
	'ctags/simple.Meson_unittest.tags',
	'ctags/simple.md.tags',
	'ctags/simple.ml.tags',
	'ctags/simple.php.tags',
	'ctags/simple.pl.tags',
	'ctags/simple.ps1.tags',
	'ctags/simple.py.tags',
	'ctags/simple.raku.tags',
	'ctags/simple.rb.tags',
	'ctags/simple.rst.tags',
	'ctags/simple.scss.tags',
	'ctags/simple.sh.tags',
	'ctags/simple.snx.tags',
	'ctags/simple.tcl.tags',
	'ctags/simple.tf.tags',
	'ctags/simple.ts.tags',
	'ctags/simple.vala.tags',
	'ctags/simple.zep.tags',
	'ctags/size_t_wchar_t_alias.d.tags',
	'ctags/size_t_wchar_t_typedef.c.tags',
	'ctags/spurious_label_tags.c.tags',
	'ctags/sql_single_quote.sql.tags',
	'ctags/square_parens.f90.tags',
	'ctags/state_machine.v.tags',
	'ctags/static_array.c.tags',
	'ctags/stdcall.f.tags',
	'ctags/strings.php.tags',
	'ctags/strings.rb.tags',
	'ctags/structure.f.tags',
	'ctags/swift-declarations.swift.tags',
	'ctags/sysverilog.sv.tags',
	'ctags/tabindent.py.tags',
	'ctags/test.erl.tags',
	'ctags/test.go.tags',
	'ctags/test.py.tags',
	'ctags/test_input.rs.tags',
	'ctags/test_input2.rs.tags',
	'ctags/titles.t2t.tags',
	'ctags/traffic_signal.v.tags',
	'ctags/traits.php.tags',
	'ctags/ui5.controller.js.tags',
	'ctags/union.f.tags',
	'ctags/value.f.tags',
	'ctags/global-qualified-vars.cpp.tags',
	'ctags/var-and-return-type.cpp.tags',
	'ctags/vhdl-component.vhd.tags',
	'ctags/vhdl-local.vhd.tags',
	'ctags/vhdl-port.vhd.tags',
	'ctags/vhdl-process.vhd.tags',
	'ctags/vhdl-type.vhd.tags',
	'ctags/whitespaces.php.tags',
	'ctags/wp-guest.php.tags'
]

runner = find_program('ctags/runner.sh')
foreach t : ctags_tests
	test(t, runner,
	     args: [join_paths(meson.project_build_root(), 'geany'), files(t)],
	     env: ['top_srcdir='+meson.project_source_root(), 'top_builddir=' + meson.project_build_root()])
endforeach

process_order_sources = files([
	'ctags/process_order.c.tags',
	'ctags/process_order_1.h',
	'ctags/process_order_2.h'
])
test('ctags/processing-order', runner,
     args: [join_paths(meson.project_build_root(), 'geany'), '--result', process_order_sources],
     env: ['top_srcdir='+meson.project_source_root(), 'top_builddir='+meson.project_build_root()])
test('utils', executable('test_utils', 'test_utils.c', dependencies: test_deps))
test('sidebar', executable('test_sidebar', 'test_sidebar.c', dependencies: test_deps))
test('encodings', executable('test_encodings', 'test_encodings.c', dependencies: test_deps))

# Native Insight backend tests: no display or plugin required.
insight_index_test = executable('test_insight_native_index',
 '../insight/tests/native_index_test.c', '../insight/core/structure_select.c', link_with: insight_native,
 include_directories: include_directories('../insight/core'),
 c_args: geany_cflags + ['-UNDEBUG'], dependencies: deps + [dep_tagmanager, dep_ctags])
test('Insight native index', insight_index_test)
test('Insight tag printer record endings', find_program('python3'), args: files('../insight/tests/print_tags_test.py'))
lookup_filter_test = executable('test_insight_lookup_filter',
 '../insight/tests/lookup_filter_test.c', '../insight/desktop/lookup_filter.c',
 include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight lookup filters', lookup_filter_test)

layout_state_test = executable('test_insight_layout_state', '../insight/tests/layout_state_test.c', '../insight/desktop/layout_state.c', include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight layout state', layout_state_test)

context_search_test = executable('test_insight_context_search', '../insight/tests/context_search_test.c', '../insight/desktop/context_search.c', include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight context search', context_search_test)
notebook_store_test = executable('test_insight_notebook_store', '../insight/tests/notebook_store_test.c', '../insight/desktop/notebook_store.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight notebook store', notebook_store_test)

workspace_watch_test = executable('test_insight_workspace_watch', '../insight/tests/workspace_watch_test.c', '../insight/desktop/workspace_watch.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight workspace watcher', workspace_watch_test)

source_mask_test = executable('test_insight_source_mask', '../insight/tests/source_mask_test.c', '../insight/desktop/source_mask.c', '../insight/core/occurrences.c', '../insight/core/document.c', include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight source mask', source_mask_test)
relation_query_test = executable('test_insight_relation_query', '../insight/tests/relation_query_test.c', '../insight/desktop/relation_query.c', '../insight/desktop/type_resolve.c', '../insight/core/index.c', include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight relation query', relation_query_test)
keyword_search_test = executable('test_insight_keyword_search', '../insight/tests/keyword_search_test.c', '../insight/desktop/keyword_search.c', '../insight/desktop/context_search.c', include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight keyword search', keyword_search_test)
remote_io_test = executable('test_insight_remote_io', '../insight/tests/remote_io_test.c', '../insight/desktop/remote_io.c', '../insight/desktop/remote_credentials.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight remote IO', remote_io_test)
test('Insight remote archive packing', find_program('python3'), args: [meson.project_source_root() / 'insight/tests/remote_pack_test.py'])
ssh_console_gui_test = executable('test_insight_ssh_console_gui', '../insight/tests/ssh_console_gui_test.c', dependencies: test_deps)
test('Insight native SSH shell connection GUI', find_program('python3'), args: [meson.project_source_root() / 'insight/tests/ssh_console_fixture.py', ssh_console_gui_test.full_path()], timeout: 65, is_parallel: false)
test('Insight remote SSH project open and save GUI', find_program('python3'),
 args: [meson.project_source_root() / 'insight/tests/ssh_console_fixture.py', ssh_console_gui_test.full_path(), '--project'],
 timeout: 65, is_parallel: false)
search_state_test = executable('test_insight_search_state', '../insight/tests/search_state_test.c', '../insight/desktop/search_state.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight search state', search_state_test)
project_files_test = executable('test_insight_project_files', '../insight/tests/project_files_test.c', '../insight/desktop/project_files.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight project membership', project_files_test)
overview_gui_test = executable('test_overview_gui', '../insight/tests/overview_gui_test.c', dependencies: test_deps)
test('Insight overview GUI', overview_gui_test, timeout: 50)

structure_select_test = executable('test_insight_structure_select', '../insight/tests/structure_select_test.c', '../insight/core/structure_select.c', c_args: ['-UNDEBUG'])
test('Insight structural selection', structure_select_test)

relation_graph_layout_test = executable('test_insight_relation_graph_layout', '../insight/tests/relation_graph_layout_test.c', c_args: ['-UNDEBUG'])
test('Insight relation graph geometry', relation_graph_layout_test)

relation_graph_gui_test = executable('test_insight_relation_graph_gui', '../insight/tests/relation_graph_gui_test.c', '../src/insight-relation-graph.c', dependencies: deps)
test('Insight relation graph GUI', relation_graph_gui_test, timeout: 30)

symbol_info_gui_test = executable('test_insight_symbol_info_gui', '../insight/tests/symbol_info_gui_test.c', dependencies: test_deps)
test('Insight Symbol Info and Window List GUI', symbol_info_gui_test, timeout: 50)

help_search_gui_test = executable('test_insight_help_search_gui', '../insight/tests/help_search_gui_test.c', dependencies: test_deps)
test('Insight Help and on-demand Search GUI', help_search_gui_test, timeout: 45)

context_links_gui_test = executable('test_insight_context_links_gui', '../insight/tests/context_links_gui_test.c', dependencies: test_deps)
test('Insight language-aware Context links GUI', context_links_gui_test, timeout: 45)
test('Insight legacy generated palette recovery GUI', context_links_gui_test, env: ['INSIGHT_TEST_LEGACY_SEED=1'], timeout: 60)

languages_gui_test = executable('test_insight_languages_gui', '../insight/tests/languages_gui_test.c', dependencies: test_deps)
test('Insight language profiles GUI', languages_gui_test, timeout: 45)

i18n_gui_test = executable('test_insight_i18n_gui', '../insight/tests/i18n_gui_test.c', dependencies: test_deps)
test('Insight Russian and English interface GUI', i18n_gui_test, timeout: 45)

overview_markers_gui_test = executable('test_insight_overview_markers_gui', '../insight/tests/overview_markers_gui_test.c', dependencies: test_deps)
test('Insight overview markers GUI', overview_markers_gui_test, timeout: 30)

overview_functions_gui_test = executable('test_insight_overview_functions_gui', '../insight/tests/overview_functions_gui_test.c', dependencies: test_deps)
test('Insight overview function boundaries GUI', overview_functions_gui_test, timeout: 30)

snippet_test = executable('test_insight_snippet', '../insight/tests/snippet_test.c', '../insight/desktop/snippet.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight code templates', snippet_test)

snippet_gui_test = executable('test_insight_snippet_gui', '../insight/tests/snippet_gui_test.c', dependencies: test_deps)
test('Insight code templates GUI', snippet_gui_test, timeout: 30)

panels_gui_test = executable('test_insight_panels_gui', '../insight/tests/panels_gui_test.c', dependencies: test_deps)
test('Insight panel resizing, symbol types and contextual help GUI', panels_gui_test, timeout: 40)
test('Insight valid restored Project split GUI', panels_gui_test, env: ['GEANY_TEST_VALID_PROJECT_SPLIT=1'], timeout: 40)

symbol_types_gui_test = executable('test_insight_symbol_types_gui', '../insight/tests/symbol_types_gui_test.c', dependencies: test_deps)
test('Insight symbol type filtering GUI', symbol_types_gui_test, timeout: 40)

symbol_menu_gui_test = executable('test_insight_symbol_menu_gui', '../insight/tests/symbol_menu_gui_test.c', dependencies: test_deps)
test('Insight symbol context menus and keyboard GUI', symbol_menu_gui_test, timeout: 45)

symbol_paging_gui_test = executable('test_insight_symbol_paging_gui', '../insight/tests/symbol_paging_gui_test.c', dependencies: test_deps)
test('Insight symbol outline pagination GUI', symbol_paging_gui_test, timeout: 50)

symbol_sort_gui_test = executable('test_insight_symbol_sort_gui', '../insight/tests/symbol_sort_gui_test.c', dependencies: test_deps)
test('Insight symbol sorting GUI', symbol_sort_gui_test, timeout: 40)

symbol_locate_gui_test = executable('test_insight_symbol_locate_gui', '../insight/tests/symbol_locate_gui_test.c', dependencies: test_deps)
test('Insight locate caret symbol GUI', symbol_locate_gui_test, timeout: 40)

symbol_columns_gui_test = executable('test_insight_symbol_columns_gui', '../insight/tests/symbol_columns_gui_test.c', dependencies: test_deps)
test('Insight symbol column layouts GUI', symbol_columns_gui_test, timeout: 40)

symbol_history_gui_test = executable('test_insight_symbol_history_gui', '../insight/tests/symbol_history_gui_test.c', dependencies: test_deps)
test('Insight symbol filter history GUI', symbol_history_gui_test, timeout: 40)

workbench_twenty_gui_test = executable('test_insight_workbench_twenty_gui', '../insight/tests/workbench_twenty_gui_test.c', dependencies: test_deps)
test('Insight twenty workbench improvements GUI', workbench_twenty_gui_test, timeout: 60)

project_folders_gui_test = executable('test_insight_project_folders_gui', '../insight/tests/project_folders_gui_test.c', dependencies: test_deps)
test('Insight ten Project Folders improvements GUI', project_folders_gui_test, timeout: 60)

grouped_project_gui_test = executable('test_insight_grouped_project_gui', '../insight/tests/grouped_project_gui_test.c', dependencies: test_deps)
test('Insight grouped File Types and Categories GUI', grouped_project_gui_test, timeout: 80)

relation_transitive_gui_test = executable('test_insight_relation_transitive_gui', '../insight/tests/relation_transitive_gui_test.c', dependencies: test_deps)
test('Insight transitive Relations GUI', relation_transitive_gui_test, timeout: 45)

symbol_scopes_gui_test = executable('test_insight_symbol_scopes_gui', '../insight/tests/symbol_scopes_gui_test.c', dependencies: test_deps)
test('Insight scope hierarchy GUI', symbol_scopes_gui_test, timeout: 45)

indented_functions_gui_test = executable('test_insight_indented_functions_gui', '../insight/tests/indented_functions_gui_test.c', dependencies: test_deps)
test('Insight Python and Lua function boundaries GUI', indented_functions_gui_test, timeout: 45)

relation_tree_gui_test = executable('test_insight_relation_tree_gui', '../insight/tests/relation_tree_gui_test.c', dependencies: test_deps)
test('Insight expandable Relations tree GUI', relation_tree_gui_test, timeout: 50, is_parallel: false)

menu_alignment_gui_test = executable('test_insight_menu_alignment_gui', '../insight/tests/menu_alignment_gui_test.c', dependencies: test_deps)
test('Insight main menu baseline alignment GUI', menu_alignment_gui_test, timeout: 30)

relation_tree_graph_gui_test = executable('test_insight_relation_tree_graph_gui', '../insight/tests/relation_tree_graph_gui_test.c', '../src/insight-relation-graph.c', dependencies: deps)
test('Insight expandable relation graph GUI', relation_tree_graph_gui_test, timeout: 30, is_parallel: false)

type_resolve_test = executable('test_insight_type_resolve', '../insight/tests/type_resolve_test.c', '../insight/desktop/type_resolve.c', '../insight/core/index.c', include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight scoped type and alias resolution', type_resolve_test)

type_alias_gui_test = executable('test_insight_type_alias_gui', '../insight/tests/type_alias_gui_test.c', dependencies: test_deps)
test('Insight scoped type alias Context GUI', type_alias_gui_test, timeout: 45)

template_fields_gui_test = executable('test_insight_template_fields_gui', '../insight/tests/template_fields_gui_test.c', dependencies: test_deps)
test('Insight editable template fields GUI', template_fields_gui_test, timeout: 35)

project_templates_gui_test = executable('test_insight_project_templates_gui', '../insight/tests/project_templates_gui_test.c', dependencies: test_deps)
test('Insight project template stores GUI', project_templates_gui_test, timeout: 45)

master_list_test = executable('test_insight_master_list', '../insight/tests/master_list_test.c', '../insight/desktop/master_list.c', '../insight/desktop/project_files.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight master file list snapshots', master_list_test)

master_sync_test = executable('test_insight_master_sync', '../insight/tests/master_sync_test.c', '../insight/desktop/master_sync.c', '../insight/desktop/master_list.c', '../insight/desktop/project_files.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight background master file list synchronization', master_sync_test)

master_list_gui_test = executable('test_insight_master_list_gui', '../insight/tests/master_list_gui_test.c', dependencies: test_deps)
test('Insight master file list project GUI', master_list_gui_test, timeout: 55)

disk_browser_gui_test = executable('test_insight_disk_browser_gui', '../insight/tests/disk_browser_gui_test.c', dependencies: test_deps)
test('Insight unindexed disk browser GUI', disk_browser_gui_test, timeout: 45)

python_context_gui_test = executable('test_insight_python_context_gui', '../insight/tests/python_context_gui_test.c', dependencies: test_deps)
test('Insight Python Context and tools GUI', python_context_gui_test, timeout: 45)
panel_geometry_gui_test = executable('test_insight_panel_geometry_gui', '../insight/tests/panel_geometry_gui_test.c', dependencies: test_deps)
test('Insight initial and restored panel geometry GUI', panel_geometry_gui_test, timeout: 65)

python_imports_gui_test = executable('test_insight_python_imports_gui', '../insight/tests/python_imports_gui_test.c', dependencies: test_deps)
test('Insight explicit Python import navigation GUI', python_imports_gui_test, timeout: 45)

python_series_test = executable('test_insight_python_series',
 '../insight/tests/python_series_test.c', '../insight/core/structure_select.c', link_with: insight_native,
 include_directories: include_directories('../insight/core'),
 c_args: geany_cflags + ['-UNDEBUG'], dependencies: deps + [dep_tagmanager, dep_ctags])
test('Insight Python navigation series', python_series_test)
python_series_gui_test = executable('test_insight_python_series_gui', '../insight/tests/python_series_gui_test.c', dependencies: test_deps)
test('Insight Python navigation series GUI', python_series_gui_test, timeout: 100)
bookmark_anchors_gui_test = executable('test_insight_bookmark_anchors_gui', '../insight/tests/bookmark_anchors_gui_test.c', dependencies: test_deps)
test('Insight symbol anchored bookmarks GUI', bookmark_anchors_gui_test, timeout: 55)
formatting_gui_test = executable('test_insight_formatting_gui', '../insight/tests/formatting_gui_test.c', dependencies: test_deps)
test('Insight syntax formatting GUI', formatting_gui_test, timeout: 50)
test('Insight syntax formatting restore GUI', formatting_gui_test, timeout: 50, env: ['GEANY_TEST_FORMATTING_RESTORE=1'])
test('Insight syntax formatting invalid configuration GUI', formatting_gui_test, timeout: 50, env: ['GEANY_TEST_FORMATTING_INVALID=1'])
test('Insight syntax formatting Russian GUI', formatting_gui_test, timeout: 50, env: ['GEANY_TEST_FORMATTING_RUSSIAN=1'])

symbol_navigation_gui_test = executable('test_insight_symbol_navigation_gui', '../insight/tests/symbol_navigation_gui_test.c', dependencies: test_deps)
test('Insight symbol preview and editor navigation GUI', symbol_navigation_gui_test, timeout: 50)

project_bookmarks_gui_test = executable('test_insight_project_bookmarks_gui', '../insight/tests/project_bookmarks_gui_test.c', dependencies: test_deps)
test('Insight project bookmark stores GUI', project_bookmarks_gui_test, timeout: 55)

reference_regions_gui_test = executable('test_insight_reference_regions_gui', '../insight/tests/reference_regions_gui_test.c', dependencies: test_deps)
test('Insight reference comment regions GUI', reference_regions_gui_test, timeout: 45, is_parallel: false)
test('Insight reference comment regions restore GUI', reference_regions_gui_test, timeout: 45, env: ['GEANY_TEST_REFERENCE_RESTORE=1'])

bookmark_selection_gui_test = executable('test_insight_bookmark_selection_gui', '../insight/tests/bookmark_selection_gui_test.c', dependencies: test_deps)
test('Insight bookmark multiple selection GUI', bookmark_selection_gui_test, timeout: 45)
test('Insight bookmark deletion confirmation restore GUI', bookmark_selection_gui_test, timeout: 45, env: ['GEANY_TEST_BOOKMARK_CONFIRM_RESTORE=1'])

test('Insight bookmark close-file option restore GUI', bookmark_selection_gui_test, timeout: 45, env: ['GEANY_TEST_BOOKMARK_CLOSE_RESTORE=1'])

themes_gui_test = executable('test_insight_themes_gui', '../insight/tests/themes_gui_test.c', dependencies: test_deps)
test('Insight CSS visual themes GUI', themes_gui_test, timeout: 50)
test('Insight CSS visual theme restore GUI', themes_gui_test, timeout: 50, env: ['GEANY_TEST_THEME_RESTORE=1'])
test('Insight CSS theme panel override GUI', themes_gui_test, timeout: 50, env: ['GEANY_TEST_THEME_PANEL=1'])
test('Insight CSS theme and Cyrillic font assets', find_program('python3'), args: [meson.project_source_root() / 'insight/tests/theme_assets_test.py'])

test('Insight bookmark session option restore GUI', bookmark_selection_gui_test, timeout: 45, env: ['GEANY_TEST_BOOKMARK_PRESERVE_RESTORE=1'])
test('Insight project bookmark session cleanup GUI', project_bookmarks_gui_test, timeout: 60, env: ['GEANY_TEST_BOOKMARK_PRESERVE_OFF=1'])
test('Insight bookmark session external-change guard GUI', project_bookmarks_gui_test, timeout: 60, env: ['GEANY_TEST_BOOKMARK_PRESERVE_OFF=1', 'GEANY_TEST_BOOKMARK_PRESERVE_EXTERNAL=1'])
test('Insight bookmark session failed-cleanup GUI', project_bookmarks_gui_test, timeout: 60, env: ['GEANY_TEST_BOOKMARK_PRESERVE_OFF=1', 'GEANY_TEST_BOOKMARK_PRESERVE_FAILURE=1'])

nominal_range_test = executable('test_insight_nominal_range', '../insight/tests/nominal_range_test.c', '../insight/core/structure_select.c', '../insight/desktop/source_mask.c', dependencies: glib)
test('Insight nominal definition ranges', nominal_range_test)

test('Insight typed nonrecursive MFL directories GUI', master_list_gui_test, timeout: 60, env: ['GEANY_TEST_MFL_DIRECTORIES=1'])

test('Insight Project Files wildcard commands GUI', workbench_twenty_gui_test, timeout: 60, env: ['GEANY_TEST_FILE_WILDCARDS=1'])

file_patterns_test = executable('test_insight_file_patterns', '../insight/tests/file_patterns_test.c', '../insight/desktop/file_patterns.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight file type filename patterns', file_patterns_test)
test('Insight file type filters GUI', languages_gui_test, timeout: 45, env: ['GEANY_TEST_FILE_PATTERNS=1'])



disk_operation_test = executable('test_insight_disk_operation',
 '../insight/tests/disk_operation_test.c', '../insight/desktop/disk_operation.c',
 include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight guarded disk operations', disk_operation_test)

disk_operation_gui_test = executable('test_insight_disk_operation_gui',
 '../insight/tests/disk_operation_gui_test.c', '../src/insight-disk-browser.c',
 '../insight/desktop/disk_operation.c', '../insight/desktop/folder_layout.c', '../insight/desktop/folder_tree.c', '../insight/desktop/lookup_filter.c',
 include_directories: [igeany, iscintilla, itagmanager, include_directories('..')],
 c_args: geany_cflags, dependencies: deps)
test('Insight isolated disk operation dialogs GUI', disk_operation_gui_test, timeout: 40)

folder_layout_test = executable('test_insight_folder_layout',
 '../insight/tests/folder_layout_test.c', '../insight/desktop/folder_layout.c',
 include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight Folder Browser shape and ancestry', folder_layout_test)


git_project_test = executable('test_insight_git_project',
 '../insight/tests/git_project_test.c', '../insight/desktop/git_project.c', dependencies: deps)
test('Insight Git project transactions', git_project_test, timeout: 60)
git_project_gui_test = executable('test_insight_git_project_gui',
 '../insight/tests/git_project_gui_test.c', '../insight/desktop/git_project.c', '../src/insight-version-store.c',
 include_directories: [igeany, iscintilla, itagmanager, include_directories('..')],
 c_args: geany_cflags, dependencies: deps + [private_git_dep])
test('Insight Git project dialogs GUI', git_project_gui_test, timeout: 60)

git_native_gui_test = executable('test_insight_git_native_gui', '../insight/tests/git_native_gui_test.c', dependencies: test_deps)
test('Insight native Git project GUI', git_native_gui_test, timeout: 45, is_parallel: false)

folder_tree_gui_test = executable('test_insight_folder_tree_gui',
 '../insight/tests/folder_tree_gui_test.c', '../insight/desktop/folder_tree.c', '../insight/desktop/folder_layout.c', dependencies: deps)
test('Insight lazy folder tree GUI', folder_tree_gui_test, timeout: 45)
folder_tree_native_gui_test = executable('test_insight_folder_tree_native_gui', '../insight/tests/folder_tree_native_gui_test.c', dependencies: test_deps)
test('Insight native lazy folder tree GUI', folder_tree_native_gui_test, timeout: 45)

filetype_options_test = executable('test_insight_filetype_options', '../insight/tests/filetype_options_test.c', '../insight/desktop/filetype_options.c', dependencies: glib)
test('Insight file type editing settings', filetype_options_test)
filetype_editing_gui_test = executable('test_insight_filetype_editing_gui', '../insight/tests/filetype_editing_gui_test.c', '../insight/desktop/filetype_editing.c', '../insight/desktop/filetype_options.c', dependencies: deps)
test('Insight file type editing page GUI', filetype_editing_gui_test, timeout: 30)
filetype_options_native_gui_test = executable('test_insight_filetype_options_native_gui', '../insight/tests/filetype_options_native_gui_test.c', dependencies: test_deps)
test('Insight native file type editing GUI', filetype_options_native_gui_test, timeout: 60)

filetype_pairs_native_gui_test = executable('test_insight_filetype_pairs_native_gui', '../insight/tests/filetype_pairs_native_gui_test.c', dependencies: test_deps)
test('Insight native typing pairs GUI', filetype_pairs_native_gui_test, timeout: 40)

completion_native_gui_test = executable('test_insight_completion_native_gui', '../insight/tests/completion_native_gui_test.c', dependencies: test_deps)
test('Insight detailed completion native GUI', completion_native_gui_test, timeout: 45)

completion_settings_test = executable('test_insight_completion_settings', '../insight/tests/completion_settings_test.c', '../insight/desktop/completion_settings.c', dependencies: glib)
test('Insight completion settings', completion_settings_test)
completion_preferences_gui_test = executable('test_insight_completion_preferences_gui', '../insight/tests/completion_preferences_gui_test.c', '../insight/desktop/completion_preferences.c', '../insight/desktop/completion_settings.c', dependencies: deps)
test('Insight completion preferences GUI', completion_preferences_gui_test, timeout: 30)

completion_match_test = executable('test_insight_completion_match', '../insight/tests/completion_match_test.c', '../src/tagmanager/tm_completion.c', dependencies: glib)
test('Insight completion case matching', completion_match_test)

intelligent_paste_test = executable('test_insight_intelligent_paste', '../insight/tests/intelligent_paste_test.c', '../insight/desktop/intelligent_paste.c', dependencies: glib)
test('Insight intelligent paste transforms', intelligent_paste_test)
intelligent_paste_gui_test = executable('test_insight_intelligent_paste_native_gui', '../insight/tests/intelligent_paste_native_gui_test.c', dependencies: test_deps)
test('Insight intelligent paste native GUI', intelligent_paste_gui_test, timeout: 40, is_parallel: false)

navigation_native_gui_test = executable('test_insight_navigation_native_gui', '../insight/tests/navigation_native_gui_test.c', dependencies: test_deps)
test('Insight selection navigation native GUI', navigation_native_gui_test, timeout: 40, is_parallel: false)

# This fixture includes the production Diff/Merge window; no editor host is needed.
diff_gui_test = executable('test_insight_diff_gui',
 '../insight/tests/diff_gui_test.c', '../insight/core/diff.c', '../src/insight-stream.c', '../src/insight-stream-ui.c', dependencies: deps)
test('Insight isolated Diff Merge GUI', diff_gui_test, timeout: 45, is_parallel: false)

 directory_compare_test = executable('test_insight_directory_compare',
 '../insight/tests/directory_compare_test.c', '../insight/desktop/directory_compare.c', dependencies: deps)
test('Insight directory comparison snapshots', directory_compare_test, timeout: 45)

directory_compare_gui_test = executable('test_insight_directory_compare_gui',
 '../insight/tests/directory_compare_gui_test.c', '../insight/desktop/directory_compare.c', '../insight/desktop/directory_operation.c', '../insight/desktop/disk_operation.c', '../src/insight-list-style.c', dependencies: deps)
test('Insight isolated Directory Compare GUI', directory_compare_gui_test, timeout: 45, is_parallel: false)

directory_compare_native_gui_test = executable('test_insight_directory_compare_native_gui',
 '../insight/tests/directory_compare_native_gui_test.c', dependencies: test_deps)
test('Insight native Directory Compare routing GUI', directory_compare_native_gui_test, timeout: 45, is_parallel: false)

# Exact-byte directory mutations are independent of the editor host.
directory_operation_test = executable('test_insight_directory_operation',
 '../insight/tests/directory_operation_test.c', '../insight/desktop/directory_operation.c', '../insight/desktop/disk_operation.c', dependencies: deps)
test('Insight guarded directory file operations', directory_operation_test, timeout: 45)

unified_workbench_gui_test = executable('test_insight_unified_workbench_gui', '../insight/tests/unified_workbench_gui_test.c', dependencies: test_deps)
test('Insight unified file search and symbols GUI', unified_workbench_gui_test, timeout: 45, is_parallel: false)

source_link_anchor_test = executable('test_insight_source_link_anchor', '../insight/tests/source_link_anchor_test.c', '../insight/desktop/source_link_anchor.c', include_directories: include_directories('../insight/desktop'), c_args: ['-UNDEBUG'])
test('Insight source link edit anchors', source_link_anchor_test)
source_links_native_gui_test = executable('test_insight_source_links_native_gui', '../insight/tests/source_links_native_gui_test.c', dependencies: test_deps)
test('Insight native search source links GUI', source_links_native_gui_test, timeout: 45, is_parallel: false)

relation_graph_viewport_gui_test = executable('test_insight_relation_graph_viewport_gui', '../insight/tests/relation_graph_viewport_gui_test.c', '../src/insight-relation-graph.c', dependencies: deps)
test('Insight relation graph viewport GUI', relation_graph_viewport_gui_test, timeout: 30, is_parallel: false)

relation_graph_print_gui_test = executable('test_insight_relation_graph_print_gui', '../insight/tests/relation_graph_print_gui_test.c', '../src/insight-relation-graph.c', dependencies: deps)
test('Insight relation graph printing GUI', relation_graph_print_gui_test, timeout: 60, is_parallel: false)

relation_history_gui_test = executable('test_insight_relation_history_gui', '../insight/tests/relation_history_gui_test.c', dependencies: test_deps)
test('Insight native relation history GUI', relation_history_gui_test, timeout: 45, is_parallel: false)

relation_nodes_gui_test = executable('test_insight_relation_nodes_gui', '../insight/tests/relation_nodes_gui_test.c', dependencies: test_deps)
test('Insight native relation node removal GUI', relation_nodes_gui_test, timeout: 45, is_parallel: false)

panel_state_gui_test = executable('test_insight_panel_state_gui', '../insight/tests/panel_state_gui_test.c', dependencies: test_deps)
test('Insight individual panel layout geometry and restart GUI', panel_state_gui_test, timeout: 60)

panel_groups_gui_test = executable('test_insight_panel_groups_gui', '../insight/tests/panel_groups_gui_test.c', dependencies: test_deps)
test('Insight floating panel groups and restart GUI', panel_groups_gui_test, timeout: 65, is_parallel: false)

test('Insight physical panel drag and restart GUI', panel_groups_gui_test, env: ['GEANY_TEST_DRAG=1'], timeout: 65, is_parallel: false)

editor_drag_gui_test = executable('test_insight_editor_drag_gui', '../insight/tests/editor_drag_gui_test.c', dependencies: test_deps)
test('Insight native editor Ctrl drag copy and move', editor_drag_gui_test, timeout: 60, is_parallel: false)

duplicate_selection_gui_test = executable('test_insight_duplicate_selection_gui', '../insight/tests/duplicate_selection_gui_test.c', dependencies: test_deps)
test('Insight exact selection duplication GUI', duplicate_selection_gui_test, timeout: 30, is_parallel: false)

symbol_edit_gui_test = executable('test_insight_symbol_edit_gui', '../insight/tests/symbol_edit_gui_test.c', dependencies: test_deps)
test('Insight native symbol copy cut duplicate GUI', symbol_edit_gui_test, timeout: 40, is_parallel: false)

selection_history_gui_test = executable('test_insight_selection_history_gui', '../insight/tests/selection_history_gui_test.c', dependencies: test_deps)
test('Insight native Selection History and edit anchors GUI', selection_history_gui_test, timeout: 40, is_parallel: false)

bulk_undo_gui_test = executable('test_insight_bulk_undo_gui', '../insight/tests/bulk_undo_gui_test.c', dependencies: test_deps)
test('Insight native cancellable Undo All Redo All GUI', bulk_undo_gui_test, timeout: 40, is_parallel: false)

insert_tools_gui_test = executable('test_insight_insert_tools_gui', '../insight/tests/insert_tools_gui_test.c', dependencies: test_deps)
test('Insight native GUID character and clipboard tools GUI', insert_tools_gui_test, timeout: 40, is_parallel: false)

text_transfer_test = executable('test_insight_text_transfer', '../insight/tests/text_transfer_test.c', '../insight/desktop/text_transfer.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight bounded UTF-8 text transfer', text_transfer_test)

file_text_gui_test = executable('test_insight_file_text_gui', '../insight/tests/file_text_gui_test.c', dependencies: test_deps)
test('Insight native Insert File Save Selection Save Copy GUI', file_text_gui_test, timeout: 60, is_parallel: false)

renumber_test = executable('test_insight_renumber', '../insight/tests/renumber_test.c', '../insight/desktop/renumber.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight bounded integer renumber', renumber_test)
renumber_gui_test = executable('test_insight_renumber_gui', '../insight/tests/renumber_gui_test.c', dependencies: test_deps)
test('Insight native Renumber GUI', renumber_gui_test, timeout: 40, is_parallel: false)

paragraph_test = executable('test_insight_paragraph', '../insight/tests/paragraph_test.c', '../insight/desktop/paragraph.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight paragraph scope and transformations', paragraph_test)
paragraph_gui_test = executable('test_insight_paragraph_gui', '../insight/tests/paragraph_gui_test.c', dependencies: test_deps)
test('Insight native Paragraph and Lines GUI', paragraph_gui_test, timeout: 40, is_parallel: false)

line_insert_test = executable('test_insight_line_insert', '../insight/tests/line_insert_test.c', '../insight/desktop/line_insert.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight line insertion plans', line_insert_test)
line_insert_gui_test = executable('test_insight_line_insert_gui', '../insight/tests/line_insert_gui_test.c', dependencies: test_deps)
test('Insight native line insertion commands and preview GUI', line_insert_gui_test, timeout: 40, is_parallel: false)

text_boundary_test = executable('test_insight_text_boundary', '../insight/tests/text_boundary_test.c', '../insight/desktop/text_boundary.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight smart line and sentence text boundaries', text_boundary_test)
text_boundary_gui_test = executable('test_insight_text_boundary_gui', '../insight/tests/text_boundary_gui_test.c', dependencies: test_deps)
test('Insight native smart edges sentence and word fragments GUI', text_boundary_gui_test, timeout: 40, is_parallel: false)

calculate_test = executable('test_insight_calculate', '../insight/tests/calculate_test.c', '../insight/desktop/calculate.c', include_directories: include_directories('../insight/desktop'), dependencies: deps + [cc.find_library('m', required: false)], c_args: ['-UNDEBUG'])
test('Insight bounded expression calculation', calculate_test)
calculate_gui_test = executable('test_insight_calculate_gui', '../insight/tests/calculate_gui_test.c', dependencies: test_deps)
test('Insight native Calculate selection and calculator GUI', calculate_gui_test, timeout: 45, is_parallel: false)
file_status_gui_test = executable('test_insight_file_status_gui', '../insight/tests/file_status_gui_test.c', dependencies: test_deps)
test('Insight native file status reporting GUI', file_status_gui_test, timeout: 35, is_parallel: false)

viewport_gui_test = executable('test_insight_viewport_gui', '../insight/tests/viewport_gui_test.c', dependencies: test_deps)
test('Insight native viewport scrolling and window edges GUI', viewport_gui_test, timeout: 40, is_parallel: false)

word_edit_gui_test = executable('test_insight_word_edit_gui', '../insight/tests/word_edit_gui_test.c', dependencies: test_deps)
test('Insight native word cut and character line deletion GUI', word_edit_gui_test, timeout: 40, is_parallel: false)

command_list_gui_test = executable('test_insight_command_list_gui', '../insight/tests/command_list_gui_test.c', dependencies: test_deps)
test('Insight native command and key reference buffers GUI', command_list_gui_test, timeout: 40, is_parallel: false)

command_browser_gui_test = executable('test_insight_command_browser_gui', '../insight/tests/command_browser_gui_test.c', dependencies: test_deps)
test('Insight native searchable command browser GUI', command_browser_gui_test, timeout: 45, is_parallel: false)

back_toggle_gui_test = executable('test_insight_back_toggle_gui', '../insight/tests/back_toggle_gui_test.c', dependencies: test_deps)
test('Insight native Go Back Toggle GUI', back_toggle_gui_test, timeout: 40, is_parallel: false)

restore_lines_test = executable('test_insight_restore_lines', '../insight/tests/restore_lines_test.c', '../insight/core/restore_lines.c', '../insight/core/diff.c', include_directories: include_directories('../insight/core'), c_args: ['-UNDEBUG'])
test('Insight original-line restoration plans', restore_lines_test)

restore_lines_gui_test = executable('test_insight_restore_lines_gui', '../insight/tests/restore_lines_gui_test.c', dependencies: test_deps)
test('Insight native original snapshots and Restore Lines GUI', restore_lines_gui_test, timeout: 50, is_parallel: false)

original_changes_gui_test = executable('test_insight_original_changes_gui', '../insight/tests/original_changes_gui_test.c', dependencies: test_deps)
test('Insight native original changes and Restore File GUI', original_changes_gui_test, timeout: 50, is_parallel: false)

delimiter_navigation_test = executable('test_insight_delimiter_navigation', '../insight/tests/delimiter_navigation_test.c', '../insight/core/delimiter_navigation.c', include_directories: include_directories('../insight/core'), c_args: ['-UNDEBUG'])
test('Insight delimiter navigation core', delimiter_navigation_test)

delimiter_navigation_gui_test = executable('test_insight_delimiter_navigation_gui', '../insight/tests/delimiter_navigation_gui_test.c', dependencies: test_deps)
test('Insight native delimiter navigation and enclosing pairs GUI', delimiter_navigation_gui_test, timeout: 50, is_parallel: false)

selection_search_gui_test = executable('test_insight_selection_search_gui', '../insight/tests/selection_search_gui_test.c', dependencies: test_deps)
test('Insight native selection search and match list GUI', selection_search_gui_test, timeout: 50, is_parallel: false)

repeat_typing_test = executable('test_insight_repeat_typing', '../insight/tests/repeat_typing_test.c', '../insight/core/repeat_typing.c', include_directories: include_directories('../insight/core'), c_args: ['-UNDEBUG'])
test('Insight literal typing repetition plans', repeat_typing_test)

typing_replay_gui_test = executable('test_insight_typing_replay_gui', '../insight/tests/typing_replay_gui_test.c', dependencies: test_deps)
test('Insight native typing replay and history GUI', typing_replay_gui_test, timeout: 55, is_parallel: false)

checkpoint_gui_test = executable('test_insight_checkpoint_gui', '../insight/tests/checkpoint_gui_test.c', dependencies: test_deps)
test('Insight native Checkpoint and Checkpoint All GUI', checkpoint_gui_test, timeout: 50, is_parallel: false)

backup_store_test = executable('test_insight_backup_store', '../insight/tests/backup_store_test.c', '../insight/desktop/backup_store.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight guarded backup snapshot store', backup_store_test, timeout: 40)
backup_gui_test = executable('test_insight_backup_gui', '../insight/tests/backup_gui_test.c', dependencies: test_deps)
test('Insight native backup versions GUI', backup_gui_test, timeout: 55, is_parallel: false)

snapshot_compare_gui_test = executable('test_insight_snapshot_compare_gui', '../insight/tests/snapshot_compare_gui_test.c', dependencies: test_deps)
test('Insight native snapshot comparison GUI', snapshot_compare_gui_test, timeout: 55, is_parallel: false)


git_history_test = executable('test_insight_git_history', '../insight/tests/git_history_test.c', '../insight/desktop/git_history.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight read-only Git history objects', git_history_test, timeout: 45)
git_history_gui_test = executable('test_insight_git_history_gui', '../insight/tests/git_history_gui_test.c', dependencies: test_deps)
test('Insight native Git history and diff GUI', git_history_gui_test, timeout: 55, is_parallel: false)

project_report_test = executable('test_insight_project_report', '../insight/tests/project_report_test.c', '../insight/desktop/project_report.c', '../insight/desktop/text_transfer.c', '../insight/core/index.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight deterministic project report and export', project_report_test, timeout: 40)
project_report_gui_test = executable('test_insight_project_report_gui', '../insight/tests/project_report_gui_test.c', dependencies: test_deps)
test('Insight native project report and file list GUI', project_report_gui_test, timeout: 60, is_parallel: false)

html_export_test = executable('test_insight_html_export', '../insight/tests/html_export_test.c', '../insight/desktop/html_export.c', '../insight/desktop/text_transfer.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight styled HTML serialization and destinations', html_export_test, timeout: 40)
html_export_gui_test = executable('test_insight_html_export_gui', '../insight/tests/html_export_gui_test.c', dependencies: test_deps)
test('Insight native styled HTML export GUI', html_export_gui_test, timeout: 60, is_parallel: false)

console_ai_test = executable('test_insight_console_ai_gui', '../insight/tests/ai_console_gui_test.c', dependencies: test_deps)
test('Insight native console AI and guarded review GUI', console_ai_test, args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py'], timeout: 60, is_parallel: false)
test('Insight compatible AI protocol', find_program('python3'), args: [meson.project_source_root() / 'insight/tests/ai_client_test.py'], timeout: 30)
test('Insight home AI routing, models and capabilities', find_program('python3'),
 args: [meson.project_source_root() / 'insight/tests/ai_home_test.py'], timeout: 35)

ai_change_git_test = executable('test_insight_ai_change_git', '../insight/tests/ai_change_git_test.c',
 '../src/insight-ai-change-git.c', '../src/insight-version-store.c', '../src/insight-version-query.c', '../src/insight-version-worktree.c', '../src/insight-version-history.c', '../src/insight-version-diff.c', '../src/insight-version-patch.c', dependencies: deps + [private_git_dep], c_args: ['-UNDEBUG'])
test('Insight embedded version history and isolated repositories', ai_change_git_test)

ai_edit_session_test = executable('test_insight_ai_edit_session', '../insight/tests/ai_edit_session_test.c', '../insight/desktop/ai_edit_session.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight cumulative AI edits and prompt usage', ai_edit_session_test)
editor_ai_test = executable('test_insight_editor_ai_gui', '../insight/tests/editor_ai_gui_test.c', dependencies: test_deps)
test('Insight native editor AI variants and project review GUI', editor_ai_test, args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py'], timeout: 60, is_parallel: false)
test('Insight AI toolbar project creation and console repair GUI', editor_ai_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--workspace'], timeout: 60, is_parallel: false)
test('Insight AI generated drafts, placement and source relations GUI', editor_ai_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--placement'], timeout: 60, is_parallel: false)
test('Insight AI editor popup and durable change history GUI', editor_ai_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--context-history'], timeout: 60, is_parallel: false)

test('Insight AI source diagrams and local work reports GUI', editor_ai_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--actions'], timeout: 60, is_parallel: false)

test('Insight isolated AI experiment, regression, graphs and selected inverse GUI', editor_ai_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--roadmap'], timeout: 65, is_parallel: false)

test('Insight experiment rehearsal, patch exchange, variant comparison and check replay GUI', editor_ai_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--replay'], timeout: 65, is_parallel: false)
test('Insight automatic AI debugger, benchmark and cancellation GUI', editor_ai_test,
  args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--automatic'],
  timeout: 105, is_parallel: false)
test('Insight automatic AI language adapters and GDB timeout', find_program('python3'),
  args: [meson.project_source_root() / 'insight/tests/automatic_debug_test.py'], timeout: 55)
test('Insight Swift and Node debugging adapters', find_program('python3'),
  args: [meson.project_source_root() / 'insight/tests/swift_node_debug_test.py'], timeout: 55)
test('Insight portable experiment workflow and evidence', find_program('python3'),
  args: [meson.project_source_root() / 'insight/tests/experiment_workflow_test.py'], timeout: 65)
test('Insight browser delivery, virtual clock and rolling compatibility', find_program('python3'),
  args: [meson.project_source_root() / 'insight/tests/browser_delivery_test.py'], timeout: 220)
test('Insight project npm, Chromium and SwiftPM debugger checks', find_program('python3'),
  args: [meson.project_source_root() / 'insight/tests/project_language_debug_test.py'], timeout: 175)
test('Insight automatic TypeScript and semi-automatic debugger review GUI', editor_ai_test,
  args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--language-debug'],
  timeout: 60, is_parallel: false)

test('Insight automatic Chromium and semi-automatic browser debugger GUI', editor_ai_test,
  args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--browser-debug'],
  timeout: 120, is_parallel: false)
test('Insight automatic SwiftPM and semi-automatic debugger review GUI', editor_ai_test,
  args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--swiftpm-debug'],
  timeout: 180, is_parallel: false)

replace_files_test = executable('test_insight_replace_files', '../insight/tests/replace_files_test.c', '../insight/desktop/replace_files.c', '../insight/desktop/source_mask.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight bounded Replace Files plans', replace_files_test, timeout: 35)
replace_files_gui_test = executable('test_insight_replace_files_gui', '../insight/tests/replace_files_gui_test.c', dependencies: test_deps)
test('Insight native Replace Files preview and guarded buffers GUI', replace_files_gui_test, timeout: 60, is_parallel: false)

replace_files_review_gui_test = executable('test_insight_replace_files_review_gui', '../insight/tests/replace_files_review_gui_test.c', dependencies: test_deps)
test('Insight native replacement confirmation and 128-file batches GUI', replace_files_review_gui_test, timeout: 90, is_parallel: false)

renumber_ranges_gui_test = executable('test_insight_renumber_ranges_gui', '../insight/tests/renumber_ranges_gui_test.c', dependencies: test_deps)
test('Insight native column and multiple renumber GUI', renumber_ranges_gui_test, timeout: 85, is_parallel: false)

buffer_transfer_gui_test = executable('test_insight_buffer_transfer_gui', '../insight/tests/buffer_transfer_gui_test.c', dependencies: test_deps)
test('Insight native buffer text transfer GUI', buffer_transfer_gui_test, timeout: 60, is_parallel: false)

symbol_edit_plan_test = executable('test_insight_symbol_edit_plan', '../insight/tests/symbol_edit_plan_test.c', '../insight/desktop/symbol_edit.c', '../insight/desktop/text_transfer.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight guarded symbol edit plans', symbol_edit_plan_test)

paste_symbol_gui_test = executable('test_insight_paste_symbol_gui', '../insight/tests/paste_symbol_gui_test.c', dependencies: test_deps)
test('Insight native Paste Symbol guarded preview GUI', paste_symbol_gui_test, timeout: 55, is_parallel: false)

project_db_test = executable('test_insight_project_db', '../insight/tests/project_db_test.c', '../insight/desktop/project_db.c', '../insight/core/index.c', include_directories: include_directories('../insight/desktop','../insight/core'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight persistent project database', project_db_test)
project_db_gui_test = executable('test_insight_project_db_gui', '../insight/tests/project_db_gui_test.c', dependencies: test_deps)
test('Insight native persistent incremental project GUI', project_db_gui_test, timeout: 110, is_parallel: false)

word_highlights_gui_test = executable('test_insight_word_highlights_gui', '../insight/tests/word_highlights_gui_test.c', dependencies: test_deps)
test('Insight persistent word highlights GUI', word_highlights_gui_test, timeout: 50, is_parallel: false)

window_batch_gui_test = executable('test_insight_window_batch_gui', '../insight/tests/window_batch_gui_test.c', dependencies: test_deps)
test('Insight open window batch actions GUI', window_batch_gui_test, timeout: 50, is_parallel: false)

web_search_test = executable('test_insight_web_search', '../insight/tests/web_search_test.c', '../insight/desktop/web_search.c', include_directories: include_directories('../insight/desktop'), dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight escaped web search URLs', web_search_test)
web_search_gui_test = executable('test_insight_web_search_gui', '../insight/tests/web_search_gui_test.c', dependencies: test_deps)
test('Insight native Search Web and Search Engines GUI', web_search_gui_test, timeout: 45, is_parallel: false)

ai_profiles_gui_test = executable('test_insight_ai_profiles_gui', '../insight/tests/ai_profiles_gui_test.c', dependencies: test_deps)
test('Insight shared AI profiles and parallel answer selection GUI', ai_profiles_gui_test, args: [meson.project_source_root() / 'insight/tests/ai_profiles_mock_server.py'], timeout: 55, is_parallel: false)
test('Insight home AI connection settings GUI', ai_profiles_gui_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--home'], timeout: 55, is_parallel: false)
test('Insight home AI menu, wizard and share GUI', ai_profiles_gui_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--hub'], timeout: 55, is_parallel: false)
test('Insight home AI dialog policies and context GUI', ai_profiles_gui_test,
 args: [meson.project_source_root() / 'insight/tests/ai_mock_server.py', '--dialog'], timeout: 55, is_parallel: false)
test('Insight authenticated home AI sharing', find_program('python3'),
 args: [meson.project_source_root() / 'insight/tests/ai_share_test.py'], timeout: 30)

panel_activation_gui_test = executable('test_insight_panel_activation_gui', '../insight/tests/panel_activation_gui_test.c', dependencies: test_deps)
test('Insight native panel activation and focus commands GUI', panel_activation_gui_test, timeout: 35, is_parallel: false)

outlining_gui_test = executable('test_insight_outlining_gui', '../insight/tests/outlining_gui_test.c', dependencies: test_deps)
test('Insight native code outlining and block browser GUI', outlining_gui_test, timeout: 35, is_parallel: false)

appearance_gui_test = executable('test_insight_appearance_gui', '../insight/tests/appearance_gui_test.c', dependencies: test_deps)
test('Insight classic and macOS interface styles GUI', appearance_gui_test, timeout: 45, is_parallel: false)
test('Insight macOS interface style startup restore GUI', appearance_gui_test, timeout: 45, is_parallel: false, env: ['GEANY_TEST_APPEARANCE_RESTORE=1'])
test('Insight macOS appearance variant startup GUI', appearance_gui_test, timeout: 45, is_parallel: false, env: ['GEANY_TEST_APPEARANCE_RESTORE=variant'])
tree_expand_test = executable('test_insight_tree_expand', '../insight/tests/tree_expand_gui_test.c', '../src/insight-tree-expand.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight bounded selected tree expansion GUI', tree_expand_test, timeout: 35, is_parallel: false)

reload_modified_gui_test = executable('test_insight_reload_modified_gui', '../insight/tests/reload_modified_gui_test.c', dependencies: test_deps)
test('Insight native Reload Modified Files guarded batches GUI', reload_modified_gui_test, timeout: 50, is_parallel: false)

macos_windows_gui_test = executable('test_insight_macos_windows_gui', '../insight/tests/macos_windows_gui_test.c', dependencies: test_deps)
test('Insight independent macOS windows and minimap scale GUI', macos_windows_gui_test, timeout: 90, is_parallel: false)
test('Insight independent macOS windows startup GUI', macos_windows_gui_test, timeout: 90, is_parallel: false, env: ['GEANY_TEST_INDEPENDENT_RESTORE=1'])

recording_gui_test = executable('test_insight_recording_gui', '../insight/tests/command_recording_gui_test.c', dependencies: test_deps)
test('Insight native command recording GUI', recording_gui_test, timeout: 70, is_parallel: false)
test('Insight project command recording startup GUI', recording_gui_test, timeout: 40, is_parallel: false, env: ['GEANY_TEST_RECORDING_PROJECT_STARTUP=1'])

macos_menu_gui_test = executable('test_insight_macos_menu_gui', '../insight/tests/macos_menu_gui_test.c', dependencies: test_deps)
test('Insight compact macOS menus and live materials GUI', macos_menu_gui_test, timeout: 40, is_parallel: false)

relation_results_gui_test = executable('test_insight_relation_results_gui', '../insight/tests/relation_results_gui_test.c', dependencies: test_deps)
test('Insight native relation outline and batch bookmarks GUI', relation_results_gui_test, timeout: 50, is_parallel: false)

list_tools_gui_test = executable('test_insight_list_tools_gui', '../insight/tests/list_tools_gui_test.c', '../src/insight-list-tools.c', '../src/insight-text-print.c', dependencies: deps)
test('Insight list copy and search GUI', list_tools_gui_test, timeout: 45, is_parallel: false)

text_print_gui_test = executable('test_insight_text_print_gui', '../insight/tests/text_print_gui_test.c', '../src/insight-text-print.c', dependencies: deps)
test('Insight paginated text printing GUI', text_print_gui_test, timeout: 60, is_parallel: false)

function_targets_gui_test = executable('test_insight_function_targets_gui', '../insight/tests/function_targets_gui_test.c', dependencies: test_deps)
test('Insight function targets and Symbol Info categories GUI', function_targets_gui_test, timeout: 55, is_parallel: false)

browser_mode_gui_test = executable('test_insight_browser_mode_gui', '../insight/tests/browser_mode_gui_test.c', dependencies: test_deps)
test('Insight native Browser Mode GUI', browser_mode_gui_test, timeout: 50, is_parallel: false)

scroll_links_gui_test = executable('test_insight_scroll_links_gui', '../insight/tests/scroll_links_gui_test.c', dependencies: test_deps)
test('Insight native source scroll links GUI', scroll_links_gui_test, timeout: 50, is_parallel: false)

incremental_search_gui_test = executable('test_insight_incremental_search_gui', '../insight/tests/incremental_search_gui_test.c', dependencies: test_deps)
test('Insight native incremental search GUI', incremental_search_gui_test, timeout: 50, is_parallel: false)

terminal_core_test = executable('test_insight_terminal_core', '../insight/tests/terminal_core_test.c', link_with: insight_vterm)
test('Insight portable VT terminal core', terminal_core_test)
terminal_widget_gui_test = executable('test_insight_terminal_widget_gui', '../insight/tests/terminal_widget_gui_test.c', '../src/insight-terminal.c', include_directories: include_directories('..', '../src', '../scintilla/include'), link_with: insight_vterm, dependencies: deps)
test('Insight production VT terminal widget GUI', terminal_widget_gui_test, timeout: 30, is_parallel: false)
tty_console_gui_test = executable('test_insight_tty_console_gui', '../insight/tests/tty_console_gui_test.c', dependencies: test_deps)
test('Insight native TTY terminal GUI', find_program('python3'), args: [meson.project_source_root() / 'insight/tests/tty_console_fixture.py', tty_console_gui_test.full_path()], timeout: 35, is_parallel: false)

hex_gui_test = executable('test_insight_hex_gui', '../insight/tests/hex_gui_test.c', '../src/insight-stream.c', '../src/insight-stream-ui.c', dependencies: deps)
test('Insight binary merge and hex Base64 export GUI', hex_gui_test, timeout: 40, is_parallel: false)

compare_ui_gui_test = executable('test_insight_compare_ui_gui', '../insight/tests/compare_ui_gui_test.c', dependencies: deps)
test('Insight comparison toolbar natural height and collapse GUI', compare_ui_gui_test, timeout: 25, is_parallel: false)

if host_machine.system() != 'windows'
stream_test = executable('test_insight_stream', '../insight/tests/stream_test.c', '../src/insight-stream.c')
test('Insight streaming large file piece table', stream_test, timeout: 60)
endif

stream_gui_test = executable('test_insight_stream_gui', '../insight/tests/stream_gui_test.c', '../src/insight-stream.c', dependencies: deps)
test('Insight streaming comparison and history GUI', stream_gui_test, timeout: 40, is_parallel: false)

source_arrangement_gui_test = executable('test_insight_source_arrangement_gui', '../insight/tests/source_arrangement_gui_test.c', dependencies: test_deps)
test('Insight native source window arrangements GUI', source_arrangement_gui_test, timeout: 50, is_parallel: false)

window_motion_test = executable('test_insight_window_motion', '../insight/tests/window_motion_test.c', '../insight/desktop/window_motion.c', dependencies: cc.find_library('m', required: false))
test('Insight workarea window motion and equal speed', window_motion_test)

side_tabs_gui_test = executable('test_insight_side_tabs_gui', '../insight/tests/side_tabs_gui_test.c', '../src/insight-side-tabs.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight proportional side tabs and carousel GUI', side_tabs_gui_test, timeout: 35, is_parallel: false)

custom_command_test = executable('test_insight_custom_command', '../insight/tests/custom_command_test.c', '../insight/desktop/custom_command.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight custom command expansion and persistence', custom_command_test, timeout: 30)
if host_machine.system() != 'windows'
  custom_commands_gui_test = executable('test_insight_custom_commands_gui', '../insight/tests/custom_commands_gui_test.c', '../insight/desktop/custom_command.c', dependencies: test_deps)
  test('Insight native custom commands GUI', custom_commands_gui_test, timeout: 60, is_parallel: false)
endif

menu_palette_gui_test = executable('test_insight_menu_palette_gui', '../insight/tests/menu_palette_gui_test.c', dependencies: test_deps)
test('Insight detachable menu palettes GUI', menu_palette_gui_test, timeout: 40, is_parallel: false)

control_flow_test = executable('test_insight_control_flow', '../insight/core/control_flow.c', '../insight/tests/control_flow_test.c')
test('Insight structured control flow core', control_flow_test)
source_routes_gui_test = executable('test_insight_source_routes_gui', '../insight/tests/source_routes_gui_test.c', dependencies: test_deps)
test('Insight native source routes and flow GUI', source_routes_gui_test, timeout: 80, is_parallel: false)
test('Insight temporary open-file workspace GUI', source_routes_gui_test, args: ['--temporary'], timeout: 75, is_parallel: false)

call_paths_test = executable('test_insight_call_paths', '../insight/tests/call_paths_test.c', '../insight/desktop/call_paths.c', '../insight/desktop/clang_backend.c', '../insight/desktop/clang_calls.cpp', '../insight/desktop/class_report.c', '../insight/desktop/source_mask.c', '../insight/core/structure_select.c', '../insight/core/index.c', dependencies: deps)
test('Insight bounded project call paths', call_paths_test)

clang_backend_test = executable('test_insight_clang_backend', '../insight/tests/clang_backend_test.c', '../insight/desktop/clang_backend.c', '../insight/desktop/clang_calls.cpp', '../insight/desktop/class_report.c', '../insight/desktop/call_paths.c', '../insight/desktop/source_mask.c', '../insight/core/structure_select.c', '../insight/core/index.c', dependencies: deps, c_args: basic_cflags, cpp_args: basic_cflags + (clang_cpp_enabled ? cxx.get_supported_arguments(['-fno-rtti']) : []), include_directories: '..')
test('Insight Clang semantic frontend', clang_backend_test, timeout: 60)
project_membership_gui_test = executable('test_insight_project_membership_gui', '../insight/tests/project_membership_gui_test.c', dependencies: test_deps)
test('Insight project membership browser GUI', project_membership_gui_test, timeout: 60)

virtual_list_gui_test = executable('test_insight_virtual_list_gui', '../insight/tests/virtual_list_gui_test.c', dependencies: test_deps)
test('Insight bounded virtual list GUI', virtual_list_gui_test, timeout: 30)

macos_geometry_gui_test = executable('test_insight_macos_geometry_gui', '../insight/tests/macos_geometry_gui_test.c', dependencies: test_deps)
test('Insight macOS workarea maximize and submenu GUI', macos_geometry_gui_test, timeout: 50)

slang_completion_gui_test = executable('test_insight_slang_completion_gui', '../insight/tests/slang_completion_gui_test.c', dependencies: test_deps)
test('Insight HDL semantic completion GUI', slang_completion_gui_test, timeout: 45)

# The debugger GUI scenario uses Icarus installed by the platform build launcher.
executable('test_insight_verilog_debugger_gui',
  '../insight/tests/verilog_debugger_gui_test.c', dependencies: test_deps)
executable('test_insight_native_debugger_gui',
  '../insight/tests/native_debugger_gui_test.c', dependencies: test_deps)

ssh_setup_test = executable('test_insight_ssh_setup', '../insight/tests/ssh_setup_test.c',
  '../insight/desktop/ssh_auth.c', '../insight/desktop/ssh_setup.c',
  '../insight/desktop/remote_io.c', '../insight/desktop/remote_credentials.c',
  include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight SSH onboarding and private credentials', ssh_setup_test)
ssh_setup_gui_test = executable('test_insight_ssh_setup_gui', '../insight/tests/ssh_setup_gui_test.c',
  '../insight/desktop/ssh_auth.c', '../insight/desktop/ssh_setup.c',
  '../insight/desktop/remote_io.c', '../insight/desktop/remote_credentials.c',
  include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight production SSH setup wizard GUI', ssh_setup_gui_test, timeout: 45)

search_commands_gui_test = executable('test_insight_search_commands_gui', '../insight/tests/search_commands_gui_test.c', dependencies: test_deps)
test('Insight native search commands GUI', search_commands_gui_test, timeout: 45, is_parallel: false)

hdl_search_gui_test = executable('test_insight_hdl_search_gui', '../insight/tests/hdl_search_gui_test.c', dependencies: test_deps)
test('Insight HDL project search GUI', hdl_search_gui_test, timeout: 55, is_parallel: false)
source_mask_verilog_test = executable('test_insight_source_mask_verilog', '../insight/tests/source_mask_verilog_test.c', '../insight/desktop/source_mask.c', include_directories: include_directories('../insight/desktop'), dependencies: glib)
test('Insight Verilog source regions', source_mask_verilog_test)

include_language_test = executable('test_insight_include_language', '../insight/tests/include_language_test.c', '../insight/desktop/include_language.c', '../insight/desktop/source_mask.c', include_directories: include_directories('../insight/desktop'), dependencies: deps)
test('Insight mixed include ownership', include_language_test)

mixed_includes_gui_test = executable('test_insight_mixed_includes_gui', '../insight/tests/mixed_includes_gui_test.c', dependencies: test_deps)
test('Insight mixed C C++ HDL includes GUI', mixed_includes_gui_test, timeout: 55, is_parallel: false)

executable('test_insight_script_debugger_lifecycle_gui',
  '../insight/tests/script_debugger_lifecycle_gui_test.c', dependencies: test_deps)

executable('test_insight_file_compare_gui', '../insight/tests/file_compare_gui_test.c', dependencies: test_deps)

literal_selection_test = executable('test_insight_literal_selection', '../insight/tests/literal_selection_test.c',
 '../insight/desktop/source_mask.c', dependencies: glib)
test('Insight literal delimiter selection', literal_selection_test)
literal_selection_gui_test = executable('test_insight_literal_selection_gui',
 '../insight/tests/literal_selection_gui_test.c', dependencies: test_deps)
test('Insight native literal delimiter selection GUI', literal_selection_gui_test, timeout: 45, is_parallel: false)

paste_policy_gui_test = executable('test_insight_paste_policy_gui', '../insight/tests/paste_policy_gui_test.c', dependencies: test_deps)
test('Insight unified paste policy native GUI', paste_policy_gui_test, timeout: 55, is_parallel: false)

custom_command_bulk_test = executable('test_insight_custom_command_bulk', '../insight/tests/custom_command_bulk_test.c', '../insight/desktop/custom_command.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight bulk custom command arguments', custom_command_bulk_test)
custom_command_bulk_gui_test = executable('test_insight_custom_command_bulk_gui', '../insight/tests/custom_command_bulk_gui_test.c', dependencies: test_deps)
test('Insight native bulk custom commands GUI', custom_command_bulk_gui_test, timeout: 60, is_parallel: false)

custom_command_selection_test = executable('test_insight_custom_command_selection', '../insight/tests/custom_command_selection_test.c', '../insight/desktop/custom_command.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight custom command selection snapshots', custom_command_selection_test)
custom_command_selection_gui_test = executable('test_insight_custom_command_selection_gui', '../insight/tests/custom_command_selection_gui_test.c', dependencies: test_deps)
test('Insight native selection custom commands GUI', custom_command_selection_gui_test, timeout: 75, is_parallel: false)

custom_command_output_gui_test = executable('test_insight_custom_command_output_gui', '../insight/tests/custom_command_output_gui_test.c', dependencies: test_deps)
test('Insight native stdout replacement review GUI', custom_command_output_gui_test, timeout: 75, is_parallel: false)

custom_command_diagnostics_test = executable('test_insight_custom_command_diagnostics', '../insight/tests/custom_command_diagnostics_test.c', '../insight/desktop/custom_command.c', dependencies: deps, c_args: ['-UNDEBUG'])
test('Insight custom diagnostic patterns and profiles', custom_command_diagnostics_test)
custom_command_diagnostics_gui_test = executable('test_insight_custom_command_diagnostics_gui', '../insight/tests/custom_command_diagnostics_gui_test.c', dependencies: test_deps)
test('Insight native saved diagnostic patterns GUI', custom_command_diagnostics_gui_test, timeout: 60, is_parallel: false)

custom_command_quick_gui_test = executable('test_insight_custom_command_quick_gui', '../insight/tests/custom_command_quick_gui_test.c', dependencies: test_deps)
test('Insight native saved command menus and shortcuts GUI', custom_command_quick_gui_test, timeout: 90, is_parallel: false)

custom_command_launch_gui_test = executable('test_insight_custom_command_launch_gui', '../insight/tests/custom_command_launch_gui_test.c', dependencies: test_deps)
test('Insight native command save and completion policies GUI', custom_command_launch_gui_test, timeout: 100, is_parallel: false)

verilog_structure_test = executable('test_insight_verilog_structure', '../insight/tests/verilog_structure_test.c', '../insight/core/structure_select.c', c_args: ['-UNDEBUG'])
test('Insight HDL structural ranges', verilog_structure_test)
verilog_structure_mask_test = executable('test_insight_verilog_structure_mask', '../insight/tests/verilog_structure_mask_test.c', '../insight/core/structure_select.c', '../insight/desktop/source_mask.c', dependencies: glib)
test('Insight HDL masked structural ranges', verilog_structure_mask_test)

verilog_structure_gui_test = executable('test_insight_verilog_structure_gui', '../insight/tests/verilog_structure_gui_test.c', dependencies: test_deps)
test('Insight native HDL structural editing GUI', verilog_structure_gui_test, timeout: 75, is_parallel: false)

verilog_calls_test = executable('test_insight_verilog_calls', '../insight/tests/verilog_calls_test.c',
 '../insight/core/structure_select.c', c_args: ['-UNDEBUG'])
test('Insight HDL lexical calls', verilog_calls_test)
call_scan_test = executable('test_insight_call_scan', '../insight/tests/call_scan_test.c',
 '../insight/desktop/call_scan.c', '../insight/desktop/source_mask.c', '../insight/core/structure_select.c', dependencies: deps)
test('Insight shared masked call collection', call_scan_test)
hdl_calls_gui_test = executable('test_insight_hdl_calls_gui', '../insight/tests/hdl_calls_gui_test.c',
 '../insight/desktop/project_db.c', '../insight/core/index.c',
 include_directories: include_directories('../insight/core'), dependencies: test_deps)
test('Insight native HDL calls tracking and cache GUI', hdl_calls_gui_test, timeout: 110, is_parallel: false)

hdl_call_graph_test = executable('test_insight_hdl_call_graph', '../insight/tests/hdl_call_graph_test.c',
 '../insight/desktop/hdl_calls.c', '../insight/desktop/call_scan.c', '../insight/desktop/source_mask.c',
 '../insight/core/structure_select.c', '../insight/core/index.c', dependencies: deps)
test('Insight HDL call ownership and branches', hdl_call_graph_test)
hdl_call_tree_gui_test = executable('test_insight_hdl_call_tree_gui', '../insight/tests/hdl_call_tree_gui_test.c', dependencies: test_deps)
test('Insight native HDL caller callee trees GUI', hdl_call_tree_gui_test, timeout: 65, is_parallel: false)

rename_name_test = executable('test_insight_rename_name', '../insight/tests/rename_name_test.c', '../insight/core/rename_name.c', c_args: ['-UNDEBUG'])
test('Insight rename identifiers', rename_name_test)
semantic_rename_test = executable('test_insight_semantic_rename', '../insight/tests/semantic_rename_test.c',
 '../insight/desktop/semantic_rename.c', '../insight/desktop/replace_files.c', '../insight/core/rename_name.c',
 '../insight/core/occurrences.c', '../insight/core/document.c', '../insight/desktop/clang_backend.c', '../insight/desktop/clang_calls.cpp', '../insight/desktop/class_report.c',
 '../insight/desktop/source_mask.c', '../insight/core/structure_select.c', '../insight/core/index.c',
 dependencies: deps, c_args: basic_cflags, cpp_args: basic_cflags + (clang_cpp_enabled ? cxx.get_supported_arguments(['-fno-rtti']) : []), include_directories: '..')
test('Insight compiler-bound rename plans', semantic_rename_test, timeout: 120)
semantic_rename_gui_test = executable('test_insight_semantic_rename_gui', '../insight/tests/semantic_rename_gui_test.c', dependencies: test_deps)
test('Insight native semantic rename GUI', semantic_rename_gui_test, timeout: 90, is_parallel: false)

class_mro_test = executable('test_insight_class_mro', '../insight/tests/class_mro_test.c', '../insight/core/class_mro.c', c_args: ['-UNDEBUG'])
test('Insight complete C3 class order', class_mro_test)
if host_machine.system() != 'windows'
 test('Insight C3 CPython oracle', find_program('python3'), args: files('../insight/tests/class_mro_oracle_test.py'), timeout: 45)
endif
class_python_test = executable('test_insight_class_python', '../insight/tests/class_python_test.c',
 '../insight/desktop/class_python.c', '../insight/desktop/class_report.c', '../insight/core/class_mro.c', '../insight/core/structure_select.c',
 link_with: insight_native, c_args: geany_cflags + ['-UNDEBUG'], dependencies: deps + [dep_tagmanager, dep_ctags])
test('Insight static Python class provenance', class_python_test, timeout: 60)
class_cpp_test = executable('test_insight_class_cpp', '../insight/tests/class_cpp_test.c',
 '../insight/desktop/clang_backend.c', '../insight/desktop/clang_calls.cpp', '../insight/desktop/class_report.c',
 '../insight/desktop/source_mask.c', '../insight/core/structure_select.c', '../insight/core/index.c',
 dependencies: deps, c_args: basic_cflags, cpp_args: basic_cflags + (clang_cpp_enabled ? cxx.get_supported_arguments(['-fno-rtti']) : []), include_directories: '..')
test('Insight compiler class provenance', class_cpp_test, timeout: 90)
class_inspector_gui_test = executable('test_insight_class_inspector_gui', '../insight/tests/class_inspector_gui_test.c', dependencies: test_deps)
test('Insight native C++ class inspector GUI', class_inspector_gui_test, timeout: 95, is_parallel: false)
test('Insight native Python class inspector GUI', class_inspector_gui_test, args: ['--python'], timeout: 95, is_parallel: false)

swift_playground_gui_test = executable('test_insight_swift_playground_gui',
 '../insight/tests/swift_playground_gui_test.c', dependencies: test_deps)
test('Insight native Swift Playground GUI', swift_playground_gui_test, timeout: 50, is_parallel: false)

script_playground_gui_test = executable('test_insight_script_playground_gui',
 '../insight/tests/script_playground_gui_test.c', dependencies: test_deps)
test('Insight native Lua and Python Playground GUI', script_playground_gui_test,
 depends: lua_playground, timeout: 45, is_parallel: false)
test('Insight native interactive Playground GUI', script_playground_gui_test,
 args: ['--interaction'], depends: lua_playground, timeout: 45, is_parallel: false)
test('Insight native Playground cells GUI', script_playground_gui_test,
 args: ['--cells'], depends: lua_playground, timeout: 45, is_parallel: false)
test('Insight native Bash editor and stepping GUI', script_playground_gui_test,
 args: ['--bash'], timeout: 45, is_parallel: false)
test('Insight native ash editor and stepping GUI', script_playground_gui_test,
 args: ['--ash'], timeout: 45, is_parallel: false)
test('Insight native Java compiler and debugger GUI', script_playground_gui_test,
 args: ['--java'], timeout: 45, is_parallel: false)

swift_language_gui_test = executable('test_insight_swift_language_gui',
 '../insight/tests/swift_language_gui_test.c', dependencies: test_deps)
test('Insight native SwiftPM SourceKit-LSP GUI', swift_language_gui_test, timeout: 85, is_parallel: false)
test('Insight native SwiftPM refactoring GUI', swift_language_gui_test,
 args: ['--refactoring'], timeout: 85, is_parallel: false)
