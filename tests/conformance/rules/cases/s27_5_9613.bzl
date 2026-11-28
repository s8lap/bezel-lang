//! case: s27_5_9613
//! doc: spec
//! section: 27.5
//! title: a string captured by two escaping lambdas, one in a field, returned by name, stays readable
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 4360
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r03). Trace: the array gets a lambda returning len and h.F, a lambda returning 2 len. Returned s contributes 1090, the stored lambdas 1090 + 2180. Total 4360. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it). Sum of len("abc"+n) over n = 0..199 is 1090 (10 one-digit, 90 two-digit, 100 three-digit values).
module Conf;

public class Holder
  public F: () -> int;

  public constructor()
    F := lambda() => 0;
  end constructor;
end Holder;

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var h := new Holder();
    h.F := lambda() => s.Length * 2;
    fs.Add(lambda() => s.Length);
    fs.Add(h.F);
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
