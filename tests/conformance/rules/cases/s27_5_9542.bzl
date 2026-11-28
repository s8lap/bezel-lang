//! case: s27_5_9542
//! doc: spec
//! section: 27.5
//! title: a closure over a string local formed in an iterator body and stored in an array reads it
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 29.3, 28.9
//! expect: run
//! stdout: 606
//! issue: 9731
//! notes: Harvested from the #9731 review (r43-rev-c196-9731, probe p05). LEAK-ONLY: stdout is the same on the base and the tip, and the corpus runner has no leak leg, so this case pins the observable half only. Each of the 20 x 10 yields has s = "it" + i, i < 10, of length 3: 600. fs holds 200 closures, each returning 3; fs[0]() + fs[199]() = 6: 606.
module Conf;

public class Program
  public static method Gen(fs: Array<() -> int>, n: int): IEnumerable<int>
    var i := 0;
    while i < n do
      var s := "it" + i.ToString();
      fs.Add(lambda() => s.Length);
      yield return s.Length;
      i := i + 1;
    end;
  end Gen;

  public static method Main()
    var fs := new Array<() -> int>();
    var total := 0;
    var k := 0;
    while k < 20 do
      for var x in Gen(fs, 10) do
        total := total + x;
      end;
      k := k + 1;
    end;
    total := total + fs[0]() + fs[199]();
    Console.WriteLine(total);
  end Main;
end Program;
