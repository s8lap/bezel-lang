//! case: s8_1_9671
//! doc: spec
//! section: 8.1
//! title: Equals called with two arguments on a BinarySerializer is rejected
//! rule: public virtual method Equals(other: Object?): bool;
//! cites: 8.1, 8.3
//! expect: reject
//! diagnostic: equals
//! issue: 9782
//! notes: Harvested from the #9782 review (r43-rev-c221-9782, probe a_eq2). BinarySerializer has Object's one
//!   Equals, which takes exactly one argument (8.1). A call with two matches no overload (Object declares
//!   no two-argument Equals; only the static ReferenceEquals takes two). Twin: s8_3_9670.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new BinarySerializer();
    Console.WriteLine(d.Equals(d, d));
  end Main;
end Program;
