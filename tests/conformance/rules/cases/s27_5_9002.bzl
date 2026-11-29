//! case: s27_5_9002
//! doc: spec
//! section: 27.5
//! title: a lambda called before and after the owner writes the captured string reads
//!   every write
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1490 1690 200
//! issue: 9772
module Conf;
// trace: f appends "y" and is called once inside Mk (s becomes L+1), then Mk appends "x" and returns s
// trace: (L+2); the stored f is called later and appends again (L+3). Expected "1490 1690 200".

public class Program
  public static method Mk(fs: Array<() -> int>, n: int): string
    var s := "abc" + n.ToString();
    var f := lambda() => do s := s + "y"; return s.Length; end;
    fs.Add(f);
    var k := f();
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
