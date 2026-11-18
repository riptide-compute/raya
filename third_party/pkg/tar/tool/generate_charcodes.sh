echo -e "@internal\nimport 'package:meta/meta.ray';\n" > lib/src/charcodes.ray
raya run charcode 'ustarxgASLK=\x20\x0a\d' >> lib/src/charcodes.ray
