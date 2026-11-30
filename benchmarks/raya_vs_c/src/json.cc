// JSON parse into a DOM + walk it, idiomatic C++20: std::variant DOM, std::string / std::vector /
// std::unordered_map, std::from_chars. No third-party library (none installed; no downloads). One thread.
#include <charconv>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>
#include "bench.h"
#include "jsondoc.h"
struct Value;
using Array = std::vector<Value>;
using Object = std::unordered_map<std::string, Value>;
struct Value { std::variant<std::nullptr_t, bool, double, std::string, std::unique_ptr<Array>, std::unique_ptr<Object>> v; };
struct Parser {
  std::string_view s; size_t i = 0;
  void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\t' || s[i] == '\r')) i++; }
  std::string str() { size_t b = ++i; while (s[i] != '"') { if (s[i] == '\\') i++; i++; } return std::string(s.substr(b, i++ - b)); }
  Value parse() {
    ws();
    switch (s[i]) {
      case '{': {
        auto o = std::make_unique<Object>(); i++; ws();
        if (s[i] == '}') { i++; return {std::move(o)}; }
        for (;;) { ws(); auto k = str(); ws(); i++; o->emplace(std::move(k), parse()); ws(); if (s[i++] == '}') break; }
        return {std::move(o)};
      }
      case '[': {
        auto a = std::make_unique<Array>(); i++; ws();
        if (s[i] == ']') { i++; return {std::move(a)}; }
        for (;;) { a->push_back(parse()); ws(); if (s[i++] == ']') break; }
        return {std::move(a)};
      }
      case '"': return {str()};
      case 't': i += 4; return {true};
      case 'f': i += 5; return {false};
      case 'n': i += 4; return {nullptr};
      default: { double d; auto r = std::from_chars(s.data() + i, s.data() + s.size(), d); i = r.ptr - s.data(); return {d}; }
    }
  }
};
int main(int argc, char **argv) {
  int count = argc > 1 ? std::atoi(argv[1]) : 200000;
  size_t len; char *doc = make_doc(count, &len);
  auto t0 = now_ns();
  long long ids = 0, tags = 0, names = 0, oks = 0, metaA = 0, nulls = 0; double price = 0;
  {
    Parser ps{std::string_view(doc, len)};
    Value root = ps.parse();
    for (const Value &e : *std::get<std::unique_ptr<Array>>(root.v)) {
      const Object &o = *std::get<std::unique_ptr<Object>>(e.v);
      ids += (long long)std::get<double>(o.at("id").v);
      names += (long long)std::get<std::string>(o.at("name").v).size();
      tags += (long long)std::get<std::unique_ptr<Array>>(o.at("tags").v)->size();
      price += std::get<double>(o.at("price").v);
      oks += std::get<bool>(o.at("ok").v);
      const Object &m = *std::get<std::unique_ptr<Object>>(o.at("meta").v);
      metaA += (long long)std::get<double>(m.at("a").v);
      nulls += std::holds_alternative<std::nullptr_t>(m.at("b").v);
    }
  }  // DOM freed inside the timed region, like the C version
  auto t1 = now_ns();
  std::printf("CHECK %lld %lld %lld %lld %lld %lld %.2f %zu\nNS %llu\n", ids, names, tags, oks, metaA, nulls, price, len, (unsigned long long)(t1 - t0));
}
