//! case: s8_5_9630
//! doc: spec
//! section: 8.5
//! title: ToString on a JsonDeserializer bound to a local renders a non-empty qualified name
//! rule: For classes: the type's **qualified name**
//! cites: 8.1, 8.5, 28.9
//! expect: run
//! stdout: 200
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, probe p1_tostring_bound). JsonDeserializer is an
//!   ordinary class that declares no ToString (stdlib 2.15), so it takes the 8.5 class default, a
//!   qualified name, which is never empty. The assertion is text-independent on purpose (#9780 is open on
//!   the exact text). Trace: every pass counts one, 200 passes print 200.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    var i := 0;
    var ok := 0;
    while i < 200 do
      using var d := new JsonDeserializer("1");
      var s := d.ToString();
      if s.Length > 0 then
        ok := ok + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok);
  end Main;
end Program;
