//! case: s8_1_9672
//! doc: spec
//! section: 8.1
//! title: GetHashCode called with an argument on a BinarySerializer is rejected
//! rule: public virtual method GetHashCode(): int;
//! cites: 8.1, 8.3
//! expect: reject
//! diagnostic: gethashcode
//! issue: 9782
//! notes: Harvested from the #9782 review (r43-rev-c221-9782, probe a_hash1). BinarySerializer has Object's
//!   GetHashCode, which takes no argument (8.1). A call with one matches no overload. Twin: s8_3_9670
//!   (the no-argument call is accepted).
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new BinarySerializer();
    Console.WriteLine(d.GetHashCode(1));
  end Main;
end Program;
