//! case: s28_3_9211
//! doc: spec
//! section: 28.3
//! title: one capture-free lambda stored in two function-typed components of a generic record is
//!   admitted
//! rule: At every set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted
//! cites: 28.3, 28.9, 9.7
//! expect: run
//! output: 2000
//! issue: 10804
//! notes: Harvested from the #10804 review (rev-m115, probe p25). The record component is declared at
//!   the bare type parameter T and the instantiation substitutes a function type: a set-erasing
//!   position (§28.3). Trace: the constructor stores its single argument in both components; each
//!   iteration adds 5 + 5, so 200 iterations total 2000.
module Conf;

public record R2<T>
  public a: T;
  public b: T;
  public constructor(a: T)
    this.a := a;
    this.b := a;
  end constructor;
end R2;
public class C
  public static method Main()
    var tot := 0L;
    for var i in 0 ..< 200 do
      var r := new R2<() -> long>(lambda() => 5L);
      tot := tot + r.a() + r.b();
    end for;
    Console.WriteLine(tot);
  end Main;
end C;
