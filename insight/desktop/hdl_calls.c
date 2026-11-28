/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Share HDL call ownership, qualification and branch resolution between saved indexes and live graph snapshots.
 * RU: Объединяет владельцев, квалификацию и разрешение HDL-веток для сохраняемых индексов и живых снимков графа. */
#include "hdl_calls.h"
#include "call_scan.h"
#include "../core/structure_select.h"
#include <string.h>
#include "hdl-calls/index.inc"
#include "hdl-calls/branches.inc"
