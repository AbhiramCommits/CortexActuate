#!/bin/sh
# The same trace must give byte-identical telemetry (needs the host build).
set -e
cd "$(dirname "$0")/.."
for trace in sil/traces/*.csv; do
    build-host/cortexactuate_sil --trace "$trace" --telemetry build-host/run1.bin >/dev/null
    build-host/cortexactuate_sil --trace "$trace" --telemetry build-host/run2.bin >/dev/null
    cmp build-host/run1.bin build-host/run2.bin
done
echo "telemetry identical in both runs of every trace"
