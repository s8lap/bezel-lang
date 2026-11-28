//! case: s27_5_9624
//! doc: spec
//! section: 27.5
//! title: a stored lambda that is never called leaves the returned string readable (escape on one path only)
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1190
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe n_05; the never-called variant of s27_5_9615). Trace: returned lengths 1090 plus one per stored lambda; only the 100 even n store one. Total 1190. Leak-only on the pre-fix compiler.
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
      total := total + 1;
      j := j + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
