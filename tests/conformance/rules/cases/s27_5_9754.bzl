//! case: s27_5_9754
//! doc: spec
//! section: 27.5
//! title: an indexer getter parameter written and captured in a loop is one shared variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5
//! expect: run
//! stdout: 3600
module Conf;

public class C
  public constructor()
  end constructor;

  public property [s: string]: int
    get => do
      var f: () -> int := lambda() => 0;
      for var i in 0 ..< 3 do
        s := "ab" + (i * 1000).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
      end for;
      return f();
    end;
  end;
end C;

public class Program
  public static method Main()
    var total := 0;
    var c := new C();
    for var j in 0 ..< 200 do
      total := total + c["zz" + j.ToString()];
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
