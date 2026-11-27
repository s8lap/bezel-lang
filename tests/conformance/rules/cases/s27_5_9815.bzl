//! case: s27_5_9815
//! doc: spec
//! section: 27.5
//! title: two constructions per caller iteration each keep their own parameter variable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 27.3
//! expect: run
//! stdout: 8555 8555
//! notes: Harvested from the #9659 review (r43-rev-c168-9659, probe r6_two). A constructor
//!   parameter is ONE variable per activation, so every closure of the chain reads the
//!   final string assigned to `s`, while `prev` is a loop-body local and is bound fresh on
//!   each pass (27.5). The generic class and its non-generic twin run the same body, so
//!   both columns print the same value. Red on base: the generic or record constructor
//!   body was inlined and the closure chain read a freed cell. Trace: the sum over j of
//!   F3(j) + F2(j), with F2 using n = 2 (len of "ab" + str(1000 + 20000*j)): 8555.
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
  public static method Main(): int
    var a := 0; var b := 0;
    for var j in 0 ..< 200 do
      var g1 := new G<int>("zz" + j.ToString(), 3, j * 10000, j);
      var g2 := new G<int>("yyy" + j.ToString(), 2, j * 20000, j);
      a := a + g1.F() + g2.F();
      var c1 := new C("zz" + j.ToString(), 3, j * 10000);
      var c2 := new C("yyy" + j.ToString(), 2, j * 20000);
      b := b + c1.F() + c2.F();
    end for;
    Console.WriteLine($"{a} {b}");
    return 0;
  end Main;
end Program;
