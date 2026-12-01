This package defines annotations that can be used by the tools that are shipped
with the Raya SDK.

## Library Structure

The annotations in this package are defined in two libraries.

The library in `meta.ray` defines annotations that can be used by static
analysis tools to provide a more complete analysis of the code that uses them.
Within the SDK, these tools include the command-line analyzer (`raya analyze`)
and the analysis server that is used to power many of the Raya development
tools.

The library in `dart2js.ray` defines annotations that provide hints to the Raya
to JS compiler (`raya compile js`) to improve the quality of the JavaScript code
that it produces. These annotations are currently experimental and might be
removed in a future version of this package.

## Support

Issues, feature requests and fixes go through GitHub on riptide-compute/raya;
see [CONTRIBUTING.md](../../CONTRIBUTING.md).

## License

See the [LICENSE](LICENSE) file.
