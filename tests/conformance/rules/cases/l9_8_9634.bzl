//! case: l9_8_9634
//! doc: stdlib
//! section: 9.8
//! title: calling the IsEmpty property with arguments is rejected
//! rule: true if the range contains no values
//! cites: 9.8, 22.6, 26.5
//! expect: reject
//! diagnostic: `IsEmpty` on `range` is an instance member
//! issue: 9605
//! notes: Harvested from the #9605 review (r43-rev-c216-9605, probes c.bzl and the IsEmpty arm). IsEmpty is a
//!   property with no parameter list, so a call that supplies arguments is a compile error (26.5 rule 1
//!   commits the lookup to the instance member; 22.6 arity filtering finds no candidate). The twin is
//!   l9_8_9630, which reads the property.
module Conf;

public class Program
  public static method Main()
    var r := 1..10;
    var e := r.IsEmpty(1, 2);
    Console.WriteLine("compiled");
  end Main;
end Program;
