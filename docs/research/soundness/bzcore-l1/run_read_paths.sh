#!/usr/bin/env bash
# The recorded runs behind proposal 0220 (about 10 minutes on 4 cores).
set -eu
cd "$(dirname "$0")"
V="python3 -I examples/read_paths.py"; A=locals,fields,params,calls; K=$A,kept
$V shapes > out/read_paths_shapes.txt
$V $K 3 3 "after=new a / new b / swap a b" > out/read_paths_after_swap.txt
$V $K 4 3 "after=new a / call a / fst a" > out/read_paths_kept.txt
$V locals,fields 3 5 > out/read_paths_fields_v3l5.txt
$V $A 4 3 "after=par a / par b / fbrw c a" > out/read_paths_two_params.txt
$V $A,deep 4 3 "after=big a / fbrw b a / fbrw c b" > out/read_paths_nested.txt
$V $A 3 4 "after=new a / gbrw b a" > out/read_paths_getter.txt
$V $A 3 4 "after=new a / fbrw b a" > out/read_paths_field_read.txt
$V $A 4 4 "after=par a / fbrw c a" > out/read_paths_param.txt
$V $K,deep 6 9 random=600000 > out/read_paths_random.txt
$V $A 3 4 if while > out/read_paths_if_while.txt
$V $K,deep 6 9 random=600000 race > out/read_paths_random_race.txt
$V $A,kept,deep,list 6 9 random=300000 race > out/read_paths_random_lists.txt
$V locals,fields,list 3 4 "after=list a / fbrw b a" > out/read_paths_list.txt
