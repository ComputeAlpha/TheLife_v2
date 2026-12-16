#!/bin/sh
# Starts the embedder on the first GPU of THELIFE_EMBEDDER_GPUS that this machine has (default "1,0": the second
# GPU when there are two, which leaves the first one free for other work; the only one otherwise). Indices are in
# PCI bus order, as nvidia-smi lists them (CUDA's own default order is fastest first). A CUDA_VISIBLE_DEVICES set
# by the user wins. Installed next to the binary by `scripts/prod.sh install-embedder`.
export CUDA_DEVICE_ORDER=PCI_BUS_ID
if [ -z "${CUDA_VISIBLE_DEVICES:-}" ] && command -v nvidia-smi >/dev/null 2>&1; then
  for i in $(echo "${THELIFE_EMBEDDER_GPUS:-1,0}" | tr ',' ' '); do
    name=$(nvidia-smi -i "$i" --query-gpu=name --format=csv,noheader 2>/dev/null) || continue
    [ -n "$name" ] || continue
    export CUDA_VISIBLE_DEVICES="$i"
    echo "thelife-embedder: GPU $i ($name)" >&2
    break
  done
fi
exec "$(dirname "$0")/thelife-embedder" "$@"
