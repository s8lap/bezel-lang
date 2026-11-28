//! case: s27_6_9712
//! doc: spec
//! section: 27.6
//! title: a compound assignment through a type path naming StringBuilder.Length is rejected
//! rule: Whether the property also has a setter is irrelevant; setter references are not supported.
//! cites: 27.6, 26.5, 23.3, stdlib 3.1
//! expect: reject
//! diagnostic: no static
//! notes: Harvested from the #9541 review (r43-rev-c238-9541, probe r06). StringBuilder.Length is an
//!   instance property (stdlib 3.1: public readonly property Length: int), so `StringBuilder.Length
//!   += 1` has no storage location to read-modify-write. Green on staging (fix #9541).
module Conf;

public class Program
  public static method Main(): int
    StringBuilder.Length += 1;
    return 0;
  end Main;
end Program;
