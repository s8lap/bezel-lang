//! case: s11_8_9690
//! doc: spec
//! section: 11.8
//! title: an enum listing an interface with a static member and no static witness is rejected
//! rule: A conforming type declares `class Meters: INumber<Meters>` and supplies the static members with exact signatures
//! cites: 11.8, 10.5, 14.2
//! expect: reject
//! diagnostic: static
//! issue: 9496
//! notes: Harvested from the #9496 review (r43-rev-c229-9794, probe r4_enum_static_missing). IMake declares
//!   static Make; E lists it and declares nothing, so the static member is not supplied. Deletion test:
//!   dropping `: IMake` compiles. Admitting twin: s11_8_9692.
module Conf;

public interface IMake
  static method Make(): int;
end IMake;

public enum E: IMake
  A,
  B;
end E;

public class Program
  public static method Main()
  end Main;
end Program;
