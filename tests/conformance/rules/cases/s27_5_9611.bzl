//! case: s27_5_9611
//! doc: spec
//! section: 27.5
//! title: a string captured by a stored lambda and an argument lambda, returned by name, stays readable
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 3270
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r02). Trace: k = Apply(lambda() => s.Length) is len; the stored lambda returns len + k = 2 len. Returned s contributes 1090, the stored lambdas 2180. Total 3270. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it). Sum of len("abc"+n) over n = 0..199 is 1090 (10 one-digit, 90 two-digit, 100 three-digit values).
module Conf;

public class Program
  public static method Apply(f: () -> int): int
    return f();
  end Apply;
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var k := Apply(lambda() => s.Length);
    fs.Add(lambda() => s.Length + k);
    return s;
  end Mk;

  public static method Main()
    var fs := new Array<() -> int>();
    var total := 0;
    var i := 0;
    while i < 200 do
      var r := Mk(fs, i);
      total := total + r.Length;
      i := i + 1;
    end;
    var j := 0;
    while j < fs.Count do
      total := total + fs[j]();
      j := j + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
