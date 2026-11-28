//! case: l9_8_9632
//! doc: stdlib
//! section: 9.8
//! title: calling the Start property with arguments is rejected
//! rule: public readonly property Start: T?;
//! cites: 9.8, 22.6, 26.5
//! expect: reject
//! diagnostic: `Start` on `range` is an instance member
//! issue: 9605
//! notes: Harvested from the #9605 review (r43-rev-c216-9605, probes c.bzl and the Start arm). Start is a
//!   property with no parameter list, so a call that supplies an argument is a compile error (26.5 rule 1
//!   commits the lookup to the instance member; 22.6 arity filtering finds no candidate). The twin is
//!   l9_8_9630, which reads the property.
module Conf;

public class Program
  public static method Main()
    var r := 1..10;
    var e := r.Start(5);
    Console.WriteLine("compiled");
  end Main;
end Program;
