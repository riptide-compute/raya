# Vendored third-party packages

Brought into Raya on 2026-11-17 (Raya is off upstream for good). Each was a separate checkout; the commit it was at:

- core: https://dart.googlesource.com/core.git @ be0b1531c445a185d3e93887b8d0355fc766c314
- dart_style: https://dart.googlesource.com/dart_style.git @ 39edc2d946a5d7bd1caf6f1695f366b00f7b873c
- dartdoc: https://dart.googlesource.com/dartdoc.git @ 1d56f263955f329b6701d8f84f069eb0aef353a4
- ecosystem: https://dart.googlesource.com/ecosystem.git @ 848b3bf3b757d2e9ae4d60030eeed5756c87783f
- http: https://dart.googlesource.com/http.git @ 5d94ef52582867e077bf41c3fa20fb8b1d1d834e
- i18n: https://dart.googlesource.com/i18n.git @ d0683bdea253d19a4350f5bc2be9017aba61837f
- leak_tracker: https://dart.googlesource.com/leak_tracker.git @ f5620600a5ce1c44f65ddaa02001e200b096e14c
- native: https://dart.googlesource.com/native.git @ d51c53334486af69435b0b45c4bdfe303a830170
- protobuf: https://dart.googlesource.com/protobuf.git @ 84079e8b8531309e06ba7276b1c28bdca9210ad6
- pub: https://dart.googlesource.com/pub.git @ ec276d10a7fa0f6c6ec005340fb9ad29f3b012d0
- shelf: https://dart.googlesource.com/shelf.git @ 71248e727317930f244c4b4535e9733bcfc66677
- sync_http: https://dart.googlesource.com/sync_http.git @ 6666fff944221891182e1f80bf56569338164d72
- tar: https://dart.googlesource.com/external/github.com/simolus3/tar.git @ 13479f7c2a18f499e840ad470cfcca8c579f6909
- test: https://dart.googlesource.com/test.git @ bd92e633e7f05edc3301865bdc00d1ae181cb1f1
- tools: https://dart.googlesource.com/tools.git @ 7fec8be9af0cd0367d03dbec29b66b3f46565720
- vector_math: https://dart.googlesource.com/external/github.com/google/vector_math.dart.git @ cf3b5db7340d317dd3489e5a35434b408020a852
- web: https://dart.googlesource.com/web.git @ eb8c3fc61a1e35f48f865836c7c7342897d91bcc
- webdriver: https://dart.googlesource.com/external/github.com/google/webdriver.dart.git @ 3a711ebb36871eac997c5d5d2429f7414873dc63
- webkit_inspection_protocol: https://dart.googlesource.com/external/github.com/google/webkit_inspection_protocol.dart.git @ 762115a971d1968bc940454ad1e88d506d8c5640

Removed on 2026-11-17 because nothing in Raya uses them: corpus, fake_async, file_testing, http2,
http_client_conformance_tests, http_profile, leak_tracker, leak_tracker_testing, native_test_helpers,
native_toolchain_c, oauth2, os_detect, process, the test integration packages (regression, spawn_hybrid, wasm),
shelf_test_handler, stream_transform, swift2objc, test_case_selector.

What is left: 64 packages compiled into the Raya SDK (pub, dart_style, args, path, yaml, http, async,
collection, ...) and the test framework Raya's own tests run on (test, test_api, test_core, matcher, checks,
test_reflective_loader and their dependencies). All of them are Raya code now and are converted with it.

Added by Raya (not from upstream; they live here next to the packages they extend):

- native/pkgs/raya_sources (SP-026, `RAYA_PATCHES.md`): the build hook protocol extension for hook-generated
  Raya libraries, used by `hooks_runner`'s sources pass and by hooks that generate Raya code.

dart_style is Raya's private formatter fork (the one fork shared by Raya language features, design D10 of
monorepo `docs/engine/const-functions.md`). Its Raya patches are marked `// Raya (SP-NNN)` and listed in
`RAYA_PATCHES.md`: SP-022 prints the `const` modifier of const functions and getters (tall and short style).
Code meant for stock Dart doesn't use these features, so stock dart_style never sees them (D11).
