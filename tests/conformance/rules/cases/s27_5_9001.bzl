//! case: s27_5_9001
//! doc: spec
//! section: 27.5
//! title: a lambda appending to a captured string, called after return, sees the
//!   extended value
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1290 1490 200
//! issue: 9772
module Conf;
// trace: Mk returns s after appending "x" (length L+1); the stored lambda later appends "y" to the same
// trace: captured s and returns its length L+2 (the write inside the lambda is visible outside and the
// trace: earlier outside write is visible inside). Expected "1290 1490 200".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    fs.Add(lambda() => do s := s + "y"; return s.Length; end);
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
