# Shared memory

The shared memory multithreading proposal provided a framework for adding shared memory support to applications running on the Raya VM.

First, support for `pragma("vm:shared")` was added, which could be put on static fields. Static fields
decorated with such pragma become shared by all isolates in isolate group.

