//! case: s28_9_7904
//! doc: spec
//! section: 28.9
//! title: a function value enqueued in two queues is callable from either after the other end dequeues it
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9
//! expect: run
//! stdout: 39800
module Conf;

import System;
import System.Collections;

type Fn := () -> int;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q1 := new Queue<Fn>();
      var q2 := new Queue<Fn>();
      do
        var g := lambda() => i;
        q1.Enqueue(g);
        q2.Enqueue(g);
      end;
      do
        var a := q1.Dequeue();
        t := t + a();
      end;
      t := t + q2.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
