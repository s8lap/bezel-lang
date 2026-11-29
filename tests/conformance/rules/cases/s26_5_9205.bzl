//! case: s26_5_9205
//! doc: spec
//! section: 26.5
//! title: an increment of an instance property through a generic type name is rejected
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 27.6, 23.1
//! expect: reject
//! diagnostic: static members
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe rej_generic_inc). The type name supplies
//!   only static members; Size is an instance property, so the write names no member (26.5 rule 2).
//!   Accepting twin: s26_5_9209.
module Conf;

public class G<T>
  public property Size: int;
end G;

public class Program
  public static method Main()
    G<int>.Size++;
  end Main;
end Program;
