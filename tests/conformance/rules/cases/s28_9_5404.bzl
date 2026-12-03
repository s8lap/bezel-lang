//! case: s28_9_5404
//! doc: spec
//! section: 28.9
//! title: a function value read out of a Dictionary<int, Object> with GetOrNull stays callable after Clear
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.11, 28.3
//! expect: run
//! output: 19900
//! issue: 9543
//! notes: A function value is runtime-managed (§28.9), so the `g` read out of the
//!   dictionary stays callable after the dictionary is cleared. T(k) returns (g as Fn)!()
//!   = k, so the output is the sum of k for k in 0..<200 = 19900. A freed closure would
//!   be called through a dangling pointer.
module M;
import System;
type Fn := () -> int;
public class Program
  static method T(k: int): int
    var d: Dictionary<int, Object> := new Dictionary<int, Object>();
    d.Add(0, lambda() => k);
    var g := d.GetOrNull(0)!;
    d.Clear();
    return (g as Fn)!();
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
