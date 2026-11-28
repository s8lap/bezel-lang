//! case: s8_5_9632
//! doc: spec
//! section: 8.5
//! title: an explicit ToString on a serializer handle equals the interpolation hole's rendering
//! rule: `ToString` is invoked implicitly inside string interpolation
//! cites: 8.1, 8.5, 28.9
//! expect: run
//! stdout: 200
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, rows comparing the spellings against each
//!   other). 8.5: interpolation invokes ToString, so an explicit d.ToString() and the hole `$"{d}"`
//!   render the same text, whatever that text is (the comparison does not pin it; #9780 is open on the
//!   text). Both handles declare no ToString (stdlib 2.15). Trace: every pass is equal, 200 passes print
//!   200.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    var i := 0;
    var ok := 0;
    while i < 200 do
      using var d := new JsonDeserializer("1");
      using var b := new BinarySerializer();
      if d.ToString() = $"{d}" and b.ToString() = $"{b}" then
        ok := ok + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok);
  end Main;
end Program;
