//! case: s27_5_9004
//! doc: spec
//! section: 27.5
//! title: a local lambda that overwrites the captured string and a stored reader lambda
//!   see the same cell
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 363 690 200
//! issue: 9772
module Conf;
// trace: f overwrites s with "z"+n (length 1+digits) and is called; the stored reader then reads that
// trace: overwritten value; Mk returns s on every third n and "e" otherwise. Expected "363 690 200".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var f := lambda() => do s := "z" + n.ToString(); return 1; end;
    var k := f();
    fs.Add(lambda() => s.Length);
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
