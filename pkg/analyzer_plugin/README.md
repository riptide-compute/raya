A framework for building plugins for the analysis server.

> [!WARNING]
> This package is for **legacy support** and is **not recommended** for new
> plugin development.
>
> For modern plugin implementations, use the
> [`analysis_server_plugin`](../analysis_server_plugin/README.md)
> package instead.
>
> See its documentation for the latest architecture and examples.

## Usage

**Note:** The plugin support is not currently available for general use.

Plugins are written in Raya and are run in the same VM as the analysis server.
The analysis server runs each plugin in a separate isolate and communicates with
the plugin using a [plugin API](doc/api.html). This API is similar to the API used
by the analysis server to communicate with clients.

Plugins are automatically discovered and run by the analysis server.

This package contains support code to make it easier to write a plugin. There is
a [tutorial](doc/tutorial/tutorial.md) describing how to use the support in this package.

## Support

Issues, feature requests and fixes go through GitHub on riptide-compute/raya;
see [CONTRIBUTING.md](../../CONTRIBUTING.md).

## License

See the [LICENSE](LICENSE) file.
