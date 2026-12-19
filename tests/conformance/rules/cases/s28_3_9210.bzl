//! case: s28_3_9210
//! doc: spec
//! section: 28.3
//! title: two capture-free lambdas in two function-typed components of a generic record are both
//!   admitted
//! rule: At every set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted
//! cites: 28.3, 28.9, 9.7
//! expect: run
//! output: 2400
//! issue: 10804
//! notes: Harvested from the #10804 review (rev-m115, probe p24). The record component is declared at
//!   the bare type parameter T and the instantiation substitutes a function type: a set-erasing
//!   position (§28.3). Trace: each iteration contributes 5 + 6 + 1 = 12 (components a, b and the long
//!   n), so 200 iterations total 2400.
module Conf;

public record R2<T>
  public a: T;
  public b: T;
  public n: long;
  public constructor(a: T, b: T, n: long)
    this.a := a;
    this.b := b;
    this.n := n;
  end constructor;
end R2;
public class C
  public static method Main()
    var tot := 0L;
    for var i in 0 ..< 200 do
      var r := new R2<() -> long>(lambda() => 5L, lambda() => 6L, 1L);
      tot := tot + r.a() + r.b() + r.n;
    end for;
    Console.WriteLine(tot);
  end Main;
end C;
