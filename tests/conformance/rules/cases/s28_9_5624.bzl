//! case: s28_9_5624
//! doc: spec
//! section: 28.9
//! title: a generic method reassigning its function-typed parameter on one path
//!   returns the chosen value
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 28.9, 14.1
//! expect: run
//! output: 60000
//! issue: 9543
//! notes: Sel(p, q, i < 100): c true -> a := b so f = q = Mk(i+1); else f = p =
//!   Mk(i). f() + p() + q() = ((i+1) if i < 100 else i) + i + (i+1). Per i: 3i
//!   + 2 for i < 100 and 3i + 1 for i >= 100; sum = 59700 + 400 - 100 = 60000.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Sel<T>(a: T, b: T, c: bool): T if c then a := b; end if; return a; end Sel;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var p := Mk(i); var q := Mk(i + 1); var f := Program.Sel(p, q, i < 100); sum := sum + f() + p() + q();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
