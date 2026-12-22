#!/usr/bin/env bash
# The recorded runs behind proposal 0220 (about 15 minutes on 4 cores).
set -eu
cd "$(dirname "$0")"
V="python3 -I examples/value_names.py"; A=locals,fields,params,calls; K=$A,kept
$V shapes > out/value_names_shapes.txt
$V $K 3 3 "after=new a / new b / swap a b" > out/value_names_after_swap.txt
$V $K 4 3 "after=new a / call a / fst a" > out/value_names_kept.txt
$V locals,fields 3 5 > out/value_names_fields_v3l5.txt
$V $A 4 3 "after=par a / par b / fbrw c a" > out/value_names_two_params.txt
$V $A,deep 4 3 "after=big a / fbrw b a / fbrw c b" > out/value_names_nested.txt
$V $A 3 4 "after=new a / gbrw b a" > out/value_names_getter.txt
$V $A 3 4 "after=new a / fbrw b a" > out/value_names_field_read.txt
$V $A 4 4 "after=par a / fbrw c a" > out/value_names_param.txt
$V $K,deep 6 9 random=600000 > out/value_names_random.txt
$V $A 3 4 if while > out/value_names_if_while.txt
$V $K,deep 6 9 random=600000 race > out/value_names_random_race.txt
