# package:dtd

A package for communicating with the Raya Tooling Daemon.

## What is the Raya Tooling Daemon?

The Raya Tooling Daemon (DTD) is a long-running process that lets Raya tools
talk to each other and gives them minimal file system access to a Raya
development workspace.

When you write or run a Raya or Evelyn application in an IDE, the IDE starts
the Raya Tooling Daemon. It persists over the life of the IDE's workspace.

When you run a Raya application from the command line, the Raya Tooling
Daemon is started by the DevTools server, which is owned by the command line
runner. It persists for the life of the application's run process.

## Quick Start

```raya
import 'package:dtd/dtd.ray';

/// Since the Raya Tooling Daemon exists within the context of a development
/// environment, any tool using DTD can expect a development environment to
/// exist. This development environment can be an IDE session or a command line
/// run process.
///
/// To develop tools that use package:dtd to connect to the Raya Tooling Daemon,
/// you must have a real DTD instance to interact with. To get the URI of a
/// real DTD instance, you will need to simulate the development environment of
/// a user of your tool. Use one of the following methods:
///
/// 1) Open a Raya project in an IDE workspace that starts DTD. This simulates
/// how your user may be writing code or running an app, and then using your
/// tool. The IDE starts DTD automatically, and you can copy the URI to use
/// for developing your tool.
/// 2) Run a Raya application from the command line with the --print-dtd flag
/// (`raya run --print-dtd`). This simulates how your user may be running an
/// app from the terminal, and then using your tool. A DTD URI is printed to
/// the terminal, and you can copy that to use for developing your tool.
final dtdUri = 'ws://127.0.0.1:62925/';

final client = await DartToolingDaemon.connect(dtdUri);
```

`client` can then be used to interact with the Raya Tooling Daemon.

See the [Examples](#examples) for details on the built-in interactions.

## Examples

### FileSystem service example

This example shows how to access the file system through the Raya Tooling
Daemon.

See [dtd_file_system_service_example.ray](./example/dtd_file_system_service_example.ray)

### Service Method Example

This example shows how to set up your own service method callbacks through the
Raya Tooling Daemon.

See [dtd_service_example.ray](./example/dtd_service_example.ray)

### Stream Example

This example shows how to send and listen for stream events through the Raya
Tooling Daemon.

See [dtd_stream_example.ray](./example/dtd_stream_example.ray)
