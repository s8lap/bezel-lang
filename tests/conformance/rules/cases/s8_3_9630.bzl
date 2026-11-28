//! case: s8_3_9630
//! doc: spec
//! section: 8.3
//! title: Equals and GetHashCode on a deserializer handle follow the class default
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.1, 8.3, 28.9
//! expect: run
//! stdout: 200
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, probe p3_equals_hash). JsonDeserializer is a
//!   class with no Equals or GetHashCode of its own (stdlib 2.15), so 8.3's class row applies: Equals is
//!   reference equality (d equals d, and d does not equal the distinct d2 over the same input) and the
//!   hash is identity-based, stable for one object. Trace: all three conjuncts hold each pass, 200 passes
//!   print 200.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    var i := 0;
    var ok := 0;
    while i < 200 do
      using var d := new JsonDeserializer("1");
      using var d2 := new JsonDeserializer("1");
      if d.Equals(d) and not d.Equals(d2) and d.GetHashCode() = d.GetHashCode() then
        ok := ok + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok);
  end Main;
end Program;
