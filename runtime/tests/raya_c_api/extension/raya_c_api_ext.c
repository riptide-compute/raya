/*
 * Copyright (c) 2026, Riptide. Please see the AUTHORS file
 * for details. All rights reserved. Use of this source code is governed by a
 * BSD-style license that can be found in the LICENSE file.
 */

/*
 * A native extension written against the SDK's include/ folder only (the
 * raya_*.h headers and raya_api_dl.c): dynamically linked calls through
 * Raya_InitializeApiDL. raya_c_api_ext_test.ray loads it; run.sh builds it.
 */

#include <stdint.h>

#include "raya_api_dl.h"
#include "raya_version.h"

/* RAYA_API_DL_MINOR_VERSION when Raya_InitializeApiDL accepted the runtime's
 * table, -1 when it did not. */
RAYA_EXPORT intptr_t ext_init(void* data) {
  if (Raya_InitializeApiDL(data) != 0) {
    return -1;
  }
  return RAYA_API_DL_MINOR_VERSION;
}

/* Posts 42, then a string, to a Raya port (any thread may do this). */
RAYA_EXPORT bool ext_post(Raya_Port_DL port) {
  Raya_CObject message;
  message.type = Raya_CObject_kInt32;
  message.value.as_int32 = 42;
  if (!Raya_PostCObject_DL(port, &message)) {
    return false;
  }
  message.type = Raya_CObject_kString;
  message.value.as_string = "Raya_PostCObject_DL";
  return Raya_PostCObject_DL(port, &message);
}

/* A SendPort for a native port id: a handle made by the runtime. */
RAYA_EXPORT Raya_Handle ext_send_port(Raya_Port_DL port) {
  return Raya_NewSendPort_DL(port);
}

/* Hands the object back; errors propagate. */
RAYA_EXPORT Raya_Handle ext_echo(Raya_Handle object) {
  if (Raya_IsError_DL(object)) {
    Raya_PropagateError_DL(object);
  }
  return object;
}

RAYA_EXPORT bool ext_is_null(Raya_Handle object) {
  return Raya_IsNull_DL(object);
}

/* A native port: its handler takes [SendPort reply, int n] and posts n + 1
 * to reply, on the runtime's native port thread. */
static void OnMessage(Raya_Port_DL port, Raya_CObject* message) {
  (void)port;
  if (message->type != Raya_CObject_kArray ||
      message->value.as_array.length != 2) {
    return;
  }
  Raya_CObject* reply = message->value.as_array.values[0];
  Raya_CObject* n = message->value.as_array.values[1];
  if (reply->type != Raya_CObject_kSendPort) {
    return;
  }
  int64_t value = n->type == Raya_CObject_kInt32   ? n->value.as_int32
                  : n->type == Raya_CObject_kInt64 ? n->value.as_int64
                                                   : -1;
  Raya_PostInteger_DL(reply->value.as_send_port.id, value + 1);
}

RAYA_EXPORT Raya_Port_DL ext_open_port(void) {
  return Raya_NewNativePort_DL("raya_c_api_ext", OnMessage, false);
}

RAYA_EXPORT bool ext_close_port(Raya_Port_DL port) {
  return Raya_CloseNativePort_DL(port);
}
