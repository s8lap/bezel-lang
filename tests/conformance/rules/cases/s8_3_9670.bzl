//! case: s8_3_9670
//! doc: spec
//! section: 8.3
//! title: Equals and GetHashCode on a BinarySerializer follow the class default
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.1, 8.3, 28.9
//! expect: run
//! stdout: 200
//! issue: 9782
//! notes: Harvested from the #9782 review (r43-rev-c221-9782, probe the admitting twin of a_eq0, a_eq2,
//!   a_hash1 (modelled on s8_3_9630)). BinarySerializer is a class with no Equals or GetHashCode of its
//!   own (stdlib 2.15), so 8.3's class row applies: Equals is reference equality (d equals d, and d does
//!   not equal the distinct d2) and the hash is identity-based, stable for one object. Trace: all three
//!   conjuncts hold each pass, 200 passes print 200.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    var i := 0;
    var ok := 0;
    while i < 200 do
      using var d := new BinarySerializer();
      using var d2 := new BinarySerializer();
      if d.Equals(d) and not d.Equals(d2) and d.GetHashCode() = d.GetHashCode() then
        ok := ok + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok);
  end Main;
end Program;
