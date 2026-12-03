//! case: s30_5_5402
//! doc: spec
//! section: 30.5
//! title: the Stack twin: a function value returned through Task<Object> and pushed survives the task
//! rule: a runtime-managed operand returned there — a box, a `string` — is kind 1 below
//!   with nothing for the teardown to dispose
//! cites: 28.9, 28.3
//! expect: run
//! output: 19900
//! issue: 10006
//! notes: Same trace as s30_5_5401 with Push/Pop: the stored function values are
//!   runtime-managed (§28.9) and outlive the disposed task (§30.5); popping all 200 and
//!   calling each gives sum of i for i in 0..<200 = 19900 whatever the LIFO order.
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
    var q := new Stack<Fn>();
    for var i in 0 ..< 200 do
      do
        using var tk := Program.A(i);
        var o := await tk;
        q.Push((o as Fn)!);
      end;
    end for;
    while q.Count > 0 do t := t + q.Pop()(); end while;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
