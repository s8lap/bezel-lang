//! case: s26_5_9204
//! doc: spec
//! section: 26.5
//! title: a write to an instance property of a nested class through the qualified type name is rejected
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 27.6, 23.1
//! expect: reject
//! diagnostic: static members
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe rej_nested). The type name supplies only
//!   static members; Size is an instance property, so the write names no member (26.5 rule 2). Accepting
//!   twin: s26_5_9211.
module Conf;

public class Outer
  public class Inner
    public property Size: int;
  end Inner;
end Outer;

public class Program
  public static method Main()
    Outer.Inner.Size := 3;
  end Main;
end Program;
