//! case: s28_11_9927
//! doc: spec
//! section: 28.11
//! title: an inline array literal returned from a method reads back after the locals are gone
//! rule: reference out
//! cites: 28.11, 28.9, 15.4
//! expect: run
//! stdout: 3180
//! notes: Harvested from the #9361 review (r43-rev-m204-9361-ff1). Probe a10. The returned pair is s and s
//!   plus one character: 2 x len + 1 per pass: 2980 + 200 = 3180. (The loop's own s is unused here.) s is
//!   "hello" followed by i, so its length is 6 for i < 10, 7 for i < 100 and 8 for i < 200; over the 200
//!   passes the lengths sum to 1490.
module Conf;

public class Program
  static method Mk(i: int): [2]string
    var s := "he" + "llo" + i.ToString();
    var t := s + "x";
    return [s, t];
  end Mk;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "he" + "llo" + i.ToString();
      var r := Program.Mk(i);
      total := total + r[0].Length + r[1].Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
