//! case: s2_7_9712
//! doc: spec
//! section: 2.7
//! title: a local named DateTime holding a DateTime reads its instance property as member access
//! rule: If it resolves to a *value* (a local, field, or property), the chain is member access.
//! cites: 2.7, 2.3, stdlib 2.5
//! expect: run
//! stdout: 2024
//! notes: Twin of s2_7_9711 with the head spelled exactly like the built-in type that has the instance
//!   property Year (the shape #9541 refuses when the head is the TYPE). Added by the h61 harvest lane
//!   as the DateTime-headed boundary of the reviewer's s08 probe.
module Conf;

public class Program
  public static method Main()
    var d := new DateTime(2024, 3, 15);
    var DateTime := d;
    Console.WriteLine(DateTime.Year);
  end Main;
end Program;
