/*
 * Copyright (c) 2026, Riptide. Please see the AUTHORS file
 * for details. All rights reserved. Use of this source code is governed by a
 * BSD-style license that can be found in the LICENSE file.
 */

/*
 * A native library written against the Raya C API only: raya_api_dl.h, the
 * Raya_* names and nothing else. check.sh compiles it as C and as C++.
 *
 * From Raya:
 *   initRaya(NativeApi.initializeApiDLData);
 *   sendAnswer(receivePort.sendPort.nativePort);
 */

#include <stdint.h>

#include "raya_api_dl.h"
#include "raya_version.h"

RAYA_EXPORT intptr_t initRaya(void* data) {
  if (Raya_InitializeApiDL(data) != 0) {
    return -1; /* the runtime's RAYA_API_DL_MAJOR_VERSION differs */
  }
  return RAYA_API_DL_MINOR_VERSION;
}

RAYA_EXPORT bool sendAnswer(Raya_Port_DL port) {
  Raya_CObject message;
  message.type = Raya_CObject_kInt32;
  message.value.as_int32 = 42;
  return Raya_PostCObject_DL(port, &message);
}

static void OnMessage(Raya_Port_DL port, Raya_CObject* message) {
  if (message->type == Raya_CObject_kString) {
    Raya_PostInteger_DL(port, 1);
  }
}

RAYA_EXPORT Raya_Port_DL openPort(void) {
  return Raya_NewNativePort_DL("raya_api_dl_test", OnMessage, false);
}

RAYA_EXPORT bool closePort(Raya_Port_DL port) {
  return Raya_CloseNativePort_DL(port);
}

/* Only valid on a Raya thread, inside a scope. */
RAYA_EXPORT Raya_Handle checkHandle(Raya_Handle handle) {
  if (Raya_IsError_DL(handle)) {
    Raya_PropagateError_DL(handle);
  }
  return Raya_IsNull_DL(handle) ? Raya_Null_DL() : handle;
}
