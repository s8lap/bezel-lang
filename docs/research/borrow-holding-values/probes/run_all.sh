#!/bin/bash
# Compiles each probe with the r48 prerelease in checked mode with the trust report, and runs it if it compiles.
# Usage: run_all.sh > results.txt      BEZELC overrides the compiler. One output name is reused; nothing is removed.
B=${BEZELC:-/var/tmp/bezel-scratch/v365/x/bezelc-0.0.0-25714df8-linux-x86_64/bin/bezelc}
cd "$(dirname "$0")"; O=/var/tmp/bezel-scratch/v0223/probes; mkdir -p "$O"
for f in *.bzl; do
  n=${f%.bzl}; echo "== $n: $(head -1 "$f" | cut -c4-)"
  if "$B" --checked-disposal --report-trust-admissions -o "$O/prog" "$f" > "$O/$n.txt" 2>&1; then
    echo "   compiles; trust lines $(grep -c 'trust admission recorded' "$O/$n.txt")"
    timeout 20 "$O/prog" > "$O/$n.run" 2>&1; echo "   exit $?: $(head -c 260 "$O/$n.run" | tr '\n' '|')"
  else echo "   rejected"; fi
  grep -E ':[0-9]+:[0-9]+: (error|warning)' "$O/$n.txt" | cut -c1-260 | head -3 | sed 's/^/   /'
done
