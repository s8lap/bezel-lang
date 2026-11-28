//! case: s27_5_9872
//! doc: spec
//! section: 27.5
//! title: a closure stored into two Array<F> slots and copied element to element reads back as that closure
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! output: 60900
//! notes: Harvested from the #9839 review (r43-rev-c258-9839, probe i06_two_slots). LEAK-ONLY: the fix stops a
//!   per-call closure leak, which a corpus run row cannot see, so this row pins the value only and is
//!   green on a build without the fix. Trace: n = j mod 4 cycles 0..3, 50 times each; w() = n + 100, so
//!   the per-call sum is 100+101+102+103 = 406 per cycle and 50 * 406 = 20300. All three reads are w (the
//!   element copy stores the same closure), so each call returns 3 * (n + 100); 3 * 20300 = 60900.
module Conf;

public class Holder
  public owned A: Array<() -> int> := new Array<() -> int>();
end Holder;

public class Program
  public static method Use(n: int, h: Holder): int
    var w := lambda() => n + 100;
    h.A[0] := w;
    h.A[1] := w;
    h.A[0] := h.A[1];
    return w() + h.A[0]() + h.A[1]();
  end Use;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    h.A.Add(lambda() => 0);
    h.A.Add(lambda() => 0);
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4, h);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
