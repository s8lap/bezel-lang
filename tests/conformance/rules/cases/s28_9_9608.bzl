//! case: s28_9_9608
//! doc: spec
//! section: 28.9
//! title: Queue<Object> holding function values dequeues them in FIFO order and each stays
//!   callable
//! rule: the type's lifetime is managed by the runtime without user involvement.
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 11
//! notes: Harvested from rev-m100 (probe queue_object_fn_fifo). Function values are runtime-
//!   managed (28.9); a collection slot holding one is a shared-reference slot (28.11).
module Conf;
// trace: Enqueue stores f then g in Object slots; the closures are runtime-managed, so the end of
//   the do-block disposes nothing; Dequeue is FIFO so a is f (1), b is g (10); the sum is 11.
import System;
import System.Collections;

public class Program
  public static method Main()
    using var q: Queue<Object> := new Queue<Object>();
    do
      var f: () -> int := lambda() => 1;
      var g: () -> int := lambda() => 10;
      q.Enqueue(f);
      q.Enqueue(g);
    end;
    var a := q.Dequeue();
    var b := q.Dequeue();
    Console.WriteLine((a as () -> int)!() + (b as () -> int)!());
  end Main;
end Program;
