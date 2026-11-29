//! case: s26_5_9202
//! doc: spec
//! section: 26.5
//! title: a write to an instance property through a type alias name is rejected
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 27.6, 23.1
//! expect: reject
//! diagnostic: static members
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe rej_alias). The type name supplies only
//!   static members; Size is an instance property, so the write names no member (26.5 rule 2). Accepting
//!   twin: s26_5_9212.
module Conf;

public class Box
  public property Size: int;
end Box;

type BA := Box;

public class Program
  public static method Main()
    BA.Size := 3;
  end Main;
end Program;
