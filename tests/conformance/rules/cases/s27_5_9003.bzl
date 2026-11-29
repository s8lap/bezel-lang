//! case: s27_5_9003
//! doc: spec
//! section: 27.5
//! title: a writer lambda and a reader lambda share one captured string
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1290 1490 400
//! issue: 9772
module Conf;
// trace: two lambdas capture the same s; Mk appends "x" and returns s (L+1); at call time the writer
// trace: appends "y" (returns 0) and the reader that follows it reads L+2. Expected "1290 1490 400".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    fs.Add(lambda() => do s := s + "y"; return 0; end);
    fs.Add(lambda() => s.Length);
    s := s + "x";
    return s;
  end Mk;
  public static method Main()
    var fs := new Array<() -> int>();
    var t1 := 0;
    var i := 0;
    while i < 200 do
      var r := Mk(fs, i);
      t1 := t1 + r.Length;
      i := i + 1;
    end;
    var t2 := 0;
    var j := 0;
    while j < fs.Count do
      var g := fs[j];
      t2 := t2 + g();
      j := j + 1;
    end;
    Console.WriteLine(t1.ToString() + " " + t2.ToString() + " " + fs.Count.ToString());
  end Main;
end Program;
