//! case: s27_5_9617
//! doc: spec
//! section: 27.5
//! title: a string declared in a loop body, captured per pass, returned by name on one path, stays readable
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 5560
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r09). Trace: each pass of the while declares a fresh s = "abc" + n + k and stores a lambda returning its length. Pass k = 0 hits `continue`; for even n the pass with k = 2 (k is 3 after increment) breaks and Mk returns "none" (4); for odd n the pass with k = 3 (k is 4) returns that pass's s. The returned lengths sum to 1045 and the stored lambdas (3 passes for each even n, 4 for each odd n) sum to 4515. Total 5560. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it). Sum of len("abc"+n) over n = 0..199 is 1090 (10 one-digit, 90 two-digit, 100 three-digit values).
module Conf;

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var k := 0;
    while k < 5 do
      var s := "abc" + n.ToString() + k.ToString();
      fs.Add(lambda() => s.Length);
      k := k + 1;
      if k = 1 then continue; end if;
      if k = 3 and n mod 2 = 0 then break; end if;
      if k = 4 then return s; end if;
    end while;
    return "none";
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
