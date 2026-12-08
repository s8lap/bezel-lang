//! case: s22_3_5601
//! doc: spec
//! section: 22.3
//! title: a generic method returning the old value of a ref function-typed local
//!   leaves both callable
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 28.9
//! expect: run
//! output: 60100
//! issue: 9543
//! notes: Exch(ref f, g): old = Mk(i); f := g (Mk(i+1)); returns old. o() = i; f()
//!   = i+1; g() = i+1. Per i: 3i + 2; sum 60100.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Exch<T>(ref a: T, x: T): T var old := a; a := x; return old; end Exch;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i); var g := Mk(i + 1); var o := Program.Exch(ref f, g); total := total + o() + f() + g();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
