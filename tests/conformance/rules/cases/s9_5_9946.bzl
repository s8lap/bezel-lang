//! case: s9_5_9946
//! doc: spec
//! section: 9.5
//! title: with(Source := other) on an ArraySpan views the replacement array
//! rule: All other fields keep their values from the source record.
//! cites: 9.5, 4.15
//! expect: run
//! output: 5 1 1
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, b08-style source replacement; accepting twin of
//!   s9_5_9943). Source is the first positional component of ArraySpan<T> (stdlib 4.15). Trace: a = [1],
//!   a2 = [5]; `t` keeps Start 0 and Length 1 and views a2, so t[0] = 5; the source span still reads a.
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>();
    var a2 := new Array<int>();
    a.Add(1);
    a2.Add(5);
    var s := a.AsSpan();
    var t := s with(Source := a2);
    Console.WriteLine($"{t[0]} {s[0]} {t.Length}");
  end Main;
end Program;
