#!/bin/bash
# Regenerates out/. Two processes at a time; about 25 minutes.
cd "$(dirname "$0")"; mkdir -p out; M="python3 -I bzcore_0223.py"
{ $M selftest | tail -1; $M selftest0212 | tail -1; $M selftest0223; } > out/selftests.txt
K='new a / vnew b a / newh c b'; F='new a / vfld b a / newh c b'
{ echo "straight|--vars 3 --len 6"
  echo "kept|--vars 4 --len 4 --after '$K'"
  echo "kept_field|--vars 4 --len 4 --after '$F'"
  echo "kept_block|--vars 5 --len 3 --block --after '$K'"
  echo "kept_dtor|--vars 4 --len 4 --kdtor --after '$K'"
  echo "random|--vars 5 --len 11 --random 120000 --after '$F'"
  echo "branch|--vars 3 --len 5 --if --only rule"
  echo "loop|--vars 3 --len 5 --while --only rule"
} | while IFS='|' read -r o args; do echo "$M sweep0223 $args > out/$o.txt 2>&1"; done | xargs -d '\n' -P 2 -I{} bash -c '{}'
