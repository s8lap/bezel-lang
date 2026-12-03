//! case: s30_5_5401
//! doc: spec
//! section: 30.5
//! title: a function value returned through Task<Object> and enqueued survives the task
//! rule: a runtime-managed operand returned there — a box, a `string` — is kind 1 below
//!   with nothing for the teardown to dispose
//! cites: 28.9, 28.3
//! expect: run
//! output: 19900
//! issue: 10006
//! notes: Each iteration awaits a Task<Object> whose result is the function value `() =>
//!   i`, a runtime-managed operand (§28.9), so the task teardown has nothing to dispose
//!   of it (§30.5). The narrowed `(o as Fn)!` carries the empty source set (§28.3
//!   provenance clause 5) and is stored in the Queue; the do-block ends and `using var
//!   tk` disposes the task before the queue is drained. Draining calls every stored
//!   function: t = sum of i for i in 0..<200 = 19900.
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
    end for;
    while q.Count > 0 do t := t + q.Dequeue()(); end while;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
