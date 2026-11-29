//! case: s27_5_9006
//! doc: spec
//! section: 27.5
//! title: a lambda called in a loop appends to a captured string that is returned from
//!   inside the loop
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1167 0 0
//! issue: 9772
module Conf;
// trace: f appends "z" per call; the loop returns s once k equals n mod 4 (k = 0, 1, 2 give L+k+1); n mod
// trace: 4 = 3 never matches inside the loop and returns "e". Expected "1167 0 0".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var f := lambda() => do s := s + "z"; return 1; end;
    var k := 0;
    while k < 3 do
      var q := f();
      if k = n mod 4 then
        return s;
      end if;
      k := k + 1;
    end;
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
