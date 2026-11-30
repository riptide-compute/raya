To upload a new package to CIPD:
```
$ cd benchmarks/FfiCallback/native
$ make
$ find . -name "*.o" -type f -delete
$ cipd create -pkg-def=cipd.yaml
```

Then update the top level DEPS file with the new hash, which `cipd instances` lists
for the package named in `cipd.yaml` next to this file.
