## Process this file with automake to produce Makefile.in

SUBDIRS = tagmanager

EXTRA_DIST = \
	gb.c \
	plugindata.h \
	documentprivate.h \
	encodingsprivate.h \
	filetypesprivate.h \
	keybindingsprivate.h \
	pluginprivate.h \
	projectprivate.h

AM_CPPFLAGS = \
	-I$(top_srcdir) \
	-I$(top_srcdir)/external/libgit2/include \
	-I$(top_srcdir)/vendor/libvterm/include \
	-I$(top_srcdir)/scintilla/include \
	-I$(top_srcdir)/scintilla/lexilla/include \
	-I$(srcdir)/tagmanager \
	-DGTK \
	-DGEANY_PRIVATE \
	-DG_LOG_DOMAIN=\""Geany"\" \
	@GTK_CFLAGS@ \
	$(MAC_INTEGRATION_CFLAGS)

bin_PROGRAMS = geany geany-insight-askpass geany-insight-ssh-console
lib_LTLIBRARIES = libgeany.la

geany_SOURCES = main.c
geany_LDADD = libgeany.la $(GTK_LIBS) $(CLANG_LIBS) $(INTLLIBS)
geany_LDFLAGS =

if ENABLE_BINRELOC
geany_LDFLAGS += -Wl,-rpath='$$ORIGIN/../lib'
endif

geany_includedir = $(includedir)/geany
geany_include_HEADERS = \
	app.h \
	build.h \
	dialogs.h \
	document.h \
	editor.h \
	encodings.h \
	filetypes.h \
	geany.h \
	gtkcompat.h \
	highlighting.h \
	keybindings.h \
	main.h \
	msgwindow.h \
	navqueue.h \
	plugindata.h \
	pluginextension.h \
	pluginutils.h \
	prefs.h \
	project.h \
	sciwrappers.h \
	search.h \
	spawn.h \
	stash.h \
	support.h \
	symbols.h \
	templates.h \
	toolbar.h \
	ui_utils.h \
	utils.h

libgeany_la_SOURCES = \
	about.c about.h \
	app.h \
	build.c build.h \
	callbacks.c callbacks.h \
	dialogs.c dialogs.h \
	document.c document.h \
	editor.c editor.h \
	encodings.c encodings.h \
	filetypes.c filetypes.h \
	filetypes-shell.inc \
	geanyentryaction.c geanyentryaction.h \
	geanymenubuttonaction.c geanymenubuttonaction.h \
	geanyobject.c geanyobject.h \
	geanywraplabel.c geanywraplabel.h \
	gtkcompat.h \
	highlighting.c highlighting.h \
	highlightingmappings.h \
	keybindings.c keybindings.h \
	keyfile.c keyfile.h \
	log.c log.h \
	libmain.c main.h geany.h \
	msgwindow.c msgwindow.h \
	navqueue.c navqueue.h \
	notebook.c notebook.h \
	pluginextension.c pluginextension.h \
	plugins.c plugins.h \
	pluginutils.c pluginutils.h \
	prefs.c prefs.h \
	printing.c printing.h \
	project.c project.h \
	insight-vivado-project.c insight-vivado-project.h \
	sciwrappers.c sciwrappers.h \
	search.c search.h \
	socket.c socket.h \
	spawn.c spawn.h \
	stash.c stash.h \
	support.h \
	symbols.c symbols.h \
	templates.c templates.h \
	toolbar.c toolbar.h \
	tools.c tools.h \
	sidebar.c sidebar.h \
	ui_utils.c ui_utils.h \
	utils.c utils.h

if ENABLE_BINRELOC
libgeany_la_SOURCES += prefix.c prefix.h
endif

if ENABLE_MAC_INTEGRATION
libgeany_la_SOURCES += osx.c osx.h
endif

libgeany_la_CFLAGS  = $(AM_CPPFLAGS) @LIBGEANY_CFLAGS@
libgeany_la_LDFLAGS = @LIBGEANY_LDFLAGS@

libgeany_la_LIBADD = \
	$(top_builddir)/scintilla/liblexilla.la \
	$(top_builddir)/scintilla/libscintilla.la \
	$(builddir)/tagmanager/libtagmanager.la \
	@GTK_LIBS@ \
	$(CLANG_LIBS) \
	$(PRIVATE_VERSION_LIBS) \
	$(MAC_INTEGRATION_LIBS) \
	$(INTLLIBS)

# tell automake we have a C++ file so it uses the C++ linker we need for Scintilla
nodist_EXTRA_libgeany_la_SOURCES = dummy1.cxx
nodist_EXTRA_geany_SOURCES = dummy2.cxx

CLEANFILES =

if MINGW
# build Geany for Windows (possibly on non-Windows systems -- cross-compile)

AM_CPPFLAGS += \
	-DGEANY_DATADIR=\"data\" \
	-DGEANY_DOCDIR=\"\" \
	-DGEANY_LIBDIR=\"\" \
	-DGEANY_LIBEXECDIR=\"\" \
	-DGEANY_LOCALEDIR=\"\" \
	-DGEANY_PREFIX=\"\"

geany_LDADD += geany_private.res

WINDRES = $(host_alias)-windres

geany_private.res: $(top_srcdir)/geany_private.rc
	$(WINDRES) -i $(top_srcdir)/geany_private.rc --input-format=rc -o $@ -O coff

libgeany_la_SOURCES += win32.c win32.h
libgeany_la_LIBADD  += -lole32 -lwsock32 -lcomdlg32
libgeany_la_LDFLAGS += -mwindows -mms-bitfields -no-undefined
geany_LDFLAGS       += -mwindows -mms-bitfields

CLEANFILES          += geany_private.res

else
# build Geany for all other platforms

AM_CPPFLAGS += \
	-DGEANY_DATADIR=\""$(datadir)"\" \
	-DGEANY_DOCDIR=\""$(docdir)"\" \
	-DGEANY_LIBDIR=\""$(libdir)"\" \
	-DGEANY_LIBEXECDIR=\""$(libexecdir)"\" \
	-DGEANY_LOCALEDIR=\""$(localedir)"\" \
	-DGEANY_PREFIX=\""$(prefix)"\"

libgeany_la_SOURCES += vte.c vte.h

endif

callbacks.c: signallist.i

glade_file=$(top_srcdir)/data/geany.glade

signallist.i: $(glade_file) Makefile
	$(AM_V_GEN)$(top_srcdir)/scripts/gen-signallist.sh $(glade_file) $@

CLEANFILES += signallist.i

# install the run script
if MINGW
dist_pkglibexec_SCRIPTS = geany-run-helper.bat
endif

# Ubuntu ld has a bug so that libtool sees /usr/local/lib as a system path so
# doesn't add RPATH, but ld requires explicit ldconfig there, unlike when
# installing in /usr/lib.  So, workaround this by calling it explicitly when
# installing in /usr/local/lib and libgeany is not found by the linker.
fix-ubuntu-libdir:
	if test "$(DESTDIR)$(libdir)" = /usr/local/lib && \
	   LANG=C ldd "$(DESTDIR)$(bindir)/geany" | grep -q 'libgeany.*not found' \
	; then \
		ldconfig "$(DESTDIR)$(libdir)"; \
	fi

install-exec-hook: fix-ubuntu-libdir

# Integrated Insight workbench and embedded Lua (no plugin needed).
AM_CPPFLAGS += -I$(top_srcdir)/insight/core -I$(top_srcdir)/insight/vendor/lua
libgeany_la_SOURCES += \
	insight-git.c \
	insight-git.h \
	insight-workbench.c \
	insight-playground.c \
	insight-shell.c insight-shell.h \
	insight-java.c insight-java.h insight-java-window.inc \
	insight-shell-breakpoints.inc insight-shell-inspect.inc \
	insight-shell-settings.inc insight-shell-source.inc insight-shell-window.inc \
	insight-shell-state.inc insight-shell-breakpoint-state.inc insight-shell-editor.inc \
	insight-playground.h \
	insight-playground/menu.inc \
	insight-playground/cells.inc \
	insight-playground/cell-picker.inc \
	insight-playground/panel.inc \
	insight-playground/interaction.inc \
	insight-playground/snapshot.inc \
	insight-playground/values.inc \
	insight-swift-language.c \
	insight-swift-language.h \
	insight-swift/calls.inc \
	insight-swift/completion.inc \
	insight-swift/display.inc \
	insight-swift/positions.inc \
	insight-swift/rename-plan.inc \
	insight-swift/rename.inc \
	insight-swift/requests.inc \
	insight-swift/session.inc \
	../insight/desktop/playground_run.c \
	../insight/desktop/playground_run.h \
	../insight/desktop/playground_input.inc \
	../insight/desktop/playground_events.inc \
	../insight/desktop/playground_programs.inc \
	../insight/desktop/shell_program.inc \
	../insight/desktop/java_program.inc \
	../insight/desktop/swift_lsp_transport.c \
	../insight/desktop/swift_lsp_transport.h \
	insight-workbench/workspace/panel-state.inc \
	insight-workbench/source/selection-decoration.inc \
	insight-workbench/workspace/index-events.inc \
	insight-workbench/workspace/database-restore.inc \
	insight-workbench/workspace/scan-events.inc \
	insight-workbench/source/preview-links.inc \
	insight-workbench/workspace/index-publication.inc \
	insight-workbench/workspace/directory-watch.inc \
	insight-workbench/workspace/scan-start.inc \
	insight-workbench/workspace/hdl-color-state.inc \
	insight-workbench/workspace/source-index-job.inc \
	insight-workbench/workspace/scan-worker.inc \
	insight-workbench/workspace/database-save.inc \
	insight-workbench/workspace/directory-observer.inc \
	insight-workbench/symbols/source-lookup.inc \
	insight-workbench/symbols/symbol-list-rows.inc \
	insight-workbench/source/file-preview.inc \
	insight-workbench/symbols/definition-resolution.inc \
	insight-workbench/workspace/workspace-root.inc \
	insight-workbench/symbols/symbol-lists.inc \
	insight-workbench/files/project-file-list.inc \
	insight-workbench/symbols/symbol-query-controls.inc \
	insight-workbench/symbols/symbol-browser-actions.inc \
	insight-workbench/symbols/symbol-query-jobs.inc \
	insight-workbench/files/file-actions.inc \
	insight-workbench/relations/relation-query-jobs.inc \
	insight-workbench/search/reference-search-results.inc \
	insight-workbench/search/reference-search-jobs.inc \
	insight-workbench/relations/relation-search-context.inc \
	insight-workbench/files/file-browser-menu.inc \
	insight-workbench/relations/relation-rows.inc \
	insight-workbench/hdl/hdl-results.inc \
	insight-workbench/hdl/hdl-instance-tree.inc \
	insight-workbench/hdl/hdl-analysis.inc \
	insight-workbench/relations/semantic-call-tree.inc \
	insight-workbench/relations/relation-results.inc \
	insight-workbench/relations/source-context.inc \
	insight-workbench/relations/relation-history-state.inc \
	insight-workbench/relations/relation-follow.inc \
	insight-workbench/search/usage-controls.inc \
	insight-workbench/hdl/hdl-color-controller.inc \
	insight-workbench/relations/relation-navigation.inc \
	insight-workbench/relations/usage-browser-panel.inc \
	insight-workbench/relations/relation-view-controls.inc \
	insight-workbench/relations/relation-node-actions.inc \
	insight-workbench/relations/relation-history-actions.inc \
	insight-workbench/symbols/symbol-navigation.inc \
	insight-workbench/files/folder-tree-state.inc \
	insight-workbench/symbols/local-symbol-panel.inc \
	insight-workbench/symbols/symbol-panel.inc \
	insight-workbench/symbols/symbol-menu.inc \
	insight-workbench/symbols/symbol-location.inc \
	insight-workbench/files/folder-model.inc \
	insight-workbench/files/grouped-list-actions.inc \
	insight-workbench/files/grouped-list-state.inc \
	insight-workbench/files/folder-panel.inc \
	insight-workbench/files/folder-commands.inc \
	insight-workbench/files/folder-tree-update.inc \
	insight-workbench/files/grouped-panels.inc \
	insight-workbench/bookmarks/bookmark-list-rows.inc \
	insight-workbench/bookmarks/bookmark-sync.inc \
	insight-workbench/bookmarks/note-storage.inc \
	insight-workbench/files/file-type-panel.inc \
	insight-workbench/files/grouped-panel-controls.inc \
	insight-workbench/bookmarks/bookmark-list.inc \
	insight-workbench/bookmarks/bookmark-actions.inc \
	insight-workbench/bookmarks/bookmark-preferences.inc \
	insight-workbench/source/definition-preview.inc \
	insight-workbench/waveforms/dependency-tree.inc \
	insight-workbench/waveforms/source-actions.inc \
	insight-workbench/waveforms/wave-navigation.inc \
	insight-workbench/extensions/native-extensions.inc \
	insight-workbench/workspace/membership-and-syntax.inc \
	insight-workbench/panels/tool-menus.inc \
	insight-workbench/panels/docking-and-palette.inc \
	insight-workbench/panels/layout-slots.inc \
	insight-workbench/panels/layout-files.inc \
	insight-workbench/symbols/symbol-info.inc \
	insight-workbench/symbols/selection-stack.inc \
	insight-workbench/workspace/git-and-project.inc \
	insight-workbench/search/search-controls.inc \
	insight-workbench/search/search-and-toolbar.inc \
	insight-workbench/panels/workbench-lifecycle.inc \
	insight-debuggers/editor-controls.inc \
	insight-debuggers/scripts/session.inc \
	insight-debuggers/scripts/watch-graph.inc \
	insight-debuggers/scripts/execution-results.inc \
	insight-debuggers/scripts/breakpoint-storage.inc \
	insight-debuggers/scripts/source-and-plain-points.inc \
	insight-debuggers/scripts/python-transport.inc \
	insight-debuggers/scripts/execution-controls.inc \
	insight-debuggers/scripts/breakpoint-controls.inc \
	insight-debuggers/scripts/source-inspection.inc \
	insight-debuggers/scripts/observer-history.inc \
	insight-debuggers/scripts/observer-editor.inc \
	insight-debuggers/scripts/window.inc \
	insight-debuggers/gdb-profile-catch-model.inc \
	insight-debuggers/gdb-profile-debug-model.inc \
	insight-debuggers/gdb-profile-debug-ui.inc \
	insight-debuggers/gdb-profile-location-state.inc \
	insight-debuggers/gdb-profile-locations-model.inc \
	insight-debuggers/gdb-profile-locations-snapshot.inc \
	insight-debuggers/gdb-profile-locations-storage.inc \
	insight-debuggers/gdb-profile-model.inc \
	insight-debuggers/gdb-profile-ui.inc \
	insight-debuggers/gdb-remote-state.inc \
	insight-debuggers/gdb-remote-model.inc \
	insight-debuggers/gdb-remote-process.inc \
	insight-debuggers/gdb-remote-server.inc \
	insight-debuggers/gdb-attach-interrupt.inc \
	insight-debuggers/gdb-attach-model.inc \
	insight-debuggers/gdb-attach-ui.inc \
	insight-debuggers/gdb-remote-connection.inc \
	insight-debuggers/gdb-remote-ui.inc \
	insight-debuggers/gdb-session.inc \
	insight-debuggers/gdb-session/state.inc \
	insight-debuggers/gdb-watches.inc \
	insight-debuggers/gdb-context.inc \
	insight-debuggers/gdb-context-navigation.inc \
	insight-debuggers/gdb-thread-policy.inc \
	insight-debuggers/gdb-backtraces.inc \
	insight-debuggers/gdb-source-markers.inc \
	insight-debuggers/gdb-arguments-model.inc \
	insight-debuggers/gdb-exit-model.inc \
	insight-debuggers/gdb-lifecycle.inc \
	insight-debuggers/gdb-catchpoints-model.inc \
	insight-debuggers/gdb-catchpoints-ui.inc \
	insight-debuggers/gdb-breakpoints.inc \
	insight-debuggers/gdb-actions.inc \
	insight-debuggers/gdb-values-model.inc \
	insight-debuggers/gdb-values-ui.inc \
	insight-debuggers/gdb-memory-model.inc \
	insight-debuggers/gdb-memory-ui.inc \
	insight-debuggers/gdb-disassembly-model.inc \
	insight-debuggers/gdb-disassembly-ui.inc \
	insight-debuggers/disassembly/annotations.inc \
	insight-debuggers/disassembly/follow-ui.inc \
	insight-debuggers/disassembly/instruction-model.inc \
	insight-debuggers/disassembly/instruction-ui.inc \
	insight-debuggers/disassembly/source-model.inc \
	insight-debuggers/disassembly/source-ui.inc \
	insight-debuggers/disassembly/instruction-menu.inc \
	insight-debuggers/disassembly/opcode-ui.inc \
	insight-debuggers/disassembly/navigation-model.inc \
	insight-debuggers/disassembly/navigation-ui.inc \
	insight-debuggers/disassembly/name-list-tools.inc \
	insight-debuggers/disassembly/names-ui.inc \
	insight-debuggers/disassembly/pipeline.inc \
	insight-debuggers/disassembly/resolve.inc \
	insight-debuggers/disassembly/registers-ui.inc \
	insight-debuggers/disassembly/register-filter-model.inc \
	insight-debuggers/disassembly/register-tools.inc \
	insight-debuggers/disassembly/register-export-model.inc \
	insight-debuggers/disassembly/rules.inc \
	insight-debuggers/disassembly/state.inc \
	insight-debuggers/disassembly/symbols.inc \
	insight-debuggers/disassembly/views.inc \
	insight-debuggers/gdb-data-actions.inc \
	insight-debuggers/gdb-window.inc \
	insight-python-debug.c \
	insight-python-debug.h \
	insight-waveforms.c \
	insight-waveforms.h \
	insight-waveforms/dialogs/setup-dialogs.inc \
	insight-waveforms/capture/vcd-parser.inc \
	insight-waveforms/capture/wave-tracks.inc \
	insight-waveforms/capture/wave-instruments.inc \
	insight-waveforms/capture/wave-drawing.inc \
	insight-waveforms/capture/wave-controls.inc \
	insight-waveforms/capture/wave-signal-map.inc \
	insight-waveforms/capture/wave-session.inc \
	insight-waveforms/capture/wave-loading.inc \
	insight-waveforms/runtime/simulation-state.inc \
	insight-waveforms/harness/harness-memory.inc \
	insight-waveforms/harness/harness-buses.inc \
	insight-waveforms/harness/harness-models.inc \
	insight-waveforms/harness/harness-instruments.inc \
	insight-waveforms/harness/harness-raster.inc \
	insight-waveforms/harness/harness-generator.inc \
	insight-waveforms/port-setup/port-source.inc \
	insight-waveforms/port-setup/port-bindings.inc \
	insight-waveforms/port-setup/port-browser.inc \
	insight-waveforms/port-setup/device-catalog.inc \
	insight-waveforms/port-setup/device-port-fields.inc \
	insight-waveforms/port-setup/device-form.inc \
	insight-waveforms/port-setup/device-wizard.inc \
	insight-waveforms/port-setup/testbench-preview.inc \
	insight-waveforms/port-setup/recipe-actions.inc \
	insight-waveforms/port-setup/replacement-offers.inc \
	insight-waveforms/port-setup/port-setup.inc \
	insight-waveforms/debugger/source-breakpoints.inc \
	insight-waveforms/capture/capture-pinch.inc \
	insight-waveforms/capture/capture-view.inc \
	insight-waveforms/devices/raster-view.inc \
	insight-waveforms/devices/memory-display.inc \
	insight-waveforms/devices/memory-calculator.inc \
	insight-waveforms/devices/memory-search.inc \
	insight-waveforms/memory-values.h \
	insight-waveforms/runtime/process-io.inc \
	insight-waveforms/runtime/simulation-worker.inc \
	insight-waveforms/runtime/live-output-records.inc \
	insight-waveforms/debugger/signal-snapshots.inc \
	insight-waveforms/debugger/signal-stop-rules.inc \
	insight-waveforms/runtime/console-events.inc \
	insight-waveforms/devices/lua-terminal.inc \
	insight-waveforms/devices/live-inputs.inc \
	insight-waveforms/debugger/breakpoint-actions.inc \
	insight-waveforms/debugger/frame-actions.inc \
	insight-waveforms/debugger/signal-history.inc \
	insight-waveforms/debugger/signal-stop-panel.inc \
	insight-waveforms/debugger/signal-tables.inc \
	insight-waveforms/capture/simulation-preview.inc \
	insight-waveforms/runtime/observer-lifecycle.inc \
	insight-waveforms/debugger/simulation-window.inc \
	insight-waveforms/debugger/session-launch.inc \
	insight-project-membership.h \
	insight-virtual-list.c \
	insight-virtual-list.h \
	insight-symbol-view.c \
	insight-symbol-view.h \
	insight-directory.c \
	insight-directory.h \
	../insight/desktop/directory_compare.c \
	../insight/desktop/directory_compare.h \
	insight-diff/layout.inc \
	insight-diff/symbol-context.inc \
	insight-diff/symbol-navigation.inc \
	insight-diff/symbol-mouse.inc \
	insight-diff/symbol-browser.inc \
	insight-diff/symbol-changes.inc \
	insight-diff/state.inc \
	insight-diff/history.inc \
	insight-diff/navigation.inc \
	insight-diff/search.inc \
	insight-diff/editing.inc \
	insight-diff/rendering.inc \
	insight-diff/lifecycle.inc \
	insight-diff/blocks.inc \
	insight-diff/comparison.inc \
	insight-diff/window-tools.inc \
	insight-diff/window.inc \
	insight-diff/review.inc \
	insight-diff.c insight-hex.c insight-hex.h insight-stream.c insight-stream.h insight-stream-ui.c insight-stream-ui.h insight-history-ui.h \
	insight-diff.h insight-compare-ui.h \
	insight-template-fields.c \
	insight-template-fields.h \
	insight-relation-tree.c \
	insight-disk-browser.c \
	insight-disk-browser.h \
	insight-list-style.c \
	insight-list-style.h \
	insight-relation-tree.h \
	insight-text-print.c \
	insight-text-print.h \
	insight-list-tools.c \
	insight-list-tools.h \
	insight-source-routes.c insight-source-routes.h ../insight/core/control_flow.c ../insight/core/control_flow.h ../insight/desktop/call_paths.c ../insight/desktop/call_paths.h \
	insight-relation-graph.c \
	insight-relation-graph.h \
	insight-help.c insight-panel-help.inc \
	insight-search-links.c insight-search-links.h ../insight/desktop/source_link_anchor.c ../insight/desktop/source_link_anchor.h \
	insight-scroll-links.c insight-scroll-links.h \
	insight-incremental-search.c insight-incremental-search.h \
	insight-browser-mode.c insight-browser-mode.h \
	insight-navigation.c insight-navigation.h \
	insight-command-list.c insight-command-list.h \
	insight-diff-symbols.c insight-diff-syntax.c insight-diff-syntax.h \
	insight-ai-profiles.c insight-ai-profiles.h \
	insight-web-search.c insight-web-search.h \
	../insight/desktop/web_search.c ../insight/desktop/web_search.h \
	insight-word-highlights.c insight-word-highlights.h \
	insight-selection-search.c insight-selection-search.h \
	insight-typing.c insight-typing.h \
	insight-recording.c insight-recording.h \
	insight-backups.c insight-backups.h \
	insight-git-history.c insight-git-history.h \
	insight-snapshot-compare.c insight-snapshot-compare.h \
	insight-replace-files.c insight-replace-files.h \
	insight-editor-ai.c insight-editor-ai.h \
	insight-ai-drafts.c insight-ai-drafts.h insight-ai-draft-manager.c insight-ai-apply.c insight-ai-relations.c \
	insight-ai-relation-links.c insight-ai-relation-links.h \
	insight-project-git.c insight-project-git.h \
	insight-ai-changes.c insight-ai-changes.h insight-ai-change-git.c insight-ai-change-git.h insight-version-store.c insight-version-store.h insight-version-query.c insight-version-worktree.c insight-version-history.c insight-version-diff.c insight-version-patch.c insight-ai-editor-popup.c \
	insight-ai-project.c insight-ai-project.h insight-ai-practice.inc insight-ai-workspace.c insight-ai-workspace.h \
	insight-source-variants.c insight-source-variants.h insight-source-variant-chooser.inc insight-source-variant-git.c insight-source-variant-git.h \
	insight-ai-actions.c insight-ai-actions.h insight-ai-source-graph.c insight-ai-work-report.c \
	insight-experiments.c insight-experiments.h insight-experiments-window.inc \
	insight-experiment-git.c insight-experiment-git.h insight-experiment-run.c insight-experiment-run.h \
	insight-experiment-audit.c insight-experiment-audit-page.inc insight-experiment-check-diff.inc \
	insight-experiment-transfer.c insight-experiment-transfer.h insight-experiment-transfer-data.h \
	insight-experiment-transfer-disk.c insight-experiment-transfer-store.c insight-experiment-merge-plan.c \
	insight-project-git-transfer.inc \
	insight-ai-experiment.c insight-ai-experiment.h insight-ai-experiment-apply.c insight-ai-experiment-launch.inc insight-ai-response.inc insight-ai-request-worker.inc \
	insight-ai-rollback.c insight-ai-rollback.h insight-experiment-regression.c \
	insight-experiment-graph.c insight-experiment-graph.h insight-experiment-graph-data.h \
	insight-experiment-graph-snapshot.c insight-experiment-graph-index.c insight-experiment-graph-impact.c \
	insight-experiment-advanced.h insight-experiment-preview.c insight-experiment-patch.c insight-experiment-debug.c \
	insight-experiment-environment.c insight-experiment-environment.h insight-ai-variants.c \
	insight-ai-automatic.h insight-ai-automatic.c insight-ai-automatic-trials.inc insight-ai-automatic-run.c insight-ai-automatic-report.c \
	insight-ai-automatic-recipe.c insight-ai-automatic-bisect.c insight-ai-automatic-history.c \
	insight-ai-investigation.h insight-ai-investigation-ui.c insight-ai-investigation-run.c insight-ai-investigation-patch.c \
	insight-ai-assurance.h insight-ai-assurance.c insight-ai-assurance-browser.c insight-ai-assurance-pin.c insight-ai-e2e-report.c insight-ai-e2e-report.h insight-ai-e2e-timeline.inc insight-ai-e2e-compare.inc \
	insight-ai-automatic-checkpoint-ui.inc insight-ai-automatic-console.inc insight-ai-automatic-record.inc insight-ai-automatic-ui.inc insight-ai-project-recipe.inc insight-ai-automatic-compare.inc insight-ai-automatic-cases.inc insight-ai-automatic-compose.inc insight-ai-automatic-live.inc insight-ai-automatic-control.c \
	insight-ai-automatic-model.c insight-ai-automatic-model.h insight-ai-language-debug.c insight-ai-debug-sources.c insight-ai-browser-recipe.c insight-ai-language-launch.inc insight-ai-language-debug.h \
	insight-ai-work-report-history.inc insight-ai-work-report-diff.inc insight-ai-work-report-files.inc insight-ai-work-report-journal.inc insight-ai-work-report-export.inc \
	insight-ai-diagnostics.c insight-ai-profile-batch.inc insight-ai-profile-settings.inc insight-ai-profile-routing.inc insight-ai-dialog.inc insight-ai-discover.inc insight-ai-profile-wizard.inc insight-ai-model-setup.inc insight-ai-profile-manager.inc insight-ai-home.inc insight-ai-share.inc insight-ai-send.inc \
	insight-ai.c insight-ai.h insight-ai-launch-search.inc insight-ai-search-repeat.inc insight-ai-search.c insight-ai-search.h insight-ai-search-results.c insight-ai-search-results.h \
	insight-html-export.c insight-html-export.h \
	insight-custom-commands.c insight-custom-commands.h \
	insight-project-report.c insight-project-report.h \
	insight-revisions.c insight-revisions.h \
	insight-symbol-edit.c insight-symbol-edit.h \
	insight-buffer-transfer.c insight-buffer-transfer.h \
	insight-renumber-ranges.c insight-renumber-ranges.h \
	insight-paste.c insight-paste.h \
	insight-completion.c insight-completion.h \
	insight-languages.c \
	insight-formatting.c \
	insight-formatting.h \
	insight-i18n.c \
	insight-i18n.h \
	insight-languages.h \
	insight-help.h \
	insight-window-list.c \
	insight-window-list.h \
	../insight/core/restore_lines.c ../insight/core/restore_lines.h \
	../insight/core/diff.c \
	../insight/core/repeat_typing.c ../insight/core/repeat_typing.h \
	../insight/core/delimiter_navigation.c \
	../insight/core/delimiter_navigation.h \
	../insight/core/structure_select.c \
	../insight/core/structure_select.h \
	../insight/core/relation_graph_layout.h \
	../insight/core/diff.h \
	insight-workbench.h \
	insight-index.c \
	insight-scopes.c \
	insight-index.h \
	../insight/core/context.c \
	../insight/core/context.h \
	../insight/core/document.c \
	../insight/core/document.h \
	../insight/core/index.c \
	../insight/core/index.h \
	../insight/core/occurrences.c \
	../insight/core/occurrences.h \
	../insight/core/runtime.c \
	../insight/core/runtime.h \
	../insight/desktop/index_cache.c \
	../insight/desktop/index_cache.h \
	../insight/desktop/completion_settings.c ../insight/desktop/completion_settings.h \
	../insight/desktop/completion_preferences.c ../insight/desktop/completion_preferences.h \
	../insight/desktop/calculate.c ../insight/desktop/calculate.h \
	../insight/desktop/text_boundary.c ../insight/desktop/text_boundary.h \
	../insight/desktop/line_insert.c ../insight/desktop/line_insert.h \
	../insight/desktop/paragraph.c ../insight/desktop/paragraph.h \
	../insight/desktop/renumber.c ../insight/desktop/renumber.h \
	../insight/desktop/git_history.c ../insight/desktop/git_history.h \
	../insight/desktop/backup_store.c ../insight/desktop/backup_store.h \
	../insight/desktop/ai_client.c ../insight/desktop/ai_client.h \
	../insight/desktop/ai_source_plan.c ../insight/desktop/ai_source_plan.h \
	../insight/desktop/ai_edit_session.c ../insight/desktop/ai_edit_session.h \
	../insight/desktop/replace_files.c ../insight/desktop/replace_files.h \
	../insight/desktop/html_export.c ../insight/desktop/html_export.h \
	../insight/desktop/project_report.c ../insight/desktop/project_report.h \
	../insight/desktop/project_db.c ../insight/desktop/project_db.h \
	../insight/desktop/symbol_edit.c ../insight/desktop/symbol_edit.h \
	../insight/desktop/text_transfer.c ../insight/desktop/text_transfer.h \
	../insight/desktop/intelligent_paste.c \
	../insight/desktop/intelligent_paste.h \
	../insight/desktop/filetype_pairs.c \
	../insight/desktop/filetype_pairs.h \
	../insight/desktop/filetype_editing.c \
	../insight/desktop/filetype_editing.h \
	../insight/desktop/filetype_options.c \
	../insight/desktop/filetype_options.h \
	../insight/desktop/git_project.c \
	../insight/desktop/git_project.h \
	../insight/desktop/folder_tree.c \
	../insight/desktop/folder_tree.h \
	../insight/desktop/folder_layout.c \
	../insight/desktop/folder_layout.h \
	../insight/desktop/directory_operation.c \
	../insight/desktop/directory_operation.h \
	../insight/desktop/disk_operation.c \
	../insight/desktop/disk_operation.h \
	../insight/desktop/custom_command.c ../insight/desktop/custom_command.h \
	../insight/desktop/project_files.c \
	../insight/desktop/project_files.h \
	../insight/desktop/master_list.c \
	../insight/desktop/master_list.h \
	../insight/desktop/master_sync.c \
	../insight/desktop/master_sync.h \
	../insight/desktop/context_search.c \
	../insight/desktop/context_search.h \
	../insight/desktop/notebook_store.c \
	../insight/desktop/notebook_store.h \
	../insight/desktop/snippet.c \
	../insight/desktop/snippet.h \
	../insight/desktop/workspace_watch.c \
	../insight/desktop/workspace_watch.h \
	../insight/desktop/source_mask.c \
	../insight/desktop/source_mask.h \
	../insight/desktop/type_resolve.c \
	../insight/desktop/type_resolve.h \
	../insight/desktop/relation_query.c \
	../insight/desktop/relation_query.h \
	../insight/desktop/layout_state.c \
	../insight/desktop/layout_state.h \
	../insight/desktop/lookup_filter.c \
	../insight/desktop/lookup_filter.h \
	../insight/desktop/extensions.c \
	../insight/desktop/extensions.h \
	$(insight_lua_sources)

insight_lua_sources = \
	../insight/vendor/lua/lapi.c \
	../insight/vendor/lua/lapi.h \
	../insight/vendor/lua/lauxlib.c \
	../insight/vendor/lua/lauxlib.h \
	../insight/vendor/lua/lbaselib.c \
	../insight/vendor/lua/lcode.c \
	../insight/vendor/lua/lcode.h \
	../insight/vendor/lua/lctype.c \
	../insight/vendor/lua/lctype.h \
	../insight/vendor/lua/ldebug.c \
	../insight/vendor/lua/ldebug.h \
	../insight/vendor/lua/ldo.c \
	../insight/vendor/lua/ldo.h \
	../insight/vendor/lua/ldump.c \
	../insight/vendor/lua/lfunc.c \
	../insight/vendor/lua/lfunc.h \
	../insight/vendor/lua/lgc.c \
	../insight/vendor/lua/lgc.h \
	../insight/vendor/lua/ljumptab.h \
	../insight/vendor/lua/llex.c \
	../insight/vendor/lua/llex.h \
	../insight/vendor/lua/llimits.h \
	../insight/vendor/lua/lmathlib.c \
	../insight/vendor/lua/lmem.c \
	../insight/vendor/lua/lmem.h \
	../insight/vendor/lua/lobject.c \
	../insight/vendor/lua/lobject.h \
	../insight/vendor/lua/lopcodes.c \
	../insight/vendor/lua/lopcodes.h \
	../insight/vendor/lua/lopnames.h \
	../insight/vendor/lua/lparser.c \
	../insight/vendor/lua/lparser.h \
	../insight/vendor/lua/lprefix.h \
	../insight/vendor/lua/lstate.c \
	../insight/vendor/lua/lstate.h \
	../insight/vendor/lua/lstring.c \
	../insight/vendor/lua/lstring.h \
	../insight/vendor/lua/lstrlib.c \
	../insight/vendor/lua/ltable.c \
	../insight/vendor/lua/ltable.h \
	../insight/vendor/lua/ltablib.c \
	../insight/vendor/lua/ltests.c \
	../insight/vendor/lua/ltests.h \
	../insight/vendor/lua/ltm.c \
	../insight/vendor/lua/ltm.h \
	../insight/vendor/lua/lua.h \
	../insight/vendor/lua/luaconf.h \
	../insight/vendor/lua/lualib.h \
	../insight/vendor/lua/lundump.c \
	../insight/vendor/lua/lundump.h \
	../insight/vendor/lua/lutf8lib.c \
	../insight/vendor/lua/lvm.c \
	../insight/vendor/lua/lvm.h \
	../insight/vendor/lua/lzio.c \
	../insight/vendor/lua/lzio.h
libgeany_la_LIBADD += -lm

# EN: Install the separate interpreter using the same Lua core as the editor.
# RU: Устанавливает отдельный интерпретатор с тем же ядром Lua, что в редакторе.
insighttooldir = $(pkgdatadir)/insight/tools
insighttool_PROGRAMS = geany-insight-lua-playground
geany_insight_lua_playground_SOURCES = ../insight/tools/lua_playground.c $(insight_lua_sources) \
	../insight/vendor/lua/lcorolib.c ../insight/vendor/lua/ldblib.c ../insight/vendor/lua/liolib.c \
	../insight/vendor/lua/linit.c ../insight/vendor/lua/loadlib.c ../insight/vendor/lua/loslib.c
geany_insight_lua_playground_CPPFLAGS = $(AM_CPPFLAGS) $(LUA_PLAYGROUND_CPPFLAGS)
geany_insight_lua_playground_LDADD = $(GTK_LIBS) $(INTLLIBS) $(LUA_PLAYGROUND_LIBS) -lm

libgeany_la_SOURCES += insight-themes.c insight-themes.h

# Keep the Autotools runtime complete, matching Meson's Insight sources.
libgeany_la_SOURCES += \
 insight-overview.c insight-overview.h \
 insight-remote.c insight-remote.h \
 insight-remote/connection.inc insight-remote/roots.inc insight-remote/scp.inc insight-remote/uploads.inc insight-remote/transport.inc insight-remote/actions.inc \
 insight-remote/profile.inc insight-remote/interface.inc insight-remote/transfer-results.inc \
 insight-ssh-setup.c insight-ssh-setup.h \
 insight-ssh-setup/process.inc insight-ssh-setup/jobs.inc insight-ssh-setup/keys.inc insight-ssh-setup/command.inc insight-ssh-setup/pages.inc insight-ssh-setup/lifecycle.inc \
 ../insight/desktop/file_patterns.c ../insight/desktop/file_patterns.h \
 ../insight/desktop/keyword_search.c ../insight/desktop/keyword_search.h \
 ../insight/desktop/search_state.c ../insight/desktop/search_state.h \
 ../insight/desktop/remote_io.c ../insight/desktop/remote_io.h \
 ../insight/desktop/remote_credentials.c ../insight/desktop/remote_credentials.h \
 ../insight/desktop/ssh_auth.c ../insight/desktop/ssh_auth.h \
 ../insight/desktop/ssh_setup.c ../insight/desktop/ssh_setup.h \
 ../insight/desktop/glib_compat.h

geany_insight_askpass_SOURCES = insight-askpass.c ../insight/desktop/remote_credentials.c ../insight/desktop/remote_credentials.h ../insight/desktop/ssh_auth.c ../insight/desktop/ssh_auth.h
geany_insight_askpass_LDADD = $(GTK_LIBS) $(INTLLIBS)
geany_insight_askpass_LDFLAGS =
if MINGW
geany_insight_askpass_LDFLAGS += -mwindows -mms-bitfields
endif

libgeany_la_SOURCES += insight-outlining.c insight-outlining.h

libgeany_la_SOURCES += insight-appearance.c insight-appearance.h
libgeany_la_SOURCES += insight-tree-expand.c insight-tree-expand.h

libgeany_la_SOURCES += insight-reload.c insight-reload.h

libgeany_la_SOURCES += insight-ai-ui.h insight-ai-console.c insight-ai-console.h insight-terminal-ui.c insight-terminal-ui.h insight-terminal.c insight-terminal.h insight-serial.c insight-serial.h \
	../vendor/libvterm/src/encoding.c \
	../vendor/libvterm/src/keyboard.c \
	../vendor/libvterm/src/mouse.c \
	../vendor/libvterm/src/parser.c \
	../vendor/libvterm/src/pen.c \
	../vendor/libvterm/src/screen.c \
	../vendor/libvterm/src/state.c \
	../vendor/libvterm/src/unicode.c \
	../vendor/libvterm/src/vterm.c

libgeany_la_SOURCES += ../insight/desktop/window_motion.c ../insight/desktop/window_motion.h

libgeany_la_SOURCES += insight-side-tabs.c insight-side-tabs.h

libgeany_la_SOURCES += ../insight/desktop/clang_backend.c ../insight/desktop/clang_backend.h

libgeany_la_SOURCES += insight-clang.c insight-clang.h

libgeany_la_SOURCES += ../insight/desktop/clang_calls.cpp ../insight/desktop/clang_calls.h

# LLVM/Clang uses its own RTTI; do not change Scintilla target flags.
libgeany_la_CXXFLAGS = $(AM_CXXFLAGS) -fno-rtti

# SDK-linked Autotools builds still need the compiler's builtin headers at the
# same application data path used by the semantic frontend. Respect DESTDIR.
install-exec-hook: install-clang-resources
install-clang-resources:
	if test -n "$(CLANG_RESOURCE_LIBDIR)"; then \
	  "$(CLANG_RESOURCE_PYTHON)" "$(top_srcdir)/insight/tools/bundle_clang.py" --sdk-lib "$(CLANG_RESOURCE_LIBDIR)" --resources-only --resource-destination "$(DESTDIR)$(pkgdatadir)/insight/clang"; \
	fi
.PHONY: install-clang-resources

# A provider/SDK change alters library dependencies even when objects are current.
# Reconfigure must relink both targets without cleaning the expensive compiler SDK.
libgeany.la geany$(EXEEXT): Makefile

libgeany_la_SOURCES += ../insight/desktop/slang_completion.c ../insight/desktop/slang_completion.h

libgeany_la_SOURCES += ../insight/desktop/include_language.c ../insight/desktop/include_language.h

geany_insight_ssh_console_SOURCES = insight-ssh-console.c
geany_insight_ssh_console_LDADD = $(GTK_LIBS) $(INTLLIBS)

libgeany_la_SOURCES += insight-paste/state.inc insight-paste/insert.inc insight-paste/preferences.inc insight-paste/lines.inc insight-paste/tools-word.inc insight-paste/tools-characters.inc insight-paste/tools-clipboard.inc insight-paste/tools-files.inc insight-paste/tools-calculate.inc insight-paste/tools-paragraph.inc insight-paste/tools-line-insert.inc insight-paste/tools-renumber.inc insight-paste/tools-menu.inc

libgeany_la_SOURCES += insight-custom-commands/files.inc ../insight/desktop/custom-command/bulk.inc

libgeany_la_SOURCES += insight-custom-commands/selection.inc ../insight/desktop/custom-command/selection.inc

libgeany_la_SOURCES += insight-custom-commands/output-target.inc insight-custom-commands/output-io.inc insight-custom-commands/output-review.inc

libgeany_la_SOURCES += ../insight/desktop/custom-command/profiles.inc ../insight/desktop/custom-command/links.inc

libgeany_la_SOURCES += insight-custom-commands/profiles.inc insight-custom-commands/diagnostics.inc

libgeany_la_SOURCES += insight-custom-commands/shortcuts.inc insight-custom-commands/quick-actions.inc insight-custom-commands/quick-menu.inc

libgeany_la_SOURCES += insight-custom-commands/window.inc

libgeany_la_SOURCES += insight-custom-commands/run.inc insight-custom-commands/save-files.inc insight-custom-commands/launch-options.inc insight-custom-commands/completion.inc

libgeany_la_SOURCES += ../insight/core/structure_legacy.inc ../insight/core/structure-verilog/tokens.inc ../insight/core/structure-verilog/ranges.inc
libgeany_la_SOURCES += insight-workbench/symbols/hdl-edit.inc insight-workbench/symbols/symbol-edit.inc insight-workbench/panels/hdl-info.inc

libgeany_la_SOURCES += ../insight/desktop/call_scan.c ../insight/desktop/call_scan.h ../insight/core/structure-verilog/call-tokens.inc ../insight/core/structure-verilog/calls.inc

libgeany_la_SOURCES += ../insight/desktop/hdl_calls.c ../insight/desktop/hdl_calls.h ../insight/desktop/hdl-calls/index.inc ../insight/desktop/hdl-calls/branches.inc
libgeany_la_SOURCES += insight-workbench/workspace/hdl-call-rows.inc insight-workbench/relations/hdl-call-tree.inc
libgeany_la_SOURCES += insight-relation-tree/branches.inc insight-relation-tree/calls.inc insight-relation-graph/snapshot.inc

libgeany_la_SOURCES += insight-rename.c insight-rename.h insight-rename/capture.inc insight-rename/review.inc insight-rename/jobs.inc insight-rename/apply.inc insight-rename/window.inc
libgeany_la_SOURCES += ../insight/desktop/semantic_rename.c ../insight/desktop/semantic_rename.h ../insight/desktop/semantic-rename/bindings.inc ../insight/desktop/semantic-rename/prepare.inc
libgeany_la_SOURCES += ../insight/core/rename_name.c ../insight/core/rename_name.h ../insight/desktop/clang-cpp/parse.inc ../insight/desktop/clang-cpp/rename.inc \
	../insight/desktop/clang-cpp/tag-type.inc ../insight/desktop/clang-cpp/type-visits.inc

libgeany_la_SOURCES += insight-class-inspector.c insight-class-inspector.h insight-class-inspector/sources.inc insight-class-inspector/jobs.inc insight-class-inspector/review.inc insight-class-inspector/window.inc \
	insight-class-inspector/project-definitions.inc
libgeany_la_SOURCES += ../insight/desktop/class_report.c ../insight/desktop/class_report.h ../insight/desktop/class_python.c ../insight/desktop/class_python.h ../insight/core/class_mro.c ../insight/core/class_mro.h
libgeany_la_SOURCES += ../insight/desktop/class-python/declarations.inc ../insight/desktop/class-python/bases.inc ../insight/desktop/class-python/members.inc ../insight/desktop/class-python/report.inc ../insight/desktop/clang-cpp/class-inspector.inc ../insight/desktop/clang-cpp/class-methods.inc \
	../insight/desktop/clang-cpp/class-data-members.inc
