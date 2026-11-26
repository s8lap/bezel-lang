//! case: s9_5_9948
//! doc: spec
//! section: 9.5
//! title: with on a ReadOnlyStringSpan replaces Start, Length and Source of a string span
//! rule: All other fields keep their values from the source record.
//! cites: 9.5, stdlib 3.3
//! expect: run
//! output: 5 6 xy
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p17_string_span). ReadOnlyStringSpan(Source: string,
//!   Start: int, Length: int) is a positional record (stdlib 3.3). Trace: `str.AsSpan()` is the whole
//!   string; t replaces Start and Length (6, 5); u replaces only Source, so u.Source is "xy".
module Conf;

public class Program
  public static method Main()
    var str := "hello world";
    var s := str.AsSpan();
    var t := s with(Start := 6, Length := 5);
    var u := s with(Source := "xy");
    Console.WriteLine($"{t.Length} {t.Start} {u.Source}");
  end Main;
end Program;
