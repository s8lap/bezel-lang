//! case: s27_7_1_9912
//! doc: spec
//! section: 27.7.1
//! title: fresh closures returned by calls compare unequal in and/or, while, bool and null-test
//!   positions
//! rule: A **lambda** (closure) value equals only itself — reference equality on the closure instance.
//! cites: 27.7.1
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9513 review (r43-rev-m212-9513, probe p6). Every Mk() call builds a new
//!   lambda, which equals only itself, so Mk() = g and Mk() = Mk() are false and Mk() <> g is true.
//!   MkN(true) returns a fresh non-null closure and MkN(false) returns null, so the null tests are
//!   false and true. Per iteration only the or-arm (+1) and the MkN(false) = null test (+1) count: 400.
module Conf;

public class Program
  static method Mk(): (int) -> int => lambda(x: int) => x * 3;

  static method MkN(b: bool): ((int) -> int)?
    if b then return lambda(x: int) => x; end if;
    return null;
  end MkN;

  public static method Main()
    var g := lambda(x: int) => x * 7;
    var t := 0;
    for var i in 0 ..< 200 do
      if Mk() = g and Mk() = g then t := t + 1; end if;
      if Mk() = g or Mk() <> g then t := t + 1; end if;
      var b := Mk() = Mk();
      if b then t := t + 1000; end if;
      while Mk() = g do t := t + 1000000; end while;
      if MkN(true) = null then t := t + 10000; end if;
      if MkN(false) = null then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
