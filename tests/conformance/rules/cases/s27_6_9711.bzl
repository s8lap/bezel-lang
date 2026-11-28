//! case: s27_6_9711
//! doc: spec
//! section: 27.6
//! title: a type path naming a built-in instance property is not an assignment target (DateTime.Ticks)
//! rule: Whether the property also has a setter is irrelevant; setter references are not supported.
//! cites: 27.6, 26.5, 23.3, stdlib 2.5
//! expect: reject
//! diagnostic: no static
//! notes: Harvested from the #9541 review (r43-rev-c238-9541, probe r02). DateTime.Ticks is an instance
//!   property (stdlib 2.5: public readonly property Ticks: long). Through the type name it can only
//!   be the 27.6 formation of the getter, which is no storage location and has no setter reference,
//!   so the store is refused. Green on staging (fix #9541); the sibling formation READ spellings are
//!   legal and are not harvested (#9811).
module Conf;

public class Program
  public static method Main(): int
    DateTime.Ticks := 5;
    return 0;
  end Main;
end Program;
