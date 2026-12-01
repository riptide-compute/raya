## Raya Web Developer Service

The Raya Web Developer Service (DWDS) allows developer tools designed to work
with the native Raya VM to also work with Raya web applications compiled with
DDC, the development JavaScript compiler, and run in Chrome.

At a basic level, DWDS proxies between:

- Developer tools that are written against the
  [Raya VM Service Protocol](../../runtime/vm/service/service.md)
- Execution environments that expose the
  [Chrome DevTools Protocol](https://chromedevtools.github.io/devtools-protocol)
