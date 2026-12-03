//! case: s28_9_7905
//! doc: spec
//! section: 28.9
//! title: a function value in a LinkedList and a Queue stays callable from the queue after the list is cleared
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
      var l := new LinkedList<Fn>();
      var q := new Queue<Fn>();
      do
        var g := lambda() => i;
        _ := l.AddLast(g);
        q.Enqueue(g);
      end;
      t := t + l.First!();
      l.Clear();
      t := t + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
