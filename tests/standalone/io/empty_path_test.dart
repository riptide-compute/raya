// Copyright (c) 2025, the Dart project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.
//
// Dart test program for testing empty file pathname parameter.
//
// Raya (#2154): every operation given an empty path must fail with a
// FileSystemException. The checks used to sit inside `try { ...;
// Expect.equals(1, 0); } catch (e) {}`, which also caught the Expect failure,
// so nothing was checked: `Link(p).create('')` succeeded on macOS (an empty
// symlink target) and left a broken link named `test` in the working
// directory. Every non-empty path is now in a temporary directory.

import 'dart:io';

import "package:expect/async_helper.dart";
import "package:expect/expect.dart";

late Directory temp;
late String missing; // Never created.
late String existing; // A file.

Future<void> fails(Future<Object?> Function() f, String what) async {
  await asyncExpectThrows<FileSystemException>(f(), what);
}

void failsSync(Object? Function() f, String what) {
  Expect.throws<FileSystemException>(f, null, what);
}

Future<void> testOpen() async {
  await fails(() => File('').open(), "open('')");
  failsSync(() => File('').openSync(), "openSync('')");
}

Future<void> testExists() async {
  Expect.isFalse(await File('').exists());
  Expect.isFalse(File('').existsSync());
  Expect.isFalse(await Link('').exists());
  Expect.isFalse(Link('').existsSync());
}

Future<void> testCreate() async {
  await fails(() => File('').create(), "create('')");
  failsSync(() => File('').createSync(), "createSync('')");
}

Future<void> testCreateLink() async {
  await fails(() => Link('').create(existing), "Link('').create");
  failsSync(() => Link('').createSync(existing), "Link('').createSync");
  await fails(() => Link(missing).create(''), "Link.create('')");
  Expect.isFalse(Link(missing).existsSync(), "Link.create('') made a link");
  failsSync(() => Link(missing).createSync(''), "Link.createSync('')");
  Expect.isFalse(Link(missing).existsSync(), "Link.createSync('') made a link");
}

// `update` deletes the link and then creates it (documented), so a failed
// update leaves no link; it must never leave one with an empty target.
Future<void> testUpdateLink() async {
  final link = Link('${temp.path}/link')..createSync(existing);
  await fails(() => link.update(''), "Link.update('')");
  Expect.isFalse(link.existsSync(), "Link.update('') left a link");
  link.createSync(existing);
  failsSync(() => link.updateSync(''), "Link.updateSync('')");
  Expect.isFalse(link.existsSync(), "Link.updateSync('') left a link");
}

Future<void> testDelete() async {
  await fails(() => File('').delete(), "delete('')");
  failsSync(() => File('').deleteSync(), "deleteSync('')");
}

Future<void> testDeleteLink() async {
  await fails(() => Link('').delete(), "Link('').delete");
  failsSync(() => Link('').deleteSync(), "Link('').deleteSync");
}

Future<void> testRename() async {
  await fails(() => File('').rename(missing), "File('').rename");
  failsSync(() => File('').renameSync(missing), "File('').renameSync");
  await fails(() => File(existing).rename(''), "rename('')");
  Expect.isTrue(File(existing).existsSync(), "rename('') moved the file");
  failsSync(() => File(existing).renameSync(''), "renameSync('')");
  Expect.isTrue(File(existing).existsSync(), "renameSync('') moved the file");
}

Future<void> testCopy() async {
  await fails(() => File('').copy(missing), "File('').copy");
  failsSync(() => File('').copySync(missing), "File('').copySync");
  await fails(() => File(existing).copy(''), "copy('')");
  failsSync(() => File(existing).copySync(''), "copySync('')");
  Expect.isFalse(File(missing).existsSync());
}

Future<void> testLength() async {
  await fails(() => File('').length(), "length('')");
  failsSync(() => File('').lengthSync(), "lengthSync('')");
}

Future<void> testStat() async {
  final now = DateTime.now();
  // stat reports a missing entity instead of throwing.
  Expect.equals(FileSystemEntityType.notFound, (await File('').stat()).type);
  Expect.equals(FileSystemEntityType.notFound, File('').statSync().type);
  await fails(() => File('').lastAccessed(), "lastAccessed('')");
  failsSync(() => File('').lastAccessedSync(), "lastAccessedSync('')");
  await fails(() => File('').setLastAccessed(now), "setLastAccessed('')");
  failsSync(() => File('').setLastAccessedSync(now), "setLastAccessedSync('')");
  await fails(() => File('').lastModified(), "lastModified('')");
  failsSync(() => File('').lastModifiedSync(), "lastModifiedSync('')");
  await fails(() => File('').setLastModified(now), "setLastModified('')");
  failsSync(() => File('').setLastModifiedSync(now), "setLastModifiedSync('')");
}

Future<void> testResolveSymbolicLinks() async {
  await fails(() => File('').resolveSymbolicLinks(), "resolveSymbolicLinks");
  failsSync(() => File('').resolveSymbolicLinksSync(), "resolveSymbolicLinksSync");
}

Future<void> testType() async {
  Expect.isFalse(await FileSystemEntity.isDirectory(''));
  Expect.isFalse(FileSystemEntity.isDirectorySync(''));
  Expect.equals(FileSystemEntityType.notFound, await FileSystemEntity.type(''));
  Expect.equals(FileSystemEntityType.notFound, FileSystemEntity.typeSync(''));
}

Future<void> testIdentical() async {
  await fails(() => FileSystemEntity.identical('', existing), "identical");
  failsSync(() => FileSystemEntity.identicalSync(existing, ''), "identicalSync");
}

main() async {
  asyncStart();
  temp = Directory.systemTemp.createTempSync('raya_empty_path');
  missing = '${temp.path}/missing';
  existing = '${temp.path}/existing';
  File(existing).writeAsStringSync('x');
  try {
    await testOpen();
    await testExists();
    await testCreate();
    await testCreateLink();
    await testUpdateLink();
    await testDelete();
    await testDeleteLink();
    await testRename();
    await testCopy();
    await testLength();
    await testStat();
    await testResolveSymbolicLinks();
    await testType();
    await testIdentical();
  } finally {
    temp.deleteSync(recursive: true);
  }
  asyncEnd();
}
