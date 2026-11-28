//! case: s11_8_9691
//! doc: spec
//! section: 11.8
//! title: an enum whose Make is an instance method does not supply the interface's static Make
//! rule: A conforming type declares `class Meters: INumber<Meters>` and supplies the static members with exact signatures
//! cites: 11.8, 10.5, 14.2
//! expect: reject
//! diagnostic: static
//! issue: 9496
//! notes: Harvested from the #9496 review (r43-rev-c229-9794, probe r5_enum_static_instance). The interface
//!   member is static; E's Make is an instance method, so the type does not supply the static member.
//!   Deletion test: dropping `: IMake` compiles. Admitting twin: s11_8_9692 (the same method static).
module Conf;

public interface IMake
  static method Make(): int;
end IMake;

public enum E: IMake
  A,
  B;

  public method Make(): int => 7;
end E;

public class Program
  public static method Main()
  end Main;
end Program;
