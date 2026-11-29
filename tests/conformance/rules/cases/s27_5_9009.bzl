//! case: s27_5_9009
//! doc: spec
//! section: 27.5
//! title: two captured strings written after the capture are both read at their final
//!   values
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1090 2180 200
//! issue: 9772
module Conf;
// trace: s and u are captured by one lambda reading s.Length + u.Length; after the capture s gains "x"
// trace: and u gains "y"; Mk returns s on even n and u on odd n, the lambda later reads (L+1) +
// trace: (2+digits). Expected "1090 2180 200".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var u := "u" + n.ToString();
    fs.Add(lambda() => s.Length + u.Length);
    s := s + "x";
    u := u + "y";
    if n mod 2 = 0 then
      return s;
    end if;
    return u;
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
