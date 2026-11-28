//! case: s27_5_9625
//! doc: spec
//! section: 27.5
//! title: a never-called stored lambda leaves the returned string readable (loop with break and continue)
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1745
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe n_09; the never-called variant of s27_5_9617). Trace: returned lengths as in s27_5_9617 plus one per stored lambda. Total 1745. Leak-only on the pre-fix compiler.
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
      total := total + 1;
      j := j + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
