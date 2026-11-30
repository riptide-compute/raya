# Setting VM flags in standalone executables

VM flags and options can be given to any executable built with `raya compile exe` through an environment
variable: the one named `*_VM_OPTIONS` that `Options::GetEnvArguments` in `runtime/bin/main_options.cc` reads.
The variable still has its upstream name; there is no `RAYA_`-prefixed spelling yet.

Set it to a comma-separated list of flags and options with no whitespace. Options that take several
comma-separated values are not supported (for example `--timeline-streams=GC,Compiler`).

An example value:

    --random_seed=42,--verbose_gc
