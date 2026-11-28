//! case: s27_5_9871
//! doc: spec
//! section: 27.5
//! title: a closure stored into a field Array<F> element then returned stays callable until overwritten
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! output: 40600
//!   1
//! notes: Harvested from the #9839 review (r43-rev-c258-9839, probe i05_overwrite_then_return). LEAK-ONLY: the
//!   fix stops a per-call closure leak, which a corpus run row cannot see, so this row pins the value
//!   only and is green on a build without the fix. Trace: n = j mod 4 cycles 0..3, 50 times each; w() = n
//!   + 100, so the per-call sum is 100+101+102+103 = 406 per cycle and 50 * 406 = 20300. f() and h.A[0]()
//!   are both w, so each iteration adds 2 * (n + 100): 40600. The final overwrite makes h.A[0]() return
//!   1.
module Conf;

public class Holder
  public owned A: Array<() -> int> := new Array<() -> int>();
end Holder;

public class Program
  public static method Mk(n: int, h: Holder): () -> int
    var w := lambda() => n + 100;
    h.A[0] := w;
    return w;
  end Mk;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    h.A.Add(lambda() => 0);
    for var j in 0 ..< 200 do
      var f := Mk(j mod 4, h);
      total := total + f() + h.A[0]();
    end for;
    h.A[0] := lambda() => 1;
    Console.WriteLine(total);
    Console.WriteLine(h.A[0]());
    return 0;
  end Main;
end Program;
