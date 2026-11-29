//! case: s27_5_9008
//! doc: spec
//! section: 27.5
//! title: a string declared in a loop body is a fresh variable per iteration, read by
//!   its own lambda
//! rule: each execution of its declaration binds a fresh variable
//! cites: 27.5, 21.3, 28.9
//! expect: run
//! stdout: 1290 2580 400
//! issue: 9772
module Conf;
// trace: each iteration declares its own s, captures it, appends "x"; iteration 2 returns its s (L+1);
// trace: both stored lambdas read their own cell (L+1 each), so 2 lambdas per call. Expected "1290 2580
// trace: 400".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var k := 0;
    while k < 2 do
      var s := "abc" + n.ToString();
      fs.Add(lambda() => s.Length);
      s := s + "x";
      if k = 1 then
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
