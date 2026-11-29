//! case: s27_5_9000
//! doc: spec
//! section: 27.5
//! title: a string captured by a stored lambda and rebound on three paths reads at its
//!   final value
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1289 1289 200
//! issue: 9772
module Conf;
// trace: the closure shares the local s: paths write "x", nothing, or "yy" before returning s, and the
// trace: closure later reads the same final length the path returned (section 27.5, modifications are
// trace: visible outside). Expected "1289 1289 200".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    fs.Add(lambda() => s.Length);
    if n mod 3 = 0 then
      s := s + "x";
      return s;
    elif n mod 3 = 1 then
      return s;
    end if;
    s := s + "yy";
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
