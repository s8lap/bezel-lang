//! case: s30_5_5405
//! doc: spec
//! section: 30.5
//! title: a Task<int> result read through an await crosses with no ownership obligation
//! rule: `Task` and `Task<T>` for copyable value type (§15.3), `string`, or
//!   runtime-managed T: produced as today; no ownership obligation crosses the await
//!   boundary.
//! cites: 15.3
//! expect: run
//! output: 20100
//! issue: 10252
//! notes: A(k) returns k + 1 as a Task<int>; `await tk` yields that int with no ownership
//!   obligation. t = sum of (i + 1) for i in 0..<200 = 19900 + 200 = 20100.
module M;
import System;
public class Program
  static async method A(k: int): Task<int>
    return k + 1;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      do
        using var tk := Program.A(i);
        var o := await tk;
        t := t + o;
      end;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
