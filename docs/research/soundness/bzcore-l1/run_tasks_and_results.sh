#!/bin/bash
# Regenerates out/tasks_*.txt and out/results_*.txt (proposals 0221 and 0222). Runs four sweeps at a time; the time is in the README of docs/research/pending-tasks.
cd "$(dirname "$0")"; T="python3 -I examples/tasks_and_results.py"
$T shapes > out/tasks_and_results_shapes.txt
g() { local o=$1; shift; echo "$T $* > out/$o.txt"; }
{ g tasks_straight   tasks locals,tasks 2 6
g tasks_random     tasks locals,asgm,fields,params,calls,kept,tasks,cells,waits 6 12 random=300000 race
g results_random   statics locals,asgm,fields,params,calls,kept,statics,tasks 6 12 random=300000 race
g results_after    statics locals,fields,asgm,statics 4 4 "'after=new a / new b / sta c a b'"
g tasks_fields     tasks locals,fields,tasks 3 5
g tasks_while      tasks locals,tasks 2 5 while
g tasks_if         tasks locals,tasks 2 5 if
g tasks_captured   tasks locals,tasks,cells 3 5
g tasks_captured_fields tasks locals,fields,tasks,cells 3 4
g tasks_captured_flow tasks locals,tasks,cells 2 4 if while
g tasks_captured_collection tasks locals,tasks,cells 2 4 "'after=coll g / new a / start t a'"
g tasks_waits      tasks locals,tasks,waits,throw 2 5 try
g tasks_collection tasks locals,tasks 2 4 "'after=coll g / new a / start t a'"
g results_straight statics locals,statics 3 5
g results_fields   statics locals,fields,statics 3 5
} | xargs -d '\n' -P 4 -I{} bash -c '{}'
