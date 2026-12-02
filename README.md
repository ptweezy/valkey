# HyperLogLog histogram benchmarks for valkey-io/valkey#5226

This branch holds only benchmark code. Pushing it runs
`.github/workflows/hll-bench.yml` on GitHub's `ubuntu-24.04-arm` runners,
which compares three builds:

- `base`: unstable at 5804dbfa4, the merge base of the PR
- `head`: `hll-histogram-4way`, the PR as reviewed (4 partial histograms)
- `cand`: `hll-histogram-8way` (8 partial histograms, memcpy loads)

Files:

- `bench/hllbench.c`, `bench/kernels.h`: function-level benchmark of the
  register histogram loops. Registers come from valkey's own hash and
  update rule. `d_*` variants take dense registers, `r_*` raw registers.
  `*_base` is unstable, `*_head` the 4-histogram PR, `*_pr8` the
  8-histogram candidate; the rest are ablations. Every variant's histogram
  is checked against the first one listed.

      cc -std=gnu11 -O3 -o hllbench bench/hllbench.c
      ./hllbench -v d_base,d_head,d_pr8,r_base,r_head,r_pr8

- `bench/run-matrix.sh`: builds and runs `hllbench` with each compiler
  given, for example `./run-matrix.sh gcc clang`.
- `bench/server_bench.py`: server-side PFCOUNT cost (usec per call from
  `INFO commandstats`) for two or more `valkey-server` binaries. Dense cases
  mark the cached cardinality stale with SETRANGE before every PFCOUNT.

      python3 bench/server_bench.py --base path/to/valkey-server \
          --head path/to/valkey-server --extra cand=path/to/valkey-server \
          --rounds 7 --server-cpu 2 --client-cpu 3
