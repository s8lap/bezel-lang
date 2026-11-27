//! case: s27_5_9771
//! doc: spec
//! section: 27.5
//! title: a reader closure and a writer closure formed in a loop share one pre-loop string variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2800
//! notes: Control for #9652 (reviewer probe r05), green before and after. Each call is sequenced
//!   in its own statement. s is "abbb" after the loop, x := w() makes it 6 chars; then r() = 6,
//!   w() appends cc and returns 0, r() = 8, x = 0: 14 per call, 200 x 14.
module Conf;

public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := "a";
    var r: () -> int := lambda() => 0;
    var w: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := s + "b";
      r := lambda() => s.Length;
      w := lambda() => do
        s := s + "cc";
        return 0;
      end;
    end for;
    var x := w();
    return lambda() => do
      var a := r();
      var b := w();
      var c := r();
      return a + b + c + x;
    end;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Program.Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
