//! case: s30_5_5403
//! doc: spec
//! section: 30.5
//! title: the direct spelling of the await-narrow-enqueue store keeps the stored function value callable
//! rule: a runtime-managed operand returned there — a box, a `string` — is kind 1 below
//!   with nothing for the teardown to dispose
//! cites: 28.9, 28.3
//! expect: run
//! output: 19900
//! issue: 10252
//! notes: Each iteration awaits a Task<Object> whose result is the function value `() =>
//!   i` (runtime-managed, §28.9), enqueues `(o as Fn)!` (empty source set, §28.3
//!   provenance clause 5), leaves the do-block (the task is disposed) and dequeues and
//!   calls the stored value in the same iteration, adding i: 19900.
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    var q := new Queue<Fn>();
    for var i in 0 ..< 200 do
      do
        using var tk := Program.A(i);
        var o := await tk;
        q.Enqueue((o as Fn)!);
      end;
      t := t + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
