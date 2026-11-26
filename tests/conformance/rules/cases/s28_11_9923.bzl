//! case: s28_11_9923
//! doc: spec
//! section: 28.11
//! title: an inline array literal assigned to a declared inline array reads back both elements
//! rule: stores the reference
//! cites: 28.11, 28.9, 15.4
//! expect: run
//! stdout: 6360
//! notes: Harvested from the #9361 review (r43-rev-m204-9361-ff1). Probe a03. t is s plus one character. Each
//!   pass adds len + (len + 1) twice = 4 x len + 2: 5960 + 400 = 6360. s is "hello" followed by i, so its
//!   length is 6 for i < 10, 7 for i < 100 and 8 for i < 200; over the 200 passes the lengths sum to
//!   1490.
module Conf;

public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "he" + "llo" + i.ToString();
      var t := s + "x";
      var outer: [2]string;
      outer := [s, t];
      total := total + s.Length + t.Length + outer[0].Length + outer[1].Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
