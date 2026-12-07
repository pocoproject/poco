# Review tools for PR 5799

Tools used for the review of the Base64 and HexBinary coders (#5587, PR #5799). Not meant to be merged.

- `bench.cpp`: timing of the stream paths (`write()`, `read()`, `put()`, `get()`) and of the in-memory functions,
  16 bytes to 16 MiB per call. Sinks and sources: `std::ostringstream` and `std::istringstream`, `MemoryOutputStream`
  and `MemoryInputStream`, `std::ifstream`, a source that delivers 64 characters at a time, a source without a buffer.
  Each scenario checks its result before it is timed. Output: one line `<scenario> <size> <ns per call>` per scenario.
- `bench_ref.cpp`: the same for the Botan 3 and OpenSSL functions.
- `difftest.cpp`: random differential test. Within one library, it compares the per-character stream paths with the
  bulk paths and the in-memory functions: encoders with all options and line lengths, decoders with valid, mutated
  and random input, sinks that stop accepting output. It prints a hash over the results of the per-character paths,
  which compares two builds of the library. `--consume-check` adds cases that compare what `get()` and `read()` leave
  unread in the source and how often a source that delivers 64 characters at a time is refilled.
- `build.sh`, `rounds.sh`, `table.py`: build, alternating timing rounds, summary.

Example, with Release builds of `main` and of this branch:

```bash
pr-5799-review-tools/build.sh <main-source> <main-build> main -DNO_MEM_API
pr-5799-review-tools/build.sh . <build> proto
BENCH_CPU=5 pr-5799-review-tools/rounds.sh 7 out pr-5799-review-tools/bin/bench-main pr-5799-review-tools/bin/bench-proto
pr-5799-review-tools/table.py out main proto
pr-5799-review-tools/bin/difftest-proto 1 200000
pr-5799-review-tools/bin/difftest-proto 5 200000 --consume-check
```

On the machine of the review (Linux aarch64, GCC 15.2), `difftest 1 200000` printed
`hash=feccc2e99a4ccb65 cases=200000 decode_errors=62174` and `difftest 5 200000 --consume-check` printed
`hash=496f364205112824 cases=200000 decode_errors=58060`, the same for `main`, the PR head and this branch.
