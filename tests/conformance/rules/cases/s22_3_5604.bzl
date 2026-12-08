//! case: s22_3_5604
//! doc: spec
//! section: 22.3
//! title: a generic three-way rotation through ref parameters permutes three
//!   function-typed locals
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 28.9
//! expect: run
//! output: 60300
//! issue: 9543
//! notes: Rot: t := a; u := t; a := b; b := c; c := u. f = Mk(i) g = Mk(i+1) h =
//!   Mk(i+2) become f = g's, g = h's, h = f's. f() + g() + h() = (i+1) + (i+2)
//!   + i = 3i + 3; sum 60300.
module M;
import System;
public class Box<T>
  public v: T;
  public constructor(x: T) v := x; end constructor;
end Box;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Rot<T>(ref a: T, ref b: T, ref c: T) var t: T := a; var u: T := t; a := b; b := c; c := u; end Rot;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i); var g := Mk(i + 1); var h := Mk(i + 2); Program.Rot(ref f, ref g, ref h); sum := sum + f() + g() + h();
    end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
