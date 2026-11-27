//! case: s27_5_9810
//! doc: spec
//! section: 27.5
//! title: a constructor's parameter-capturing closure chain survives a `break` of the caller's
//!   loop
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 27.3, 21.5
//! expect: run
//! stdout: 3744 3744
//! notes: Harvested from the #9659 review (r43-rev-c168-9659, probe r1_break). A constructor
//!   parameter is ONE variable per activation, so every closure of the chain reads the
//!   final string assigned to `s`, while `prev` is a loop-body local and is bound fresh on
//!   each pass (27.5). The generic class and its non-generic twin run the same body, so
//!   both columns print the same value. Red on base: the generic or record constructor
//!   body was inlined and the closure chain read a freed cell. Trace: F(j) = 3 * len("ab"
//!   + str(2000 + 10000*j)); the loop breaks after j = 150, so the result is the sum of
//!   F(0..149) read one construction late, plus F(150) = 27: 3744.
module Conf;
import System;
public class G<T>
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
end G;
public class C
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
end C;
public class Program
  public static method RunG(): int
    var total := 0;
    var prevF: () -> int := lambda() => 0;
    for var j in 0 ..< 200 do
      var g := new G<int>("zz" + j.ToString(), 3, j * 10000, j);
      total := total + prevF();
      prevF := g.F;
      if j = 150 then break; end if;
    end for;
    return total + prevF();
  end RunG;
  public static method RunC(): int
    var total := 0;
    var prevF: () -> int := lambda() => 0;
    for var j in 0 ..< 200 do
      var g := new C("zz" + j.ToString(), 3, j * 10000);
      total := total + prevF();
      prevF := g.F;
      if j = 150 then break; end if;
    end for;
    return total + prevF();
  end RunC;
  public static method Main(): int
    Console.WriteLine($"{RunG()} {RunC()}");
    return 0;
  end Main;
end Program;
