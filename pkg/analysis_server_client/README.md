`package:analysis_server_client` is a client wrapper over the Analysis Server.

## Update: this package has been discontinued

This package has been discontinued and will not receive further updates.

People who need similar functionality could:

- continue to use the last version of this package; it should continue to be
  able to talk to the analysis server for the foreseeable future
- fork the package and maintain that fork (the analysis server protocol is not
  expected to evolve significantly)
- see if their use case could instead be satisfied by talking to the analysis
  server over the LSP protocol (`raya language-server --protocol=lsp`)

## Overview

 * Instances of [__Server__](lib/server.ray) manage a connection to an analysis server process,
   and facilitate communication to and from the server.

 * The [__Protocol__](lib/protocol.ray) library provides constants and classes
   to build requests for the server and decode responses and notifications from the server.

## Example

The [example](example/example.ray) uses the [__Server__](lib/server.ray) to
launch the analysis server, analyze all *.ray files in the specified directory,
display the results, and shut down the analysis server.

## References

For more about the analysis server, see
[`pkg/analysis_server`](../analysis_server/README.md).
