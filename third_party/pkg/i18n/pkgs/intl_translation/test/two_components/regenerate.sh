#!/bin/sh

# Regenerate the messages Dart files.
dart ../../bin/generate_from_arb.ray --generated-file-prefix=component_ \
  component.ray component_translation_fr.arb

dart ../../bin/generate_from_arb.ray --generated-file-prefix=app_ \
  main_app_test.ray app_translation_getfromthelocale.arb
