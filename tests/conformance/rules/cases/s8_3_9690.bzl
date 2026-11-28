//! case: s8_3_9690
//! doc: spec
//! section: 8.3
//! title: Equals(5) on a JsonSerializer and on a BinarySerializer is False and the hash is stable
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.1, 8.3, 8.6
//! expect: run
//! output: False
//!   False
//!   True
//! issue: 9793
//! notes: Harvested from the #9793 review (r43-rev-c228-9793, probe p12_value). JsonSerializer and
//!   BinarySerializer are classes that declare no Equals of their own (stdlib 2.15 lists only ToString on
//!   JsonSerializer), so 8.3's class row applies: Equals is reference equality, GetHashCode is identity-
//!   based. The argument 5 is boxed to Object? (8.6) into a fresh box, which is not the serializer, so
//!   both calls are False; one object's identity hash is stable within a run (8.3).
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var j := new JsonSerializer();
    using var b := new BinarySerializer();
    Console.WriteLine(j.Equals(5));
    Console.WriteLine(b.Equals(5));
    Console.WriteLine(j.GetHashCode() = j.GetHashCode());
  end Main;
end Program;
