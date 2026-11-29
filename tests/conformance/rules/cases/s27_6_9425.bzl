//! case: s27_6_9425
//! doc: spec
//! section: 27.6
//! title: string.Length and DateTime.Year formed as getters and passed to Select over 200 iterations
//! rule: A property reference produces the getter; its type is `(Receiver) -> PropertyType` for
//!   instance properties
//! cites: 27.6, 27.7
//! expect: run
//! output: 1200
//! notes: Harvested from the #9811 review (r43-rev-c271b-9811, probe q02), the issue's own repro. Per
//!   pass: lengths 2 + 3 = 5 from ["ab", "cde"], and 2001 - 2000 = 1 from the one DateTime; 6 per
//!   pass, 200 passes, 1200. Base: rejected. Green on staging (fix #9811).
module Conf;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var names: Array<string> := ["ab", "cde"];
      for var n in names.Select(string.Length) do
        t += n;
      end;
      var ds: Array<DateTime> := [new DateTime(2001, 1, 1)];
      for var y in ds.Select(DateTime.Year) do
        t += y - 2000;
      end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
