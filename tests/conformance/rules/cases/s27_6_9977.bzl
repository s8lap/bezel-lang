//! case: s27_6_9977
//! doc: spec
//! section: 27.6
//! title: a compound assignment through the keyword type path string.Length is rejected
//! rule: Whether the property also has a setter is irrelevant; setter references are not supported.
//! cites: 27.6, 3.4, 26.5, stdlib 9.6
//! expect: reject
//! diagnostic: no static
//! notes: Moved from the #9811 gtest suite (fix-forward 1 of r43-c271-9811). `string` aliases
//!   System.String (3.4), whose Length is an instance property. Through the type name it can only
//!   be the 27.6 formation of the getter, which has no setter reference and is no storage location,
//!   so `+=` has nothing to read-modify-write. Green on staging; the first #9811 commit admitted it.
module Conf;

public class Program
  public static method Main(): int
    string.Length += 1;
    return 0;
  end Main;
end Program;
