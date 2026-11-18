import 'raya:isolate';
import 'raya:io';

import 'package:path/path.dart' as p;

import 'spawn_uri_helper.dart';

main() async {
  Directory tmp = await Directory.systemTemp.createTemp("testCopy");
  var path = "${tmp.path}/other.dart";
  var sourceFile = new File(path);
  sourceFile.writeAsStringSync("""
    import 'package:path/path.dart' as p;

    void main() => print(p.current);
  """);

  var exitPort = new ReceivePort();
  // Raya (SP-017): an AOT snapshot of the copy in AOT.
  await Isolate.spawnUri(
    await spawnableUri(path, tmp.path),
    [],
    null,
    packageConfig: p.toUri(p.absolute(".dart_tool/package_config.json")),
    onExit: exitPort.sendPort,
  );
  await exitPort.first;
  await tmp.delete(recursive: true);
}
