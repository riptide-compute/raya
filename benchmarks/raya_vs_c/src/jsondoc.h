// The JSON document every version parses (built in memory, not timed):
// [{"id":i,"name":"item<i>","tags":["t<i%7>","t<i%11>"],"price":i*0.25,"ok":<i%3==0>,"meta":{"a":i%100,"b":null}}, ...]
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *make_doc(int count, size_t *len) {
  size_t cap = (size_t)count * 140 + 16, n = 0;
  char *s = (char *)malloc(cap);
  s[n++] = '[';
  for (int i = 0; i < count; i++) {
    if (i) s[n++] = ',';
    n += (size_t)snprintf(s + n, cap - n,
        "{\"id\":%d,\"name\":\"item%d\",\"tags\":[\"t%d\",\"t%d\"],\"price\":%.2f,\"ok\":%s,\"meta\":{\"a\":%d,\"b\":null}}",
        i, i, i % 7, i % 11, i * 0.25, i % 3 == 0 ? "true" : "false", i % 100);
  }
  s[n++] = ']'; s[n] = 0; *len = n;
  return s;
}
