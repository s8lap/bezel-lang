//! case: s8_1_9670
//! doc: spec
//! section: 8.1
//! title: Equals called with no argument on a BinarySerializer is rejected
//! rule: public virtual method Equals(other: Object?): bool;
//! cites: 8.1, 8.3
//! expect: reject
//! diagnostic: equals
//! issue: 9782
//! notes: Harvested from the #9782 review (r43-rev-c221-9782, probe a_eq0). BinarySerializer is a class with
//!   no Equals of its own (stdlib 2.15), so it has Object's one Equals, which takes exactly one argument
//!   (8.1). A call with none matches no overload. Twin: s8_3_9670 (the one-argument call is accepted).
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new BinarySerializer();
    Console.WriteLine(d.Equals());
  end Main;
end Program;
