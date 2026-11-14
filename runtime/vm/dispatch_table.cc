// Copyright (c) 2020, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

#include "vm/dispatch_table.h"

#include "platform/assert.h"
#include "vm/visitor.h"

namespace dart {

const uword* DispatchTable::ArrayOrigin() const {
  return &array_[kOriginElement];
}

// Splart (SP-011, Splorbird).
intptr_t DispatchTable::SplorbirdReplaceEntries(uword old_entry_a,
                                                uword old_entry_b,
                                                uword new_entry) {
  intptr_t n = 0;
  for (intptr_t i = 0; i < length_; i++) {
    if (array_[i] == old_entry_a || array_[i] == old_entry_b) {
      array_[i] = new_entry;
      n++;
    }
  }
  return n;
}

intptr_t DispatchTable::SplorbirdAllocateSlot(uword function,
                                              uword argdesc_or_zero) {
  if (splorbird_slots_used_ >= kSplorbirdSlots) return -1;
  const intptr_t i = splorbird_slots_used_++;
  storage_[2 * i] = function;
  storage_[2 * i + 1] = argdesc_or_zero;
  return i;
}

void DispatchTable::VisitSplorbirdSlots(ObjectPointerVisitor* visitor) {
  for (intptr_t i = 0; i < splorbird_slots_used_; i++) {
    visitor->VisitPointer(reinterpret_cast<ObjectPtr*>(&storage_[2 * i]));
    if (storage_[2 * i + 1] != 0) {
      visitor->VisitPointer(
          reinterpret_cast<ObjectPtr*>(&storage_[2 * i + 1]));
    }
  }
}

}  // namespace dart
