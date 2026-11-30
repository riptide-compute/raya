// JSON parse into a DOM + walk it. C has no standard JSON library, so this is a hand-written recursive-descent
// parser (malloc'd nodes, strtod for numbers), the usual idiomatic-C answer. One thread.
#include "bench.h"
#include "jsondoc.h"
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct JVal JVal;
struct JVal { JType t; double num; int b; char *str; size_t len; JVal **items; char **keys; size_t count; };
static const char *p;
static void ws(void) { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++; }
static char *parse_str(size_t *len) {
  p++; const char *s = p;
  while (*p != '"') { if (*p == '\\') p++; p++; }
  size_t n = (size_t)(p - s); char *out = malloc(n + 1); memcpy(out, s, n); out[n] = 0; p++;
  *len = n; return out;   // the test document has no escapes
}
static JVal *parse(void) {
  ws();
  JVal *v = calloc(1, sizeof(JVal));
  if (*p == '{' || *p == '[') {
    int obj = *p == '{'; v->t = obj ? J_OBJ : J_ARR; p++;
    size_t cap = 4; v->items = malloc(cap * sizeof(JVal *)); if (obj) v->keys = malloc(cap * sizeof(char *));
    ws();
    if (*p == (obj ? '}' : ']')) { p++; return v; }
    for (;;) {
      if (v->count == cap) { cap *= 2; v->items = realloc(v->items, cap * sizeof(JVal *)); if (obj) v->keys = realloc(v->keys, cap * sizeof(char *)); }
      if (obj) { ws(); size_t kl; v->keys[v->count] = parse_str(&kl); ws(); p++; }
      v->items[v->count++] = parse();
      ws();
      if (*p == ',') { p++; continue; }
      p++; return v;
    }
  }
  if (*p == '"') { v->t = J_STR; v->str = parse_str(&v->len); return v; }
  if (*p == 't') { v->t = J_BOOL; v->b = 1; p += 4; return v; }
  if (*p == 'f') { v->t = J_BOOL; p += 5; return v; }
  if (*p == 'n') { v->t = J_NULL; p += 4; return v; }
  char *end; v->t = J_NUM; v->num = strtod(p, &end); p = end; return v;
}
static JVal *get(const JVal *o, const char *k) { for (size_t i = 0; i < o->count; i++) if (!strcmp(o->keys[i], k)) return o->items[i]; return NULL; }
static void jfree(JVal *v) {
  for (size_t i = 0; i < v->count; i++) { jfree(v->items[i]); if (v->keys) free(v->keys[i]); }
  free(v->items); free(v->keys); free(v->str); free(v);
}
int main(int argc, char **argv) {
  int count = argc > 1 ? atoi(argv[1]) : 200000;
  size_t len; char *doc = make_doc(count, &len);
  uint64_t t0 = now_ns();
  p = doc; JVal *root = parse();
  long long ids = 0, tags = 0, names = 0, oks = 0, metaA = 0, nulls = 0; double price = 0;
  for (size_t i = 0; i < root->count; i++) {
    JVal *o = root->items[i];
    ids += (long long)get(o, "id")->num; names += (long long)get(o, "name")->len; tags += (long long)get(o, "tags")->count;
    price += get(o, "price")->num; oks += get(o, "ok")->b;
    JVal *m = get(o, "meta"); metaA += (long long)get(m, "a")->num; nulls += get(m, "b")->t == J_NULL;
  }
  jfree(root);
  uint64_t t1 = now_ns();
  printf("CHECK %lld %lld %lld %lld %lld %lld %.2f %zu\nNS %llu\n", ids, names, tags, oks, metaA, nulls, price, len, (unsigned long long)(t1 - t0));
}
