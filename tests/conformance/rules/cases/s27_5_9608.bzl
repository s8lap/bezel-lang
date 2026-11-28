//! case: s27_5_9608
//! doc: spec
//! section: 27.5
//! title: an async lambda body that captures a string local only in an untaken branch returns the right value
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 30.1, 30.6, 28.9
//! expect: run
//! stdout: 746
//! issue: 9714
//! notes: Harvested from the #9714 review (probe a12, the async-lambda venue; base-red). The string local t is captured by a
//!   lambda formed only when n > 5 and the body awaits around the capture. The release half of the fix (a string local given back at every scope exit) needs the sanitizer leg the
//!   corpus runner lacks (see l2_1_9702), so this case pins the observable half over 200 calls.
//!   n = 3 + (j mod 4) * 2 is 3, 5, 7, 9; the n > 5 passes return len(t) + 1, the others return 1.
module Conf;

public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;

  public static method Main(): int
    var f: (string, int) -> Task<int> := async lambda(s0: string, n: int) => do
      var t := s0 + "x";
      var w := await Tick();
      if n > 5 then
        var g := lambda() => t.Length;
        var w2 := await Tick();
        return g() + w2;
      end if;
      return w;
    end;
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + f("zz" + j.ToString(), 3 + (j mod 4) * 2).Result;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
