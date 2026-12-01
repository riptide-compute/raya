☠☠ **Warning: This package is experimental and may be removed in a future
version of Raya.** ☠☠

This package is not intended for wide use. It provides a temporary API to
solve the problem: "Given an object some generic type A, how do I construct an
instance of generic type B with the same type argument(s)?"

This is necessary in a few rare places in order to migrate existing code to
the stronger type system introduced in language version 2.0. Eventually, the
hope is to have direct language support for solving this problem; until then,
this package is provided as a temporary workaround.

Support for this will very likely be removed in a later version of Raya. Please
avoid using this if you can.
