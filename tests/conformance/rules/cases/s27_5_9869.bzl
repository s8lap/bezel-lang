//! case: s27_5_9869
//! doc: spec
//! section: 27.5
//! title: a closure local stored through an IList<F> indexer is read back as that closure
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 28.11
//! expect: run
//! output: 20300
//! notes: Harvested from the #9839 review (r43-rev-c258-9839, probe i01_ilist). LEAK-ONLY: the fix stops a
//!   per-call closure leak, which a corpus run row cannot see, so this row pins the value only and is
//!   green on a build without the fix. Trace: n = j mod 4 cycles 0..3, 50 times each; w() = n + 100, so
//!   the per-call sum is 100+101+102+103 = 406 per cycle and 50 * 406 = 20300. The store h.L[0] := w
//!   replaces the slot and w stays callable. Total 20300.
module Conf;

public class Holder
  public owned L: IList<() -> int> := new Array<() -> int>();
end Holder;

public class Program
  public static method Use(n: int, h: Holder): int
    var w := lambda() => n + 100;
    if h.L.Count = 0 then
      h.L.Add(lambda() => 0);
    end if;
    h.L[0] := w;
    return w();
  end Use;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4, h);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
