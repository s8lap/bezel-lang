//! case: s27_5_9816
//! doc: spec
//! section: 27.5
//! title: nested generic constructions in a constructor loop keep every parameter variable
//!   alive
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 27.3
//! expect: run
//! stdout: 5400 5400
//! notes: Harvested from the #9659 review (r43-rev-c168-9659, probe r7_nested). A constructor
//!   parameter is ONE variable per activation, so every closure of the chain reads the
//!   final string assigned to `s`, while `prev` is a loop-body local and is bound fresh on
//!   each pass (27.5). The generic class and its non-generic twin run the same body, so
//!   both columns print the same value. Red on base: the generic or record constructor
//!   body was inlined and the closure chain read a freed cell. Trace: per j, q = 0..2 give
//!   three H objects with F = 3 * len("ab" + str(2000 + 100*q)) = 18 each, so 100 * 3 * 18
//!   = 5400.
module Conf;
import System;
public class H<T>
  public F: () -> int;
  public constructor(s: string, n: int, k: int, t: T)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000 + k).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.F := f;
  end constructor;
end H;
public class G<T>
  public Fs: Array<() -> int>;
  public constructor(s: string, m: int, t: T)
    this.Fs := [];
    for var q in 0 ..< m do
      s := s + "q";
      var h := new H<T>(s, 3, q * 100, t);
      this.Fs.Add(h.F);
    end for;
  end constructor;
end G;
public class HC
  public F: () -> int;
  public constructor(s: string, n: int, k: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000 + k).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
    end for;
    this.F := f;
  end constructor;
end HC;
public class GC
  public Fs: Array<() -> int>;
  public constructor(s: string, m: int)
    this.Fs := [];
    for var q in 0 ..< m do
      s := s + "q";
      var h := new HC(s, 3, q * 100);
      this.Fs.Add(h.F);
    end for;
  end constructor;
end GC;
public class Program
  public static method Main(): int
    var a := 0; var b := 0;
    var keepA: Array<G<int>> := [];
    for var j in 0 ..< 100 do
      var g := new G<int>("zz" + j.ToString(), 3, j);
      for var f in g.Fs do a := a + f(); end for;
      var c := new GC("zz" + j.ToString(), 3);
      for var f in c.Fs do b := b + f(); end for;
    end for;
    Console.WriteLine($"{a} {b}");
    return 0;
  end Main;
end Program;
