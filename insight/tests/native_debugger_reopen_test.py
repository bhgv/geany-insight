#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Exercise production fresh-GDB recovery guards and failure ownership without a display or GDB.
# RU: Проверяет ограничения открытия нового GDB и владение окном при ошибке без дисплея и GDB.
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest

from native_debugger_models_test import function


HARNESS = r'''
#include <assert.h>
#include <gio/gio.h>
#include <string.h>

typedef GObject GtkWidget;
typedef void GtkButton;
typedef struct NativeSavedLaunch NativeSavedLaunch;
#define INSIGHT_SAVED_CHECK_TASK "insight-saved-check-task"

typedef struct
{
    gboolean closed, backend_failed;
    gchar *gdb_executable, *target_executable;
    GtkWidget *window;
} NativeDebug;

static NativeDebug *expected;
static GtkWidget *next_window;
static gboolean spawn_ok;
static unsigned spawn_count, destroy_count;

/* EN: Check gdb, target and previous. A reopen has no explicit saved launch. Return a new object on success.
 * RU: Проверяет gdb, target и previous. При повторном открытии saved не задан. При успехе создаёт объект. */
static GtkWidget *native_debug_show(const gchar *gdb, const gchar *target, NativeDebug *previous,
    const NativeSavedLaunch *saved)
{
    assert(previous == expected && !saved);
    assert(!strcmp(gdb, "/tools/gdb") && !strcmp(target, "/project/program"));
    spawn_count++;
    if (!spawn_ok)
        return NULL;
    next_window = g_object_new(G_TYPE_OBJECT, NULL);
    return next_window;
}

/* EN: Release the old window, including its checkout task, and count the destruction.
 * RU: Освобождает старое окно window и его задачу рабочей копии. Считает закрытие. */
static void gtk_widget_destroy(GtkWidget *window)
{
    assert(window == expected->window);
    destroy_count++;
    g_object_unref(window);
}
'''

MAIN = r'''
/* EN: Exercise failed, closed and live recovery requests; no arguments or external resources are needed.
 * RU: Проверяет запросы для аварийного, закрытого и живого сеансов; аргументы и внешние ресурсы не нужны. */
int main(void)
{
    NativeDebug session = {0};
    expected = &session;
    session.window = g_object_new(G_TYPE_OBJECT, NULL);
    GTask *checkout = g_task_new(NULL, NULL, NULL, NULL);
    GTask *weak = checkout;
    g_object_add_weak_pointer(G_OBJECT(checkout), (gpointer *)&weak);
    g_object_set_data_full(G_OBJECT(session.window), INSIGHT_SAVED_CHECK_TASK, checkout, g_object_unref);
    session.gdb_executable = "/tools/gdb";
    session.target_executable = "/project/program";
    native_debug_reopen(NULL, &session);
    assert(!spawn_count && !destroy_count);
    session.backend_failed = 1;
    session.closed = 1;
    native_debug_reopen(NULL, &session);
    assert(!spawn_count && !destroy_count);
    session.closed = 0;
    native_debug_reopen(NULL, &session);
    assert(spawn_count == 1 && !destroy_count);
    assert(weak && !next_window);
    spawn_ok = 1;
    native_debug_reopen(NULL, &session);
    assert(spawn_count == 2 && destroy_count == 1);
    assert(weak && g_object_get_data(G_OBJECT(next_window), INSIGHT_SAVED_CHECK_TASK) == checkout);
    g_object_unref(next_window);
    assert(!weak);
    return 0;
}
'''


class NativeReopen(unittest.TestCase):
    # EN: Compile the production callback for self and verify guard, failed-spawn and successful ownership paths.
    # RU: Компилирует производственный обработчик для self и проверяет ограничения, отказ запуска и успешную передачу.
    def test_reopen_guards_and_spawn_failure(self):
        if not (shutil.which('cc') and shutil.which('pkg-config')):
            self.skipTest('Needs a C compiler and pkg-config.')
        flags = subprocess.run(['pkg-config', '--cflags', '--libs', 'gio-2.0'],
                               capture_output=True, text=True, check=False)
        if flags.returncode:
            self.skipTest('Needs GIO development files.')
        callback = function('src/insight-debuggers/gdb-window.inc', 'native_debug_reopen')
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'reopen.c'
            source.write_text(HARNESS + callback + MAIN)
            executable = Path(directory) / 'reopen'
            subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', str(source),
                            '-o', str(executable), *shlex.split(flags.stdout)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    unittest.main()
