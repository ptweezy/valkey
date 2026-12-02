# HyperLogLog histogram benchmarks for valkey-io/valkey#5226

This branch holds only benchmark code. Each push runs
`.github/workflows/hll-bench.yml`, which benchmarks the histogram loops on
GitHub's `ubuntu-24.04-arm` runners and checks them on big-endian s390x
under qemu.

- `bench/hllbench.c` and `bench/kernels.h` benchmark the register histogram
  loops. The registers come from valkey's own hash and update rule. `d_*`
  variants take dense registers, and `r_*` variants take raw registers.
  `*_base` is unstable, `*_head` is the earlier unpadded layout,
  `*_4h_padp` is the padded layout in the PR, and the rest are ablations.
  Each run checks every variant's histogram against the first one listed.

      cc -std=gnu11 -O3 -o hllbench bench/hllbench.c
      ./hllbench -v d_base,d_head,d_4h_padp,r_base,r_head,r_4h_padp

- `bench/run-matrix.sh` builds and runs `hllbench` with each compiler that
  you pass, for example `./run-matrix.sh gcc clang`.
- `bench/server_bench.py` measures the server-side PFCOUNT cost, in
  microseconds per call from `INFO commandstats`, for two or more
  `valkey-server` binaries. Dense cases mark the cached cardinality stale
  with SETRANGE before each PFCOUNT.

      python3 bench/server_bench.py --base path/to/valkey-server \
          --head path/to/valkey-server --rounds 7 --server-cpu 2 --client-cpu 3

- `be/` checks that the PR's histogram functions match unstable's on
  little-endian and big-endian hosts.
