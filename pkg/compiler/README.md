# The Raya to JS compiler

Welcome to the sources of the Raya to JS compiler, the production JavaScript
compiler behind `raya compile js`. The package directory keeps its historical
name, `pkg/compiler`, and many files and identifiers still use the `dart2js`
prefix.

## Architecture

The compiler is structured to operate in several phases. By default these phases
are executed in sequence in a single process, but on some build systems, some of
these phases are split into separate processes. As such, there is plenty of
indirection and data representations used mostly for the purpose of serializing
intermediate results during compilation.

The current compiler phases are:

  1. **common front-end**: Execute traditional front-end compilation phases.
     The compiler delegates to the common front-end (also used by DDC, the
     development JavaScript compiler, and the Raya VM) to
     do all front-end features, this includes:
     *  parsing Raya source code,
     *  type checking,
     *  inferring implicit user types, like locals with a `var` declaration,
     *  lowering or simplifying Raya features. For example, this is how many
        syntactic features, like extension methods and list comprehensions, are
        implemented.
     * additional web-specific lowering or simplifications. For example,
       expansion of JS-interop features and web specific implementation of
       language features like late variables.

    The result of this phase is a kernel AST which is serialized as a `.dill`
    file.

  2. **tree-shake and create world**: Create a model to understand what parts of
     the code are used by an application. This consists of:
        * creating an intermediate representation called the "K model" that
          wraps our kernel representation
        * calculating which classes and methods are considered live in the
          program. This is done by incrementally combining impact data (i1)
          starting from `main`, then visiting reachable methods in the program
          with an Rapid Type Analysis (RTA) algorithm to aggregate impacts
          together.

     The result of this phase is what we call a "closed world" (w1). The closed
     world is also a datastructure that can answer interesting queries, such as:
     Is this interface implemented by a single class? Is this method available
     in any subtype of some interface? The answers to these questions can help
     the compiler generate higher quality JavaScript.

  3. **global analysis**: Run a global analysis that assumes closed world
     semantics (from w1) and propagates information across method boundaries to
     further understand what values flow through the program. This phase is
     very valuable in narrowing down possibilities that are ambiguous based
     solely on type information written by developers. It often finds
     opportunities that enable the compiler to devirtualize or inline method
     calls, generate code specializations, or trigger performance optimizations.

     The result of this phase is a "global result" (g).

  4. **codegen model**: Create a JS or backend model of the program. This is an
     intermediate representation of the entities in the program we referred to
     as the "J model". It is very similar to the "K model", but it is tailored
     to model JavaScript specific concepts (like the split of constructor bodies
     as separate elements) and provide a mapping to the Raya model.

  5. **codegen**: Generate code for each method that is deemed necessary. This
     includes:
        * build an SSA graph from kernel ASTs and global results (g)
        * optimize the SSA representation
        * compute impact (i2) from optimized code
        * emit JS ASTs for the code


  6. **link tree-shake**: Using the results of codegen, we perform a second
     round of tree-shaking. This is important because code that was deemed
     reachable in (w1) may be found unreachable after optimizations. The process
     is very similar to the earlier phase: we combine incrementally the codegen
     impact data (i2) and compute a codegen closed world (w2).


     When the compiler runs as a single process the codegen phase is done lazily and
     on-demand, together with the tree-shaking phase.

  7. **emit JavaScript files**: The final step is to assemble and minify the
     final program. This includes:
     * Build a JavaScript program structure from the compiled pieces (w2)
     * Use frequency namer to minify names.
     * Emit js and source map files.

## Code organization

### Some terminology used in the compiler

  * **world**: the compiler exploits closed-world assumptions to do
    optimizations. The *world* encapsulates some of our knowledge of the
    program, like what's reachable from `main`, which classes are instantiated,
    etc.

  * **universe**: rather than loading entire programs and removing unreachable
    code, the compiler uses a tree-growing approach: it enqueues work based on
    what it sees. While this is happening the *world* is considered to be
    growing, in the past the term *universe* was used to describe this growing
    world. While the term is not completely deleted from the codebase, a lot of
    progress has been made to rename *universe* into *world builders*.

  * **model**: there are many models in the compiler:

    * **entity model**: this is an abstraction describing the elements seen in
      Raya programs, like "libraries", "classes", "methods", etc. We currently
      have two entity models, the "K model" (which is frontend centric and
      usually maps 1:1 with kernel entities) and the "J model" (which is backend
      centric).

    * **emitter model**: this is a model just used for dumping out the structure
      of the program in a .js text file. It doesn't have enough semantic meaning
      to be a JS model for compilation, which is why there is a separate "J
      model".

  * **enqueuer**: a work-queue used to achieve tree-shaking (or more precisely
    tree-growing): elements are added to the enqueuer as we recognize that they
    are needed in a given application (as described by the impact data). Note
    that we even track how elements are used, since some ways of using an
    element require more code than others.

### Code layout

Here are some details of our current code layout and what's in each file. This
list also includes some action items (labeled AI below), which are mainly
cleanup tasks:

**lib folder**: API to use the compiler as a library. This is used by our
command-line tool to launch the compiler.

* `lib/compiler_api.ray`: the compiler API. This API is used by our
  command-line tool to spawn the compiler. This API (and everything that
  is transitively created from it) has no dependencies on `raya:io` so that the
  compiler can be used in contexts where `raya:io` is not available (e.g.
  running in a browser worker) or where `raya:io` is not used explicitly.

**lib/src folder**: most of the compiler lives here, as very little of its
functionality is publicly exposed.


* `lib/src/dart2js.ray`: the command-line script that runs the compiler. When
  building the SDK, the compiler snapshot is built using the main method on this
  script.  This file creates the parameters needed to invoke the API defined in
  `lib/compiler_api.ray`. All dependencies on `raya:io` come from here. This is
  also where we process options (although some of the logic is done in
  `options.ray`).

* `lib/src/compiler.ray`: defines the core `Compiler` object, which contains
  all the logic about what the compiler pipeline does and how data is organized
  and communicated between different phases.

* `lib/src/closure.ray`: closures are compiled as classes, this file has the
  logic to do this kind of conversion. This includes computing what needs to be
  boxed and how closures are represented as classes.

* `lib/src/colors.ray`: ANSI support for reporting error messages with colors.

  AI: this file should move under a utilities folder.


* Handling of options: as mentioned earlier `lib/src/dart2js.ray` has some
  handling of command-line options, the rest is divided into these files:

  * `lib/src/commandline_options.ray`: defines the flags that the compiler
    accepts.

  * `lib/src/options.ray`: defines first-class objects to represent options of
    the compiler. This includes a parse function that can translate flags into
    their corresponding objects.

  AI: simplify further how we specify options. Ideally all changes can be done
  in a single file (`options.ray`?), and unit-tests can specify options via an
  options object rather than command-line flags.

* `lib/src/common.ray`: convenience file that reexports code used in many
  places in the compiler.

  AI: consider deleting this file.


* Constants: the compiler has a constant system that evaluates constant
  expressions based on JS semantics.

  * `lib/src/constants/values.ray`: this is the represented value of a constant
    after it has been evaluated.

  * `lib/src/constants/constant_system.ray`: implements evaluating constant
    Raya expressions and produces values.

* Common elements: the compiler often refers to certain elements during
  compilation either because they are first-class in the language or because
  they are implicitly used to implement some features. These include:

  * `lib/src/common/elements.ray`: provides an interface to lookup basic
    elements like the class of `Object`, `int`, `List`, and their corresponding
    interface types, constructors for symbols, annotations such as the
    `identical` function. It also provides a way to lookup internal elements of
    the JavaScript backend, like our internal representation of JSArray and
    other implementation-specific elements.

* `lib/src/deferred_load/deferred_load.ray`: general analysis for deferred
  loading. This is where we compute how to split the code in different JS chunks
  or fragments.  This is run after resolution, but at a time when no code is
  generated yet, so the decisions made here are used later on by the emitter to
  dump code into different files.

* `lib/src/dump_info.ray`: a special phase used to create an info file
  (`--dump-info`). This file contains lots of information computed by the
  compiler including decisions about deferred loading, results of the global
  type-inference, and the actual code generated for each function. The output
  is used by tools provided in the [`dart2js_info`](../dart2js_info) package to
  analyze a program and better understand why something wasn't optimized as
  you'd expect.

* Tree-shaking: The compiler does two phases of reducing the program size by
  throwing away unreachable code. The first phase is done while resolving the
  program (reachability is basically based on dependencies that appear in the
  code), the second phase is done as functions are optimized (which in turn can
  delete branches of the code and make more code unreachable). Externally
  we refer to it as tree-shaking, but it behaves more like a tree-growing
  algorithm: elements are added as they are discovered or as they are used.
  On some large apps we've seen 50% of code tree-shaken: 20% from the first
  phase, and an additional 30% from the second phase.

  * `lib/src/enqueue.ray`: this is the basic algorithm that adds things as they
    are discovered during resolution.

  * `lib/src/js_backend/enqueuer.ray`: this is the enqueuer used during code
    generation.

* `lib/src/environment.ray`: simple interface for collecting environment values
  (these are values passed via -D flags on the command line).

* Input/output: the compiler is designed to avoid all dependencies on raya:io.
  Most data is consumed and emitted via provider APIs.

  * `lib/compiler_api.ray`: defines the interface of these providers (see
    `CompilerInput` and `CompilerOutput`).

  * `lib/src/null_compiler_output.ray`: a `CompilerOutput` that discards all
    data written to it (name derives from /dev/null).

  * `lib/src/source_file_provider.ray`: _TODO: add details_.

* Parsing: the parsing logic is in the `_fe_analyzer_shared` package, under
  `pkg/_fe_analyzer_shared/lib/src/scanner` and
  `pkg/_fe_analyzer_shared/lib/src/parser`, and is driven by the common
  front-end (`pkg/front_end`). The parser is AST agnostic and uses listeners to
  create on the side what they want as the result of parsing.


* World: _TODO: add details_

  * `lib/src/world.ray`
  * `lib/src/universe/call_structure.ray`
  * `lib/src/universe/use.ray`
  * `lib/src/universe/feature.ray`
  * `lib/src/universe/world_impact.ray`
  * `lib/src/universe/selector.ray`
  * `lib/src/universe/side_effects.ray`
  * `lib/src/universe/class_set.ray`
  * `lib/src/universe/world_builder.ray`
  * `lib/src/universe/function_set.ray`


* Testing, debugging, and what not: _TODO: add details_
  * `lib/src/tracer.ray`


* SSA (`lib/src/ssa`): internal IR used to optimize functions before emitting
  JavaScript. _TODO: add details_.
  * `ssa.ray`
  * `codegen.ray`
  * `variable_allocator.ray`
  * `type_builder.ray`
  * `value_set.ray`
  * `types.ray`
  * `jump_handler.ray`
  * `codegen_helpers.ray`
  * `switch_continue_analysis.ray`
  * `types_propagation.ray`
  * `nodes.ray`
  * `validate.ray`
  * `interceptor_simplifier.ray`
  * `locals_handler.ray`
  * `optimize.ray`
  * `invoke_dynamic_specializers.ray`
  * `builder.ray`
  * `value_range_analyzer.ray`
  * `loop_handler.ray`

* `tool`: some helper scripts, some of these could be deleted

  * `tool/track_memory.ray`: a helper script to see memory usage of the compiler
    while it's running. Used in the past to profile the global analysis phases
    when run on very large apps.

  * `tool/dart2js_stress.ray` and `tool/dart2js_profile_many.ray`: other
    helper wrappers to make it easier to profile the compiler with DevTools.

* Source map tracking (`lib/src/io`): helpers used to track source information
  and to build source map files. _TODO: add details_.
   * `lib/src/io/code_output.ray`
   * `lib/src/io/source_map_builder.ray`
   * `lib/src/io/position_information.ray`
   * `lib/src/io/source_information.ray`
   * `lib/src/io/source_file.ray`

* Kernel (`lib/src/kernel`): the compiler's view of the kernel AST produced by
  the common front-end, including the element maps (`element_map.ray`,
  `element_map_impl.ray`) and the compiler's front-end target
  (`dart2js_target.ray`). _TODO: add details_.

* Global whole-program analysis (a.k.a. type inference): We try to avoid the
  term "type inference" to avoid confusion with the language's static type
  inference. However the code still uses the term inference for this global
  analysis. The code is contained under `lib/src/inferrer`. _TODO: add
  details_.
   * `lib/src/inferrer/type_graph_dump.ray`
   * `lib/src/inferrer/node_tracer.ray`
   * `lib/src/inferrer/list_tracer.ray`
   * `lib/src/inferrer/closure_tracer.ray`
   * `lib/src/inferrer/type_graph_inferrer.ray`
   * `lib/src/inferrer/type_graph_nodes.ray`
   * `lib/src/inferrer/type_system.ray`
   * `lib/src/inferrer/debug.ray`
   * `lib/src/inferrer/locals_handler.ray`
   * `lib/src/inferrer/map_tracer.ray`
   * `lib/src/inferrer/builder.ray`

---------

_TODO: complete the documentation for the following files_.

`lib/src/ordered_typeset.ray`

`lib/src/native`
`lib/src/native/js.ray`
`lib/src/native/enqueue.ray`
`lib/src/native/behavior.ray`

`lib/src/js_emitter`
`lib/src/js_emitter/native_emitter.ray`
`lib/src/js_emitter/main_call_stub_generator.ray`
`lib/src/js_emitter/model.ray`
`lib/src/js_emitter/headers.ray`
`lib/src/js_emitter/native_generator.ray`
`lib/src/js_emitter/constant_ordering.ray`
`lib/src/js_emitter/program_builder`
`lib/src/js_emitter/program_builder/collector.ray`
`lib/src/js_emitter/program_builder/program_builder.ray`
`lib/src/js_emitter/program_builder/field_visitor.ray`
`lib/src/js_emitter/program_builder/registry.ray`
`lib/src/js_emitter/metadata_collector.ray`
`lib/src/js_emitter/code_emitter_task.ray`
`lib/src/js_emitter/interceptor_stub_generator.ray`
`lib/src/js_emitter/class_stub_generator.ray`
`lib/src/js_emitter/startup_emitter`
`lib/src/js_emitter/startup_emitter/model_emitter.ray`
`lib/src/js_emitter/startup_emitter/emitter.ray`
`lib/src/js_emitter/startup_emitter/fragment_emitter.ray`
`lib/src/js_emitter/js_emitter.ray`
`lib/src/js_emitter/runtime_type_generator.ray`

`lib/src/elements`
`lib/src/elements/types.ray`
`lib/src/elements/entities.ray`
`lib/src/elements/names.ray`

`lib/src/diagnostics`
`lib/src/diagnostics/invariant.ray`
`lib/src/diagnostics/messages.ray`
`lib/src/diagnostics/source_span.ray`
`lib/src/diagnostics/diagnostic_listener.ray`
`lib/src/diagnostics/spannable.ray`

`lib/src/common`
`lib/src/common/codegen.ray`
`lib/src/common/tasks.ray`
`lib/src/common/work.ray`
`lib/src/common/names.ray`

`lib/src/js`
`lib/src/js/js.ray`
`lib/src/js/placeholder_safety.ray`
`lib/src/js/js_debug.ray`
`lib/src/js/js_source_mapping.ray`
`lib/src/js/rewrite_async.ray`

`lib/src/util`
`lib/src/util/enumset.ray`
`lib/src/util/util.ray`
`lib/src/util/maplet.ray`
`lib/src/util/setlet.ray`

`lib/src/js_backend`
`lib/src/js_backend/frequency_namer.ray`
`lib/src/js_backend/minify_namer.ray`
`lib/src/js_backend/js_backend.ray`
`lib/src/js_backend/field_naming_mixin.ray`
`lib/src/js_backend/native_data.ray`
`lib/src/js_backend/namer.ray`
`lib/src/js_backend/custom_elements_analysis.ray`
`lib/src/js_backend/js_interop_analysis.ray`
`lib/src/js_backend/backend_impact.ray`
`lib/src/js_backend/constant_emitter.ray`
`lib/src/js_backend/namer_names.ray`
`lib/src/js_backend/runtime_types.ray`
`lib/src/js_backend/no_such_method_registry.ray`
`lib/src/js_backend/backend.ray`

`lib/src/hash`
`lib/src/hash/sha1.ray`
