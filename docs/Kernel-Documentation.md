# Kernel documentation

Kernel is the compiler's intermediate language for Raya programs: a compact binary object-file format that
supports separate compilation and linking, and an infrastructure for program transformation. The front end
compiles Raya source to Kernel (`.dill` files), and the VM, the AOT compiler and the web compilers consume it.

- [Binary format](../pkg/kernel/binary.md)
- [Operational semantics](Kernel-Operational-Semantics.md)
- [Type system](Kernel-Type-System.md)
- [Developer notes](Kernel-developer-notes.md)
