//! case: s27_5_9817
//! doc: spec
//! section: 27.5
//! title: a record constructor capturing its parameter at loop depth two keeps the chain alive
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 27.3, 9.7
//! expect: run
//! stdout: 14400 14400
//! notes: Harvested from the #9659 review (r43-rev-c168-9659, probe r10_record_depth2). A
//!   constructor parameter is ONE variable per activation, so every closure of the chain
//!   reads the final string assigned to `s`, while `prev` is a loop-body local and is
//!   bound fresh on each pass (27.5). The generic class and its non-generic twin run the
//!   same body, so both columns print the same value. Red on base: the generic or record
//!   constructor body was inlined and the closure chain read a freed cell. Trace: each
//!   construction chains six closures over a final s of length 6 ("ab2001"): V = 36; 400
//!   constructions per column: 14400.
module Conf;
import System;
record R
  public V: int;
  public constructor(s: string, n: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      for var w in 0 ..< 2 do
        s := "ab" + (i * 1000 + w).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
      end for;
    end for;
    this.V := f();
  end constructor;
end R;
public class C
  public V: int;
  public constructor(s: string, n: int)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      for var w in 0 ..< 2 do
        s := "ab" + (i * 1000 + w).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
      end for;
    end for;
    this.V := f();
  end constructor;
end C;
public class Program
  public static method Main(): int
    var a := 0; var b := 0;
    for var j in 0 ..< 200 do
      for var z in 0 ..< 2 do
        var r := new R("zz" + j.ToString(), 3);
        a := a + r.V;
        var c := new C("zz" + j.ToString(), 3);
        b := b + c.V;
      end for;
    end for;
    Console.WriteLine($"{a} {b}");
    return 0;
  end Main;
end Program;
