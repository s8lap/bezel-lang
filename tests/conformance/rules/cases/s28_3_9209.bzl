//! case: s28_3_9209
//! doc: spec
//! section: 28.3
//! title: a capture-free lambda stored in a generic record's function-typed component is admitted and
//!   callable
//! rule: At every set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted
//! cites: 28.3, 28.9, 9.7
//! expect: run
//! output: 1000
//! issue: 10804
//! notes: Harvested from the #10804 review (rev-m115, probe p02). The record component is declared at
//!   the bare type parameter T and the instantiation substitutes a function type: a set-erasing
//!   position (§28.3). Trace: the lambda is capture-free, so it is admitted at the component; each of
//!   200 iterations calls r.v() = 5, so the total is 1000.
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
      var r := new R<() -> long>(lambda() => 5L);
      tot := tot + r.v();
    end for;
    Console.WriteLine(tot);
  end Main;
end C;
