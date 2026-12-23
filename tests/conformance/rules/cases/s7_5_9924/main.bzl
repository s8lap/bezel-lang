//! case: s7_5_9924
//! doc: spec
//! section: 7.5
//! title: `?.IsReadOnly` on a receiver produced by an imported module's call
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 4.1
//! expect: run
//! output: False
//!   False
//!   True
//!   False
//! issue: 8614
module App;

import Lib;

public class Program
  public static method Main()
    var a: Array<int> := [1, 2, 3];
    Console.WriteLine(Src.Make(a)?.IsReadOnly ?? true);
    Console.WriteLine(Src.MakeL(a)?.IsReadOnly ?? true);
    Console.WriteLine(Src.None(a)?.IsReadOnly ?? true);
    const c := Src.Make(a);
    Console.WriteLine(c?.IsReadOnly ?? true);
  end Main;
end Program;
