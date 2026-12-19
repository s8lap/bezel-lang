//! case: s28_3_9215
//! doc: spec
//! section: 28.3
//! title: a lambda capturing a class-instance local is rejected at a function-typed record component
//! rule: At every set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted
//! cites: 28.3, 28.9, 3.6
//! expect: reject
//! diagnostic: function value carries captured borrow(s) and may not be passed where the parameter is
//!   declared at a bare type parameter
//! issue: 10804
//! notes: Harvested from the #10804 review (rev-m115, probe p14). The record component is declared at
//!   the bare type parameter T and the instantiation substitutes a function type: a set-erasing
//!   position (§28.3). The lambda captures o, a class instance borrowed by the closure, so its source
//!   set is non-empty and the constructor call is rejected.
module Conf;

public class Foo
  public x: long;
  public constructor(x: long) this.x := x; end constructor;
end Foo;
public record R<T>
  public v: T;
  public constructor(v: T)
    this.v := v;
  end constructor;
end R;
public class C
  public static method Main()
    var n := 0L;
    for var i in 0 ..< 200 do
      var o := new Foo(3L);
      var r := new R<() -> long>(lambda() => o.x);
      n := n + r.v();
    end for;
    Console.WriteLine(n);
  end Main;
end C;
