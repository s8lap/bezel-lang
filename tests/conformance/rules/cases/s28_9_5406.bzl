//! case: s28_9_5406
//! doc: spec
//! section: 28.9
//! title: a function value found by Where(..).First stays callable after RemoveAt
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.11, 28.3
//! expect: run
//! output: 19900
//! issue: 9543
//! notes: A function value is runtime-managed (§28.9), so `f` — narrowed from the element
//!   found by `Where(o is Fn).First()` — stays callable after `RemoveAt(0)` removes the
//!   element from the array. T(k) returns f() = k, so the output is the sum of k for k in
//!   0..<200 = 19900.
module M;
import System;
type Fn := () -> int;
public class Program
  static method T(k: int): int
    var s: Array<Object> := new Array<Object>();
    s.Add(lambda() => k);
    var f: Fn := (s.Where(lambda(o) => o is Fn).First() as Fn)!;
    s.RemoveAt(0);
    return f();
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
