//! case: s22_3_9994
//! doc: spec
//! section: 22.3
//! title: a ref write inside a generic method body is visible to the caller's closure
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9778 review (r43-rev-c303-9778; producer candidate
//!   ref_generic_callee_writes). X<T> assigns through its own ref formal. Trace: the call
//!   Program.X<int>(ref w, 1) leaves w holding the lambda returning 9; 9 * 200 = 1800.
module Conf;

public class Program
  public static method X<T>(ref f: () -> int, t: T): int
    f := lambda() => 9;
    return f();
  end X;

  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var a := Program.X<int>(ref w, 1);
    return w;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
