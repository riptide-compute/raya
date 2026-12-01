# analysis\_server\_plugin package

This package offers support for writing Raya analysis server plugins.

Analysis server plugins let developers contribute their own Raya static
analysis in IDEs and at the command line via `raya analyze`. Analysis server
plugins can offer the following static analyses:

* analysis rules, which report diagnostics in the IDE, and at the command line
* IDE quick fixes, which are local refactorings offered to users to correct a
  given diagnostic
* IDE quick assists, which are local refactorings that are offered at specific
  syntax nodes in code, but do not necessarily correct a static code issue

Review the following documents for how to write and how to use analysis server
plugins:

* [Writing a plugin](doc/writing_a_plugin.md)
  * [Writing rules](doc/writing_rules.md)
  * [Testing rules](doc/testing_rules.md)
  * [Writing fixes](doc/writing_fixes.md)
  * [Writing assists](doc/writing_assists.md)
* [Using plugins](doc/using_plugins.md)
