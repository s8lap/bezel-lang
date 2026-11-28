//! case: s27_5_9543
//! doc: spec
//! section: 27.5
//! title: closures over string locals formed before and after an await and stored in an array read them
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 30.1, 28.9
//! expect: run
//! stdout: 689
//! issue: 9731
//! notes: Harvested from the #9731 review (r43-rev-c196-9731, probe p06). LEAK-ONLY: stdout is the same on the base and the tip, and the corpus runner has no leak leg, so this case pins the observable half only. s = "w" + n has length 2 (n < 10) or 3; t = "z" + s is one longer, so Work returns 2 x len(s) + 1. The lengths sum to 20 + 270 = 290 over 100 calls:
//!   2 x 290 + 100 = 680. fs[0]() = 2 (i = 0) and fs[199]() is the second closure of i = 99: len(t) + len(s) = 4 + 3 = 7. Total 689.
module Conf;

public class Program
  public static async method Work(fs: Array<() -> int>, n: int): Task<int>
    var s := "w" + n.ToString();
    fs.Add(lambda() => s.Length);
    await Task.Delay(0);
    var t := "z" + s;
    fs.Add(lambda() => t.Length + s.Length);
    await Task.Delay(0);
    return s.Length + t.Length;
  end Work;

  public static method Main()
    var fs := new Array<() -> int>();
    var total := 0;
    var i := 0;
    while i < 100 do
      total := total + Work(fs, i).Result;
      i := i + 1;
    end;
    total := total + fs[0]() + fs[199]();
    Console.WriteLine(total);
  end Main;
end Program;
