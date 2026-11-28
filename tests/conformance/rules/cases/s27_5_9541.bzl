//! case: s27_5_9541
//! doc: spec
//! section: 27.5
//! title: two closures over one string local, one stored in an array and one in an outer local, read it
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2084
//! issue: 9731
//! notes: Harvested from the #9731 review (r43-rev-c196-9731, probe p01). LEAK-ONLY: stdout is the same on the base and the tip, and the corpus runner has no leak leg, so this case pins the observable half only. s = "n" + i has length 1 + digits(i): 2 for i < 10, 3 for 10..99, 4 for 100..199, so the lengths sum to 20 + 270 + 400 = 690;
//!   each pass adds s.Length + 2 * s.Length, 3 x 690 = 2070. Then fs[3]() = 2, fs[199]() = 4 and the last g() = 2 x 4 = 8: 2084.
module Conf;

public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var g: () -> int := lambda() => 0;
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n" + i.ToString();
      var a: () -> int := lambda() => s.Length;
      fs.Add(a);
      g := lambda() => s.Length * 2;
      total := total + a() + g();
      i := i + 1;
    end;
    total := total + fs[3]() + fs[199]() + g();
    Console.WriteLine(total);
  end Main;
end Program;
