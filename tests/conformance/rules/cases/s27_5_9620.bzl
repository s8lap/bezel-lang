//! case: s27_5_9620
//! doc: spec
//! section: 27.5
//! title: a string read from a field, captured, then the field overwritten, keeps its own value
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1778
//! issue: 9754
//! notes: Harvested from the #9754 review (r43-rev-c208-9754, probe r17). Trace: a string value is captured as it was; overwriting h.Name afterwards does not change s. Call 0 reads "abc7" (4); call n >= 1 reads "zz" + (n - 1), whose length is 2 + the digits of n - 1. The returned lengths sum to 889 and the stored lambdas return the same lengths (889), so the total is 1778. The stored closures are called after every Mk frame has returned; a freed string would be read there (an ASan use-after-free on the pre-fix compiler, so the plain corpus run may or may not show it).
module Conf;

public class Holder
  public Name: string;

  public constructor()
    Name := "init";
  end constructor;
end Holder;

public class Program
  public static method Mk(fs: Array<() -> int>, h: Holder, n: int): string
    var s := h.Name;
    fs.Add(lambda() => s.Length);
    h.Name := "zz" + n.ToString();
    return s;
  end Mk;

  public static method Main()
    var fs := new Array<() -> int>();
    var h := new Holder();
    h.Name := "abc" + (7).ToString();
    var total := 0;
    var i := 0;
    while i < 200 do
      var r := Mk(fs, h, i);
      total := total + r.Length;
      i := i + 1;
    end;
    h.Name := "end";
    var j := 0;
    while j < fs.Count do
      total := total + fs[j]();
      j := j + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
