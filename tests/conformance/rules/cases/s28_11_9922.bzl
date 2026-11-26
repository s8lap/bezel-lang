//! case: s28_11_9922
//! doc: spec
//! section: 28.11
//! title: a collection literal passed to a borrowed and an owned Array parameter keeps the string readable
//! rule: stores the reference
//! cites: 28.11, 28.9, 15.4
//! expect: run
//! stdout: 5960
//! notes: Harvested from the #9361 review (r43-rev-m204-9361-ff1). Probe a14. Each pass adds 4 x len: 4 x 1490
//!   = 5960. s is "hello" followed by i, so its length is 6 for i < 10, 7 for i < 100 and 8 for i < 200;
//!   over the 200 passes the lengths sum to 1490.
module Conf;

public class Program
  static method Take(a: Array<string>): int => a[0].Length;
  static method TakeO(owned a: Array<string>): int => a[0].Length;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "he" + "llo" + i.ToString();
      total := total + Program.Take([s]) + s.Length + Program.TakeO([s]) + s.Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
