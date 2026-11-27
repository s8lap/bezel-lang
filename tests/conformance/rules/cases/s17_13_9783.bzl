//! case: s17_13_9783
//! doc: spec
//! section: 17.13
//! title: a string local discarded and then returned is still the returned value
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 28.9
//! expect: run
//! stdout: 690
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe p3_captured_nullable_return, RetS).
//!   RetS discards s and returns it. The length of "r" + i summed over i in 0..199 is 200 + 10 * 1
//!   + 90 * 2 + 100 * 3 = 690. Leak-only on base.
module Conf;

public class Program
  public static method RetS(k: int): string
    var s := "r" + k.ToString();
    _ := s;
    return s;
  end RetS;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.RetS(i).Length;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
