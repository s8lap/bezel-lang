//! case: s28_11_9928
//! doc: spec
//! section: 28.11
//! title: an inline array literal assigned inside a nested block reads back after the string's scope ends
//! rule: reference out
//! cites: 28.11, 28.9, 15.4
//! expect: run
//! stdout: 2980
//! notes: Harvested from the #9361 review (r43-rev-m204-9361-ff1). Probe a11, looped. The element is read
//!   after u goes out of scope; each pass adds len twice: 2980. (The loop's own s is unused here.) s is
//!   "hello" followed by i, so its length is 6 for i < 10, 7 for i < 100 and 8 for i < 200; over the 200
//!   passes the lengths sum to 1490.
module Conf;

public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "he" + "llo" + i.ToString();
      var outer: [1]string;
      do
        var u := "he" + "llo" + i.ToString();
        outer := [u];
        total := total + u.Length;
      end;
      total := total + outer[0].Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
