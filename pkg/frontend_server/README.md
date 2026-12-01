The frontend_server package is used by both the Evelyn command line tool and the frontend_server_client package (used by webdev and package:test).

## API Stability

Changes to the command line API or behavior should be tested against the following test suites (in addition to the normal tests):
  * the Evelyn command line tool's tests
  * the [frontend_server_client](../frontend_server_client) tests

Otherwise these changes will need to be carefully coordinated with the maintainers of the Evelyn tool and frontend_server_client.

This API stability does not cover any of the source code APIs.

### Stable subset

* The frontend_server kernel compilation and expression evaluation for kernel should be considered "stable".
* The frontend_server JavaScript compilation is semi-stable, but clients should anticipate coordinated breaking changes in the future.
* The frontend_server JavaScript expression evaluation is experimental and is expected to change significantly.
* Specific flags may be added for experimentation and should not be considered stable.
