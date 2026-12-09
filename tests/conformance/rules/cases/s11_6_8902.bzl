//! case: s11_6_8902
//! doc: spec
//! section: 11.6
//! title: a class nested in a method-local record that overrides and
//!   implements is admitted
//! rule: A local record's own body may itself contain §11.6 nested member
//!   types, which follow their own rules.
//! cites: 11.6, 21.10, 12.5, 11.2
//! expect: run
//! output: 13
//! issue: 10434
//! notes: Harvested from the rev-m17 review (corpus-candidates,
//!   nested_in_local_record_conforms). Admitting control for the
//!   nested-type conformance walk added by the fixes of #10434 and #10440
//!   (on r30-c1): a nested type that conforms must still be admitted.
module Conf;
// trace: The local record Loc declares a nested member class In that overrides Draw (6) and implements Area (7); it follows the ordinary nested-type rules and conforms. x.Draw() + x.Area() = 13.

public interface IShape
  method Area(): int;
end IShape;

public abstract class Base
  public abstract method Draw(): int;
end Base;

public class Program
  public static method Main()
    record Loc(V: int)
      public class In: Base, IShape
        public constructor() end constructor;
        public override method Draw(): int => 6;
        public method Area(): int => 7;
      end In;
    end Loc;
    using var x := new Loc.In();
    Console.WriteLine((x.Draw() + x.Area()).ToString());
  end Main;
end Program;
