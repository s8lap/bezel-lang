//! case: s27_5_9623
//! doc: spec
//! section: 27.5
//! title: a never-called stored lambda leaves the returned string readable (escaping plus local closure)
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1290
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe n_01; the never-called variant of s27_5_9610). The stored lambdas are only counted, never called. Trace: returned lengths 1090 plus one per stored lambda (200). Total 1290. On the pre-fix compiler this program prints the same line and only LEAKS (a leak the plain corpus run cannot see).
module Conf;

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var g := lambda() => s.Length + 1;
    fs.Add(lambda() => s.Length);
    if g() > 100 then return "x"; end if;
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
