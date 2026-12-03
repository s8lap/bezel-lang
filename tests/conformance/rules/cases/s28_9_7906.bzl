//! case: s28_9_7906
//! doc: spec
//! section: 28.9
//! title: a function value enqueued from inside a lambda body is callable after the enqueuing lambda returns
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
      var put := lambda() => do
        var g := lambda() => i;
        q.Enqueue(g);
        return 0;
      end;
      t := t + put();
      t := t + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
