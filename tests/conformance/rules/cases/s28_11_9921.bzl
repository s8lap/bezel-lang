//! case: s28_11_9921
//! doc: spec
//! section: 28.11
//! title: an Array literal of one string twice and a Set literal of it keep the string readable
//! rule: stores the reference
//! cites: 28.11, 28.9, 15.4
//! expect: run
//! output: 4670
//! notes: Harvested from the #9361 review (r43-rev-m204-9361-ff1). Probe a13. Each pass adds 3 x len + 1 (the
//!   set holds one element): 3 x 1490 + 200 = 4670. s is "hello" followed by i, so its length is 6 for i
//!   < 10, 7 for i < 100 and 8 for i < 200; over the 200 passes the lengths sum to 1490.
module Conf;

public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "he" + "llo" + i.ToString();
      var a: Array<string> := [s, s];
      var st: Set<string> := [s];
      total := total + a[0].Length + a[1].Length + s.Length + st.Count;
      i := i + 1;
    end while;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
