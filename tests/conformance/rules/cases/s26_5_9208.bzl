//! case: s26_5_9208
//! doc: spec
//! section: 26.5
//! title: a write to an instance property through its type name inside a lambda body is rejected
//! rule: the chain resolves against the type's nested types, enum constants and static members, declared or inherited
//! cites: 26.5, 27.6, 23.1
//! expect: reject
//! diagnostic: static members
//! notes: Harvested from the #9870 review (r43-rev-c300-9884, probe rej_lambda). The type name supplies only
//!   static members; Size is an instance property, so the write names no member (26.5 rule 2). Accepting
//!   twin: s26_5_9209.
module Conf;

public class Box
  public property Size: int;
end Box;

public class Program
  public static method Main()
    var f: () -> () := lambda() => do
      Box.Size := 1;
    end;
    f();
  end Main;
end Program;
