#!/bin/sh
# Usage: run-matrix.sh <cc> [<cc> ...]   (run from the harness folder)
set -e
V=${V:-d_base,d_head,d_head_mc,d_4h_pad,d_8h,r_base,r_head,r_head_w,r_zeros,r_8h}
for cc in "$@"; do
  name=$(basename "$cc")
  "$cc" -std=gnu11 -O3 -fno-omit-frame-pointer -o hllbench-$name hllbench.c
  echo "### $(hostname -s) $( (sysctl -n machdep.cpu.brand_string 2>/dev/null || grep -m1 'model name' /proc/cpuinfo | cut -d: -f2) | sed 's/^ *//') :: $("$cc" --version | head -1)"
  ./hllbench-$name -s 31 -n 200 -v $V ${C:+-c $C}
done
