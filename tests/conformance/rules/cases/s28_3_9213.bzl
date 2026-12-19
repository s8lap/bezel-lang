//! case: s28_3_9213
//! doc: spec
//! section: 28.3
//! title: a lambda capturing only a long local is capture-free and is admitted at a function-typed
//!   component
//! rule: At every set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted
//! cites: 28.3, 3.6, 28.9
//! expect: run
//! output: 1400
//! issue: 10804
//! notes: Harvested from the #10804 review (rev-m115, probe p12). The record component is declared at
//!   the bare type parameter T and the instantiation substitutes a function type: a set-erasing
//!   position (§28.3). A long holds no borrows (§3.6), so the capture contributes nothing to the
//!   closure's source set (§28.3 closure bullet) and the lambda counts as capture-free. Trace: y = 7 is
//!   read in each of 200 iterations: 1400.
module Conf;

public record R<T>
  public v: T;
  public constructor(v: T)
    this.v := v;
  end constructor;
end R;
public class C
  public static method Main()
    var tot := 0L;
    for var i in 0 ..< 200 do
      var y := 7L;
      var r := new R<() -> long>(lambda() => y);
      tot := tot + r.v();
    end for;
    Console.WriteLine(tot);
  end Main;
end C;
