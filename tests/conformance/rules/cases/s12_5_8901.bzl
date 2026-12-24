//! case: s12_5_8901
//! doc: spec
//! section: 12.5
//! title: nested abstract classes leave abstract members open for concrete
//!   subclasses
//! rule: An abstract class need not override every abstract member of its
//!   base.
//! cites: 12.5, 11.2, 11.6
//! expect: run
//! output: 8
//!   5
//! issue: 10434
//! notes: Harvested from the rev-m17 review (corpus-candidates,
//!   nested_abstract_chain_leaves_members_open). Admitting control for the
//!   nested-type conformance walk added by the fixes of #10434 and #10440
//!   (on r30-c1): a nested type that conforms must still be admitted.
//!   v0.377 (#11330): AI declares the member of the interface it lists.
module Conf;
// trace: A1, AI and M1 are abstract nested classes that leave members open: A1 leaves the inherited Base.Draw, which section 12.5 excuses, and AI declares IShape.Area abstract, which section 11.2 requires of a class that lists the interface. A2 is concrete and overrides Draw, so Twice() = Draw() * 2 = 8. M2 is concrete and overrides Area, so m.Area() = 5. Output 8 then 5.

public interface IShape
  method Area(): int;
end IShape;

public abstract class Base
  public abstract method Draw(): int;
  public method Twice(): int => Draw() * 2;
end Base;

public class Outer
  public abstract class A1: Base
  end A1;
  public class A2: A1
    public constructor() end constructor;
    public override method Draw(): int => 4;
  end A2;
  public abstract class AI: IShape
    public abstract method Area(): int;
  end AI;
  public class Mid
    public abstract class M1: AI
    end M1;
    public class M2: M1
      public constructor() end constructor;
      public override method Area(): int => 5;
    end M2;
  end Mid;
end Outer;

public class Program
  public static method Main()
    using var a := new Outer.A2();
    using var m := new Outer.Mid.M2();
    Console.WriteLine(a.Twice().ToString());
    Console.WriteLine(m.Area().ToString());
  end Main;
end Program;
