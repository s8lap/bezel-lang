//! case: s28_3_9212
//! doc: spec
//! section: 28.3
//! title: a record local holding a capture-free lambda and reassigned in a loop reads the latest one
//! rule: At every set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted
//! cites: 28.3, 28.7, 28.9
//! expect: run
//! output: 1005
//! issue: 10804
//! notes: Harvested from the #10804 review (rev-m115, probe p31). The record component is declared at
//!   the bare type parameter T and the instantiation substitutes a function type: a set-erasing
//!   position (§28.3). Trace: r starts with a lambda returning 1 and is reassigned 200 times to a
//!   lambda returning 5; each iteration adds 5 (1000) and the final r.v() adds 5: 1005.
module Conf;

public record R<T>
  public v: T;
  public constructor(v: T)
    this.v := v;
  end constructor;
end R;
public class C
  public static method Main()
    var r := new R<() -> long>(lambda() => 1L);
    var tot := 0L;
    for var i in 0 ..< 200 do
      r := new R<() -> long>(lambda() => 5L);
      tot := tot + r.v();
    end for;
    Console.WriteLine(tot + r.v());
  end Main;
end C;
