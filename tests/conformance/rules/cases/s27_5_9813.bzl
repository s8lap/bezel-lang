//! case: s27_5_9813
//! doc: spec
//! section: 27.5
//! title: a parameter-capturing closure chain survives `try`/`finally` around the construction
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 27.3, 31.2
//! expect: run
//! stdout: 3078 200 3078 171 29
//! notes: Harvested from the #9659 review (r43-rev-c168-9659, probe r4_finally). A constructor
//!   parameter is ONE variable per activation, so every closure of the chain reads the
//!   final string assigned to `s`, while `prev` is a loop-body local and is bound fresh on
//!   each pass (27.5). The generic class and its non-generic twin run the same body, so
//!   both columns print the same value. Red on base: the generic or record constructor
//!   body was inlined and the closure chain read a freed cell. Trace: every pass of the
//!   first try runs its finally (200); the generic constructor throws 29 times, which
//!   skips the second try, so the second class's finally runs 171 times; both chains print
//!   3078.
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
    if k mod 7 = 0 then throw new ArgumentException("x"); end if;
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
    if k mod 7 = 0 then throw new ArgumentException("x"); end if;
  end constructor;
end C;
public class Program
  public static method Main(): int
    var a := 0; var b := 0; var fa := 0; var fb := 0; var ea := 0;
    var pa: () -> int := lambda() => 0;
    var pb: () -> int := lambda() => 0;
    for var j in 0 ..< 200 do
      try
        try
          var g := new G<int>("zz" + j.ToString(), 3, j, j);
          a := a + pa();
          pa := g.F;
        finally
          fa := fa + 1;
        end try;
        try
          var c := new C("zz" + j.ToString(), 3, j);
          b := b + pb();
          pb := c.F;
        finally
          fb := fb + 1;
        end try;
      catch
        ArgumentException => do ea := ea + 1; end,
      end try;
    end for;
    Console.WriteLine($"{a + pa()} {fa} {b + pb()} {fb} {ea}");
    return 0;
  end Main;
end Program;
