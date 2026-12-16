//! case: s27_6_9601
//! doc: spec
//! section: 27.6
//! title: a bare instance-method name returned as a function value is rejected
//! rule: is subject to the closure-escape rules above as if `obj` had been
//!   captured by an explicit lambda
//! cites: 27.6, 2.7, 28.9, 28.3.8
//! expect: reject
//! diagnostic: closure returned from the method captures the receiver
//! issue: 9216
//! notes: The rule is §28.3.8's closing paragraph: a method reference that
//!   binds an instance receiver "is subject to the closure-escape rules above
//!   as if `obj` had been captured by an explicit lambda", and the sink rule
//!   rejects a function value whose source set is non-empty from the
//!   enclosing method's return slot. The receiver's source is the caller
//!   (§28.3.4's producers table: "`this` | Borrowed (source: caller)"), so
//!   the returned reference is capture-bearing.
//!   fix #10510 (§27.6, §28.3.8, v0.361): this case's verdict changed with
//!   it — the LAMBDA twin (`return lambda(): int => Get();`) has been
//!   rejected since #6630, and the method-reference spelling now takes the
//!   same path. The accepting twin is the group bound to a LOCAL, which no
//!   sink reaches (s27_6_0003).
module Conf;

public class P
  public method Get(): int => 5;

  public method MakeF(): () -> int
    return Get;
  end MakeF;

  public method MakeG(): () -> int => Get;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 100 do
      var p := new P();
      var f := p.MakeF();
      var g := p.MakeG();
      var a := f();
      var b := g();
      total := total + a + b;
    end for;
    Console.WriteLine(total);
  end Main;
end P;
