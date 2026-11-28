//! case: s8_3_9692
//! doc: spec
//! section: 8.3
//! title: Equals and GetHashCode on JsonDeserializer handles follow the class default
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.1, 8.3, 28.9
//! expect: run
//! output: True
//!   False
//!   True
//! issue: 9793
//! notes: Harvested from the #9793 review (r43-rev-c228-9793, probes p22_hash and p20_stmt, rewritten
//!   smaller). JsonDeserializer declares no Equals or GetHashCode (stdlib 2.15), so the class row of 8.3
//!   applies to it as to the serializers. The constructor over a string is the convenience form of stdlib
//!   2.15.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var a := new JsonDeserializer("2");
    using var b := new JsonDeserializer("2");
    Console.WriteLine(a.Equals(a));
    Console.WriteLine(a.Equals(b));
    Console.WriteLine(a.GetHashCode() = a.GetHashCode());
  end Main;
end Program;
