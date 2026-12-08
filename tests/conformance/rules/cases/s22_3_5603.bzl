//! case: s22_3_5603
//! doc: spec
//! section: 22.3
//! title: a generic swap through ref parameters exchanges two function-typed locals
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 28.9
//! expect: run
//! output: 200
//! issue: 9543
//! notes: SwapG(ref f, ref g): t := a; a := b; b := t. Afterwards f = Mk(i+1) and g
//!   = Mk(i); f() - g() = 1. Sum over 200 iterations = 200.
module M;
import System;
public class Box<T>
  public v: T;
  public constructor(x: T) v := x; end constructor;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method SwapG<T>(ref a: T, ref b: T) var t: T := a; a := b; b := t; end SwapG;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i); var g := Mk(i + 1); Program.SwapG(ref f, ref g); sum := sum + f() - g();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
