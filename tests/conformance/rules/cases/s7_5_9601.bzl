//! case: s7_5_9601
//! doc: spec
//! section: 7.5
//! title: a null-conditional read of an inherited field types it at the permuted base
//!   instantiation
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 14.1, 12.8
//! expect: run
//! output: dq 7
//!   leaf 2.5
//! notes: Harvested from rev-m106 (a4_inherit_permuted; #10503). Derived<P, Q> lists Base<Q, P>,
//!   so the inherited x is typed at Q and y at P.
module Conf;
// trace: new Derived<int, string>(7, "dq") has P := int, Q := string; it chains base(q, p) =
//   base("dq", 7) into Base<string, int>, whose x: A := string and y: B := int. qd?.x is "dq"
//   and qd?.y is 7, qd non-null so the access is performed; line one is dq 7. Leaf:
//   Base<string, double> with base("leaf", 2.5), so x is "leaf" and y renders 2.5 (shortest
//   round-trip form). Line two is leaf 2.5.
public class Base<A, B>
  public x: A;
  public y: B;
  public constructor(p: A, q: B) x := p; y := q; end constructor;
end Base;
public class Derived<P, Q>: Base<Q, P>
  public constructor(p: P, q: Q) base(q, p); end constructor;
end Derived;
public class Leaf: Base<string, double>
  public constructor() base("leaf", 2.5); end constructor;
end Leaf;
public class Program
  public static method Main()
    using var d := new Derived<int, string>(7, "dq");
    using var l := new Leaf();
    var qd: Derived<int, string>? := d;
    var ql: Leaf? := l;
    Console.WriteLine($"{qd?.x} {qd?.y}");
    Console.WriteLine($"{ql?.x} {ql?.y}");
  end Main;
end Program;
