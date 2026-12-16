//! case: l2_8_6102
//! doc: stdlib
//! section: 2.8
//! title: CompareTo on a narrowed decimal? receiver returns the payload ordering
//! rule: `a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a positive number
//!   if `a > b`.
//! cites: 2.8, 7.4, 4.4
//! expect: run
//! output: True
//!   True
//!   True
//! notes: Pins #10683: the narrowed nullable receiver is read as its payload.
module Conf;
public class Program
  public static method Main()
    var d: decimal? := 1.5m;
    var x: decimal := 2.5m;
    if d <> null then
      Console.WriteLine(d.CompareTo(x) < 0);
      Console.WriteLine(d.CompareTo(d) = 0);
    end if;
    var e: decimal? := 3.5m;
    if e <> null then
      Console.WriteLine(e.CompareTo(x) > 0);
    end if;
  end Main;
end Program;
