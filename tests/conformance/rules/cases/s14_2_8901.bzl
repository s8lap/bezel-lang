//! case: s14_2_8901
//! doc: spec
//! section: 14.2
//! title: a nested class conforms through a member inherited from its base
//!   class, at depth 1 and 2
//! rule: Implementation may be direct (the class declares the matching
//!   members), inherited (a base class declares them), or
//!   compiler-generated (the implicit `Dispose`).
//! cites: 14.2, 11.2, 11.6
//! expect: run
//! output: 11
//!   11
//! issue: 10440
//! notes: Harvested from the rev-m17 review (corpus-candidates,
//!   nested_interface_via_inherited_base_member). Admitting control for the
//!   nested-type conformance walk added by the fixes of #10434 and #10440
//!   (on r30-c1): a nested type that conforms must still be admitted.
module Conf;
// trace: N1 and N2 list IShape and declare no Area, but their base class Base declares public Area(): int, which matches IShape.Area, so clause 1 (inherited implementation) makes each conform. Use(a) and Use(b) call Area through the interface and reach Base.Area: 11 and 11.

public interface IShape
  method Area(): int;
end IShape;

public class Base
  public constructor() end constructor;
  public method Area(): int => 11;
end Base;

public class Outer
  public class N1: Base, IShape
    public constructor() end constructor;
  end N1;
  public class Mid
    public class N2: Base, IShape
      public constructor() end constructor;
    end N2;
  end Mid;
end Outer;

public class Program
  public static method Use(s: IShape): int => s.Area();
  public static method Main()
    using var a := new Outer.N1();
    using var b := new Outer.Mid.N2();
    Console.WriteLine(Use(a).ToString());
    Console.WriteLine(Use(b).ToString());
  end Main;
end Program;
