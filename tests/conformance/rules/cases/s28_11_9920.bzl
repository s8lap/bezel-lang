//! case: s28_11_9920
//! doc: spec
//! section: 28.11
//! title: an inline array literal of one string twice, bound by declaration, reads back both elements
//! rule: stores the reference
//! cites: 28.11, 28.9, 15.4
//! expect: run
//! output: 2980
//! notes: Harvested from the #9361 review (r43-rev-m204-9361-ff1). Probe a02. Each pass adds 2 x len: 2 x 1490
//!   = 2980. s is "hello" followed by i, so its length is 6 for i < 10, 7 for i < 100 and 8 for i < 200;
//!   over the 200 passes the lengths sum to 1490.
module Conf;

public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "he" + "llo" + i.ToString();
      var outer: [2]string := [s, s];
      total := total + outer[0].Length + outer[1].Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
