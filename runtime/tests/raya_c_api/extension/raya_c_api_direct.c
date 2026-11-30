/*
 * Copyright (c) 2026, Riptide. Please see the AUTHORS file
 * for details. All rights reserved. Use of this source code is governed by a
 * BSD-style license that can be found in the LICENSE file.
 */

/*
 * Calls into the runtime by symbol, not through the _DL table: these resolve
 * against the Raya_* names the runtime exports (linker aliases of its own
 * functions), when the library is loaded.
 */

#include <stdint.h>

#include "raya_api.h"

RAYA_EXPORT Raya_Handle ext_direct_int(int64_t value) {
  return Raya_NewInteger(value);
}

RAYA_EXPORT Raya_Handle ext_direct_string(void) {
  return Raya_NewStringFromCString("Raya_NewStringFromCString");
}
