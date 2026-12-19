//! case: s28_3_9216
//! doc: spec
//! section: 28.3
//! title: a function-typed parameter passed to a function-typed record component is rejected
//! rule: At every set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted
//! cites: 28.3, 28.9, 3.6
//! expect: reject
//! diagnostic: function value carries captured borrow(s) and may not be passed where the parameter is
//!   declared at a bare type parameter
//! issue: 10804
//! notes: Harvested from the #10804 review (rev-m115, probe p04). The record component is declared at
//!   the bare type parameter T and the instantiation substitutes a function type: a set-erasing
//!   position (§28.3). The parameter f is a function value whose source set is not empty (it comes from
//!   the caller), so storing it in the component is rejected at the constructor call inside Use.
module Conf;

public record R<T>
  public v: T;
  public constructor(v: T)
    this.v := v;
  end constructor;
end R;
public class C
  public static method Use(f: () -> long): long
    var r := new R<() -> long>(f);
    return r.v();
  end Use;
  public static method Main()
    var tot := 0L;
    for var i in 0 ..< 200 do
      tot := tot + Use(lambda() => 5L);
    end for;
    Console.WriteLine(tot);
  end Main;
end C;
