//! case: s27_5_9007
//! doc: spec
//! section: 27.5
//! title: a lambda captured inside a nested block reads the string the owner appends to
//!   afterwards
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1290 1290 200
//! issue: 9772
module Conf;
// trace: the capture happens in an if block, the append in the enclosing scope; the closure reads the
// trace: appended value (L+1) which Mk also returns. Expected "1290 1290 200".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    if n >= 0 then
      fs.Add(lambda() => s.Length);
    end if;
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
