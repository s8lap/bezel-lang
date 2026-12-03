//! case: s28_9_7907
//! doc: spec
//! section: 28.9
//! title: a function local enqueued, reassigned and enqueued again yields both values in order
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9
//! expect: run
//! stdout: 19900
module Conf;

import System;
import System.Collections;

type Fn := () -> int;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q := new Queue<Fn>();
      var g := lambda() => i;
      q.Enqueue(g);
      g := lambda() => 0;
      q.Enqueue(g);
      t := t + q.Dequeue()();
      t := t + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
