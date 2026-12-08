//! case: s28_9_5621
//! doc: spec
//! section: 28.9
//! title: a generic method that overwrites its local with the second argument
//!   returns that argument
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 20100
//! issue: 9543
//! notes: Last(x, y): t := x; t := y; returns y = Mk(i+1). o() = i+1; sum 20100.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Last<T>(x: T, y: T): T var t := x; t := y; return t; end Last;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var o := Program.Last(Mk(i), Mk(i + 1)); total := total + o();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
