//! case: s27_5_9621
//! doc: spec
//! section: 27.5
//! title: two string locals captured by one stored lambda, each returned by name on one path, stay readable
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2970
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r21). Trace: the stored lambda returns len(a) + len(b) = (3 + d) + (2 + d). Even n return a, odd n return b. The returned lengths sum to 990 (even n return a, odd n return b) and the stored lambdas to 1980. Total 2970. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it).
module Conf;

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var a := "abc" + n.ToString();
    var b := "de" + n.ToString();
    fs.Add(lambda() => a.Length + b.Length);
    if n mod 2 = 0 then return a; end if;
    return b;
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
