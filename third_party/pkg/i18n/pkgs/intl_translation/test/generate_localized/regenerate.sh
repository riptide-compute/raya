#!/bin/sh
# Regenerate the messages Dart files.
dart ../../bin/generate_from_arb.ray \
  --code-map --generated-file-prefix=code_map_ \
  code_map_test.ray app_translation_getfromthelocale.arb
