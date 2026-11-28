//! case: s27_5_9544
//! doc: spec
//! section: 27.5
//! title: closures over string locals formed in a try block and its finally block read them
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 31.2, 28.9
//! expect: run
//! stdout: 263
//! issue: 9731
//! notes: Harvested from the #9731 review (r43-rev-c196-9731, probe p07). LEAK-ONLY: stdout is the same on the base and the tip, and the corpus runner has no leak leg, so this case pins the observable half only. A multiple of 3 throws: r = -1, then the finally adds 1: 0. Any other n returns len("t" + n) + 1 = 3 (n < 10) or 4. n < 10 has 4 multiples of 3 (6 x 3 = 18),
//!   n in 10..99 has 30 (60 x 4 = 240): 258. fs[0]() = len("t0") = 2 and fs[199]() is the finally closure of n = 99: len("f99") = 3. Total 263.
module Conf;

public class Program
  public static method Run(fs: Array<() -> int>, n: int): int
    var r := 0;
    try
      var s := "t" + n.ToString();
      fs.Add(lambda() => s.Length);
      if n mod 3 = 0 then
        throw new InvalidOperationException("boom");
      end;
      r := s.Length;
    catch
      InvalidOperationException => do r := -1; end,
    finally
      var u := "f" + n.ToString();
      fs.Add(lambda() => u.Length);
      r := r + 1;
    end try;
    return r;
  end Run;

  public static method Main()
    var fs := new Array<() -> int>();
    var total := 0;
    var i := 0;
    while i < 100 do
      total := total + Run(fs, i);
      i := i + 1;
    end;
    total := total + fs[0]() + fs[199]();
    Console.WriteLine(total);
  end Main;
end Program;
