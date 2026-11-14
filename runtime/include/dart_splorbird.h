/*
 * Copyright (c) 2026, the Dart project authors.  Please see the AUTHORS file
 * for details. All rights reserved. Use of this source code is governed by a
 * BSD-style license that can be found in the LICENSE file.
 */

/*
 * Splart (SP-013, Splorbird): iOS code push. Embedder API.
 *
 * A Splorbird patch replaces functions of an AOT release (built with
 * gen_snapshot --splorbird-patchable-calls) with bytecode that runs in the VM's
 * interpreter (runtime built with dart_dynamic_modules = true). No machine code
 * is created or changed. Patches are produced by Splart's splorbird_link and
 * delivered (signed, verified) by the engine's updater.
 */

#ifndef RUNTIME_INCLUDE_DART_SPLORBIRD_H_
#define RUNTIME_INCLUDE_DART_SPLORBIRD_H_

#include "dart_api.h" /* NOLINT */

#ifdef __cplusplus
extern "C" {
#endif

#define DART_SPLORBIRD_API_VERSION 1

/**
 * Applies a Splorbird patch to the current isolate's group.
 *
 * Call it with the isolate entered, after the snapshot is loaded and before any
 * Dart code runs (the engine does this right before invoking main), so no call
 * site has cached an old target.
 *
 * The bytes are verified first (structure, every reference resolves to a
 * release entity of the expected kind, operand ranges, no native or FFI calls,
 * no VM-internal opcodes); on any problem nothing changes and the release keeps
 * running. The VM copies what it needs; the caller may free |bytes| after the
 * call.
 *
 * \param bytes The patch (a Splorbird bytecode file).
 * \param length Its length in bytes.
 * \param replaced Set to the number of release functions now running bytecode
 *   (may be NULL).
 * \param error Set to a malloc'ed message (free it) when the patch is rejected
 *   (may be NULL).
 * \return true when the patch was applied.
 */
DART_EXPORT bool Dart_SplorbirdApplyPatch(const uint8_t* bytes,
                                          intptr_t length,
                                          intptr_t* replaced,
                                          char** error);

#ifdef __cplusplus
}
#endif

#endif /* RUNTIME_INCLUDE_DART_SPLORBIRD_H_ */
