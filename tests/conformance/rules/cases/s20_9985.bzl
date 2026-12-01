//! case: s20_9985
//! doc: spec
//! section: 20
//! title: an if expression over a subclass and its generic base class has the base class as its type
//! rule: the common type of branch types A and B is whichever of the two the other implicitly converts into — identical types trivially; [§5.1](#sec-implicit-conversions) widening (including constant narrowing); non-nullable `T` into `T?`; a subtype into its base class or implemented interface
//! cites: 20, 5.1
//! expect: run
//! output: 1
//!   2
//!   1
//!   2
//! issue: 9996
//! notes: Harvested from the #9996 review (rev-m27, probes a1_sub_base and a5_case; written fresh from
//!   20). The accepting twin of s20_9983, s20_9984 and s20_9986: Sub<int> converts into its base class
//!   Base<int>, so the common type is Base<int>. The case form folds its arms under the same rule (19
//!   intro), so the second pair of lines goes through a case expression with the same arm types.
module Conf;
// trace: k = 0 selects new Sub<int>(1), k = 1 selects new Base<int>(2); the type is Base<int> and V is 1 then 2.
// trace: the case expression over k gives the same values: 1 then 2

public class Base<T>
  public V: T;
  public constructor(v: T)
    V := v;
  end constructor;
end Base;

public class Sub<T>: Base<T>
  public constructor(v: T)
    base(v);
  end constructor;
end Sub;

public class Sib<T>: Base<T>
  public constructor(v: T)
    base(v);
  end constructor;
end Sib;

public class Program
  public static method Main()
    for var k in 0 ..< 2 do
      var v := (if k = 0 then new Sub<int>(1) else new Base<int>(2));
      Console.WriteLine(v.V.ToString());
      _ := v;
    end for;
    for var k in 0 ..< 2 do
      var w := (case k of 0 => new Sub<int>(1), _ => new Base<int>(2));
      Console.WriteLine(w.V.ToString());
      _ := w;
    end for;
  end Main;
end Program;
