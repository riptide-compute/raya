// Copyright (c) 2026, SplitClub. Splart (SP-004): `data class` (#1065).
//
// A `data class` with a primary constructor gets `==`, `hashCode`, `toString`
// and `copyWith`, unless the class declares them itself. Phase 1 desugars at
// the token level, before the declaration is parsed, so the front end and the
// analyzer see the same ordinary class (the analyzer offers the synthesized
// members in completion like any other member). Synthesized tokens get
// offsets past the end of the file, unique per data class (the front end
// looks members up by name and offset, so they must not collide with real
// tokens or with another data class's members); a diagnostic inside a
// synthesized member therefore points at the end of the file.
//
// Shapes not supported in phase 1 (named primary constructors, a primary
// constructor parameter that isn't a `final` field, no primary constructor)
// leave the token stream untouched, so `data` is reported as a syntax error.
//
// copyWith: every parameter is `Object?` and defaults to a private sentinel,
// so leaving a parameter out keeps the field and an explicit `null` clears a
// nullable field. The value is cast to the field's declared type, so a wrong
// type fails at run time, not at compile time (phase 2: typed parameters).

import '../scanner/scanner.dart' show scanString;
import '../scanner/token.dart'
    show BeginToken, Keyword, Token, TokenIsAExtension, TokenType;

/// One field declared by the primary constructor.
class _ScField {
  final String name;
  final String? type; // null when inferred
  final bool named;
  _ScField(this.name, this.type, this.named);
}

bool _isLess(Token t) => t.type == TokenType.LT;

int _angleDelta(Token t) {
  switch (t.lexeme) {
    case '<':
      return 1;
    case '>':
      return -1;
    case '>>':
      return -2;
    case '>>>':
      return -3;
    default:
      return 0;
  }
}

/// Desugars the `data class` that starts at [dataToken] (lexeme `data`,
/// followed by `class`). Returns false, changing nothing, when the
/// declaration has a shape phase 1 doesn't support.
bool desugarScDataClass(Token dataToken) {
  Token classToken = dataToken.next!;
  if (!classToken.isA(Keyword.CLASS)) return false;
  Token nameToken = classToken.next!;
  if (!nameToken.isIdentifier) return false;
  String className = nameToken.lexeme;

  // Type parameters: collect the names.
  Token t = nameToken.next!;
  List<String> typeParams = <String>[];
  if (_isLess(t)) {
    int depth = 0;
    bool expectName = true;
    while (true) {
      int d = _angleDelta(t);
      if (d != 0) {
        depth += d;
        if (d > 0 && depth == 1) expectName = true;
        t = t.next!;
        if (depth <= 0) break;
        continue;
      }
      if (t.isEof) return false;
      if (depth == 1) {
        if (expectName && t.isIdentifier) {
          typeParams.add(t.lexeme);
          expectName = false;
        } else if (t.type == TokenType.COMMA) {
          expectName = true;
        }
      }
      if (t is BeginToken && t.endGroup != null) {
        t = t.endGroup!.next!;
      } else {
        t = t.next!;
      }
    }
  }
  // Named primary constructors aren't supported in phase 1.
  if (t.type != TokenType.OPEN_PAREN) return false;
  BeginToken open = t as BeginToken;
  Token? close = open.endGroup;
  if (close == null) return false;

  List<_ScField>? fields = _parseFields(open, close);
  if (fields == null) return false;

  // Find the body: `;` or `{ ... }` after the header.
  Token u = close.next!;
  while (!u.isEof &&
      u.type != TokenType.SEMICOLON &&
      u.type != TokenType.OPEN_CURLY_BRACKET) {
    if (u is BeginToken && u.endGroup != null && u.type != TokenType.LT) {
      u = u.endGroup!;
    }
    u = u.next!;
  }
  if (u.isEof) return false;

  Set<String> declared = <String>{};
  if (u.type == TokenType.OPEN_CURLY_BRACKET) {
    Token? end = (u as BeginToken).endGroup;
    if (end == null) return false;
    _collectDeclared(u, end, declared);
  }

  Token eof = u;
  while (!eof.isEof) {
    eof = eof.next!;
  }

  String typeArgs = typeParams.isEmpty ? '' : '<${typeParams.join(', ')}>';
  String source = _generate(className, typeArgs, fields, declared);
  if (source.isEmpty) {
    _remove(dataToken);
    return true;
  }

  if (u.type == TokenType.SEMICOLON) {
    Token? first = _scan('{ $source }', eof);
    if (first == null) return false;
    Token last = _last(first);
    _remove(dataToken);
    Token before = u.previous!;
    Token after = u.next!;
    before.setNext(first);
    last.setNext(after);
  } else {
    Token end = (u as BeginToken).endGroup!;
    Token? first = _scan(source, eof);
    if (first == null) return false;
    Token last = _last(first);
    _remove(dataToken);
    Token before = end.previous!;
    before.setNext(first);
    last.setNext(end);
  }
  return true;
}

void _remove(Token token) {
  Token before = token.previous!;
  before.setNext(token.next!);
}

Token _last(Token first) {
  Token t = first;
  while (!t.next!.isEof) {
    t = t.next!;
  }
  return t;
}

/// The next free synthetic offset past the end of each token stream.
final Expando<int> _nextOffset = new Expando<int>('sc_data_class');

/// Scans [source] and places its tokens past [eof]. Null if it doesn't scan
/// cleanly.
Token? _scan(String source, Token eof) {
  var result = scanString(source);
  if (result.hasErrors) return null;
  Token? first = result.tokens;
  if (first.isEof) return null;
  int base = _nextOffset[eof] ?? eof.offset + 1;
  for (Token t = first; !t.isEof; t = t.next!) {
    t.offset = base + t.offset;
  }
  _nextOffset[eof] = base + source.length + 1;
  return first;
}

/// The fields of the primary constructor between [open] and [close], or null
/// when a parameter isn't a `final` field.
List<_ScField>? _parseFields(BeginToken open, Token close) {
  List<_ScField> fields = <_ScField>[];
  List<Token> current = <Token>[];
  bool named = false;
  bool ok = true;

  void flush() {
    if (current.isEmpty) return;
    _ScField? f = _parseOne(current, named);
    if (f == null) ok = false;
    else fields.add(f);
    current = <Token>[];
  }

  int angle = 0;
  Token t = open.next!;
  while (t != close && !t.isEof) {
    if ((t.type == TokenType.OPEN_CURLY_BRACKET ||
            t.type == TokenType.OPEN_SQUARE_BRACKET) &&
        angle == 0 &&
        current.isEmpty) {
      // `{` / `[` opening the named / optional section.
      named = t.type == TokenType.OPEN_CURLY_BRACKET;
      t = t.next!;
      continue;
    }
    if ((t.type == TokenType.CLOSE_CURLY_BRACKET ||
            t.type == TokenType.CLOSE_SQUARE_BRACKET) &&
        angle == 0) {
      flush();
      t = t.next!;
      continue;
    }
    if (t.type == TokenType.COMMA && angle == 0) {
      flush();
      t = t.next!;
      continue;
    }
    angle += _angleDelta(t);
    if (angle < 0) angle = 0;
    if (t is BeginToken &&
        t.endGroup != null &&
        t.type != TokenType.LT &&
        t.endGroup != close) {
      // A nested group (default value, function type): keep it whole.
      Token end = t.endGroup!;
      for (Token g = t; ; g = g.next!) {
        current.add(g);
        if (g == end) break;
      }
      t = end.next!;
      continue;
    }
    current.add(t);
    t = t.next!;
  }
  flush();
  return ok ? fields : null;
}

_ScField? _parseOne(List<Token> tokens, bool named) {
  int i = 0;
  // Metadata on the parameter.
  while (i < tokens.length && tokens[i].type == TokenType.AT) {
    i += 2; // `@` name
    while (i < tokens.length && tokens[i].type == TokenType.PERIOD) {
      i += 2;
    }
    if (i < tokens.length && tokens[i].type == TokenType.OPEN_PAREN) {
      Token end = (tokens[i] as BeginToken).endGroup!;
      while (i < tokens.length && tokens[i] != end) {
        i++;
      }
      i++;
    }
  }
  while (i < tokens.length &&
      (tokens[i].lexeme == 'required' || tokens[i].lexeme == 'covariant')) {
    i++;
  }
  if (i >= tokens.length || !tokens[i].isA(Keyword.FINAL)) return null;
  i++;
  // Up to `=` / `:` (default value).
  int end = tokens.length;
  for (int j = i; j < tokens.length; j++) {
    if (tokens[j].type == TokenType.EQ || tokens[j].type == TokenType.COLON) {
      end = j;
      break;
    }
  }
  if (end - 1 < i) return null;
  Token nameToken = tokens[end - 1];
  if (!nameToken.isIdentifier) return null;
  String? type;
  if (end - 1 > i) {
    type = tokens.sublist(i, end - 1).map((t) => t.lexeme).join(' ');
  }
  return _ScField(nameToken.lexeme, type, named);
}

/// Members the class body already declares (so they aren't synthesized).
void _collectDeclared(Token open, Token close, Set<String> declared) {
  Token t = open.next!;
  while (t != close && !t.isEof) {
    if (t.lexeme == 'operator' && t.next!.type == TokenType.EQ_EQ) {
      declared.add('==');
    } else if (t.lexeme == 'get' && t.next!.lexeme == 'hashCode') {
      declared.add('hashCode');
    } else if (t.lexeme == 'toString' &&
        t.next!.type == TokenType.OPEN_PAREN) {
      declared.add('toString');
    } else if (t.lexeme == 'copyWith' &&
        t.next!.type == TokenType.OPEN_PAREN) {
      declared.add('copyWith');
    }
    if (t is BeginToken && t.endGroup != null && t.type != TokenType.LT) {
      // Skip member bodies and parameter lists.
      t = t.endGroup!;
    }
    t = t.next!;
  }
}

String _generate(
  String name,
  String typeArgs,
  List<_ScField> fields,
  Set<String> declared,
) {
  StringBuffer out = new StringBuffer();
  const String absent = '_scDataAbsent';
  String self = '$name$typeArgs';
  if (!declared.contains('copyWith') && fields.isNotEmpty) {
    out.write('static const Object $absent = const Object(); ');
  }
  if (!declared.contains('==')) {
    out.write('@override bool operator ==(Object other) => '
        'identical(this, other) || (other is $self && '
        'other.runtimeType == runtimeType');
    for (_ScField f in fields) {
      out.write(' && other.${f.name} == this.${f.name}');
    }
    out.write('); ');
  }
  if (!declared.contains('hashCode')) {
    String hash;
    List<String> parts = <String>['runtimeType']
      ..addAll(fields.map((f) => 'this.${f.name}'));
    if (parts.length == 1) {
      hash = 'runtimeType.hashCode';
    } else if (parts.length <= 20) {
      hash = 'Object.hash(${parts.join(', ')})';
    } else {
      hash = 'Object.hashAll([${parts.join(', ')}])';
    }
    out.write('@override int get hashCode => $hash; ');
  }
  if (!declared.contains('toString')) {
    String body = fields
        .map((f) => '${f.name}: \${this.${f.name}}')
        .join(', ');
    out.write("@override String toString() => '$name($body)'; ");
  }
  if (!declared.contains('copyWith')) {
    if (fields.isEmpty) {
      out.write('$self copyWith() => $self(); ');
    } else {
      String params = fields
          .map((f) => 'Object? ${f.name} = $absent')
          .join(', ');
      List<String> positional = <String>[];
      List<String> named = <String>[];
      for (_ScField f in fields) {
        String cast = f.type == null ? '' : ' as ${f.type}';
        String value =
            'identical(${f.name}, $absent) ? this.${f.name} : ${f.name}$cast';
        if (f.named) {
          named.add('${f.name}: $value');
        } else {
          positional.add(value);
        }
      }
      String args = (positional + named).join(', ');
      out.write('$self copyWith({$params}) => $self($args); ');
    }
  }
  return out.toString();
}
