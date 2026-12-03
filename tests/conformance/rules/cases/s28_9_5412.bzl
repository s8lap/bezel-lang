//! case: s28_9_5412
//! doc: spec
//! section: 28.9
//! title: a function value read from a field through `as Fn` stays callable after its holder dies
//! rule: Function-typed values — values of any function type `(T1, ..., Tn) -> R`,
//!   regardless of whether they capture.
//! cites: 28.3, 28.11
//! expect: run
//! output: 19900
//! issue: 10252
//! notes: The H instance is local to Fill and ends there, but the function value stored
//!   in `h.cb` is runtime-managed (§28.9) and `g!` was enqueued (a value read from a
//!   field carries the empty source set, §28.3 provenance clause 5). The caller dequeues
//!   and calls it, adding k = i: 19900.
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k; end constructor;
end H;
public class Program
  static method Fill(q: Queue<Fn>, k: int)
    var h := new H(k);
    var g := h.cb as Fn;
    q.Enqueue(g!);
  end Fill;
  public static method Main(): int
    var t := 0;
    var q := new Queue<Fn>();
    for var i in 0 ..< 200 do
      Program.Fill(q, i);
      t := t + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
