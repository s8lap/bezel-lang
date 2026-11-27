//! case: s27_5_9814
//! doc: spec
//! section: 27.5
//! title: parameter-capturing closure chains stored in an `Array` outlive their constructions
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 27.3, 15.2
//! expect: run
//! stdout: 5067 5067
//! notes: Harvested from the #9659 review (r43-rev-c168-9659, probe r5_array). A constructor
//!   parameter is ONE variable per activation, so every closure of the chain reads the
//!   final string assigned to `s`, while `prev` is a loop-body local and is bound fresh on
//!   each pass (27.5). The generic class and its non-generic twin run the same body, so
//!   both columns print the same value. Red on base: the generic or record constructor
//!   body was inlined and the closure chain read a freed cell. Trace: F(j) = 3 * len("ab"
//!   + str(2000 + 10000*j)), summed over j = 0..199: 5067.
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
    var fs: Array<() -> int> := [];
    var cs: Array<() -> int> := [];
    for var j in 0 ..< 200 do
      var g := new G<int>("zz" + j.ToString(), 3, j * 10000, j);
      fs.Add(g.F);
      var c := new C("zz" + j.ToString(), 3, j * 10000);
      cs.Add(c.F);
    end for;
    var a := 0; var b := 0;
    for var f in fs do a := a + f(); end for;
    for var f in cs do b := b + f(); end for;
    Console.WriteLine($"{a} {b}");
    return 0;
  end Main;
end Program;
