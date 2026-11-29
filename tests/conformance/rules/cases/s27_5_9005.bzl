//! case: s27_5_9005
//! doc: spec
//! section: 27.5
//! title: a string overwritten by a same-scope lambda and then appended to is returned
//!   with both writes
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 430 0 0
//! issue: 9772
module Conf;
// trace: f overwrites s with "z"+n and is called; Mk then appends "x" and returns s on every third n
// trace: (length 2+digits), "e" otherwise; nothing is stored, so the lambda list stays empty. Expected
// trace: "430 0 0".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var f := lambda() => do s := "z" + n.ToString(); return 1; end;
    var k := f();
    s := s + "x";
    if n mod 3 = 0 then
      return s;
    end if;
    return "e";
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
