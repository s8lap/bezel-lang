//! case: s27_5_9753
//! doc: spec
//! section: 27.5
//! title: a constructor parameter written and captured in a loop is one shared variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5
//! expect: run
//! stdout: 7200
module Conf;

public class C
  public V: int;
  public G: () -> int;

  public constructor(s: string, n: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.V := f();
    this.G := f;
  end constructor;
end C;

public class Program
  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var c := new C("zz" + j.ToString(), 3);
      total := total + c.V + c.G();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
