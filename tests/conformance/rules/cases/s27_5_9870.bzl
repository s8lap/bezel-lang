//! case: s27_5_9870
//! doc: spec
//! section: 27.5
//! title: a closure local stored into a local Array<F> element is read back as that closure
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! output: 40600
//! notes: Harvested from the #9839 review (r43-rev-c258-9839, probe i04_local_array). LEAK-ONLY: the fix stops
//!   a per-call closure leak, which a corpus run row cannot see, so this row pins the value only and is
//!   green on a build without the fix. Trace: n = j mod 4 cycles 0..3, 50 times each; w() = n + 100, so
//!   the per-call sum is 100+101+102+103 = 406 per cycle and 50 * 406 = 20300. a[0]() is w, so each call
//!   returns 2 * (n + 100); 2 * 20300 = 40600.
module Conf;

public class Program
  public static method Use(n: int): int
    var w := lambda() => n + 100;
    var a := new Array<() -> int>();
    a.Add(lambda() => 0);
    a[0] := w;
    return a[0]() + w();
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
