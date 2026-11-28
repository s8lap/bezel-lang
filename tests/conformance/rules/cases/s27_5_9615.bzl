//! case: s27_5_9615
//! doc: spec
//! section: 27.5
//! title: a string local captured by a lambda stored on one branch only, returned by name, stays readable
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1635
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r05). Trace: s is returned on every call (1090); only calls with even n store a lambda, and those return len. The even n in 0..199 have lengths summing to 545 (5 one-digit, 45 two-digit, 50 three-digit values: 5*4 + 45*5 + 50*6). Odd calls build a local g and call it (len, not above 100). Total 1090 + 545 = 1635. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it). Sum of len("abc"+n) over n = 0..199 is 1090 (10 one-digit, 90 two-digit, 100 three-digit values).
module Conf;

public class Program
  public static method Apply(f: () -> int): int
    return f();
  end Apply;
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    if n mod 2 = 0 then
      fs.Add(lambda() => s.Length);
    else
      var g := lambda() => s.Length;
      if g() > 100 then return "x"; end if;
    end if;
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
