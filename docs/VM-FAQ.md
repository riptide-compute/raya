# Frequently asked questions about the Raya VM

## Inlining of Raya methods by the JIT and AOT compilers

1. What are the conditions and requirements for a method to be inlined?

    First, the compiler needs to work out that a particular call in the caller leads to a particular callee.
    For static methods and constructors this is always the case. For instance methods it depends on the class
    hierarchy, whether the method is overridden, and whether the compiler can determine (or speculate on) the
    actual type of the receiver. A method is less likely to be inlined if the call site is polymorphic (can
    call several different methods).

    Once it knows the target of the call, the compiler uses a heuristic to decide whether to inline it. The
    heuristic is based on the size of the caller and the callee, the number of call sites in the callee, loop
    nesting in the caller and more. `@pragma("vm:prefer-inline")` on the callee bypasses the heuristic and
    tells the compiler to inline the method whenever it can.

    Some methods can't be inlined even with `@pragma("vm:prefer-inline")`: methods with a `try` block, methods
    declared `async`, `async*` or `sync*`, and certain core library methods.

2. Is this pragma useful for public methods called from other classes that use private fields, as in this
   example?

    ```
    @pragma("vm:prefer-inline")
    void removeClient(int fd) => _serversByClients.remove(fd);
    ```

    Yes. But unless the method is critical for performance and you can measure that inlining it helps, rely on
    the compiler's heuristic. Too much inlining makes code larger, and in some cases inlining makes performance
    worse.

3. Does inlining happen in both JIT and AOT modes?

    Yes. Both compilers inline, but their heuristics differ and use different information. The JIT can inline
    speculatively, based on feedback collected while the program runs. The AOT compiler uses whole-program
    analysis to find the possible call targets it can inline. Both respect `@pragma("vm:prefer-inline")`.
