//! case: s11_6_8901
//! doc: spec
//! section: 11.6
//! title: a private nested class overriding and implementing an interface
//!   method and property is admitted
//! rule: Nested types may be `public`, `internal`, `protected`, or
//!   `private`
//! cites: 11.6, 12.5, 11.2, 23.3
//! expect: run
//! output: 6
//! issue: 10440
//! notes: Harvested from the rev-m17 review (corpus-candidates,
//!   nested_private_class_base_and_property_conform). Admitting control for
//!   the nested-type conformance walk added by the fixes of #10434 and
//!   #10440 (on r30-c1): a nested type that conforms must still be
//!   admitted.
module Conf;
// trace: P1 is a private nested class (the visibility keyword is required and private is admitted). It overrides Draw (1), declares public Area (2) and a block-form property Size (get 3) matching IShape's read-only property, so it conforms. Outer.Run is the enclosing class and may use P1: 1 + 2 + 3 = 6.

public interface IShape
  method Area(): int;
  readonly property Size: int;
end IShape;

public abstract class Base
  public abstract method Draw(): int;
end Base;

public class Outer
  private class P1: Base, IShape
    public constructor() end constructor;
    public override method Draw(): int => 1;
    public method Area(): int => 2;
    public property Size: int
      get => 3;
    end Size;
  end P1;
  public method Run(): int
    using var p := new P1();
    return p.Draw() + p.Area() + p.Size;
  end Run;
end Outer;

public class Program
  public static method Main()
    using var o := new Outer();
    Console.WriteLine(o.Run().ToString());
  end Main;
end Program;
