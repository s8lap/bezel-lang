//! case: s27_5_9616
//! doc: spec
//! section: 27.5
//! title: a string captured in a try with finally, returned by name or thrown past, stays readable
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 17098
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r07). Trace: the lambda is stored first, for every n (1090 in total once called). Even n return s (len). Odd n with n mod 7 = 3 (n = 3, 17, 31, ...) throw, which Main's catch turns into +1000 and no r.Length. The other odd n return s. 15 values of n throw (n = 3, 17, ..., 199: 15 of them), contributing 1000 each = 15000; the 185 others return s, whose lengths sum to 1008. Total 17098 = 1090 stored + 1008 returned + 15000. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it). Sum of len("abc"+n) over n = 0..199 is 1090 (10 one-digit, 90 two-digit, 100 three-digit values).
module Conf;

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var c := 0;
    try
      fs.Add(lambda() => s.Length);
      if n mod 2 = 0 then return s; end if;
      if n mod 7 = 3 then throw new Exception("y"); end if;
    finally
      c := c + 1;
    end try;
    return s;
  end Mk;

  public static method Main()
    var fs := new Array<() -> int>();
    var total := 0;
    var i := 0;
    while i < 200 do
      try
        var r := Mk(fs, i);
        total := total + r.Length;
      catch var ex: Exception => total := total + 1000;
      end;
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
