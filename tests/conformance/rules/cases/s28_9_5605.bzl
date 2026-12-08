//! case: s28_9_5605
//! doc: spec
//! section: 28.9
//! title: a function-typed parameter reassigned to a fresh lambda leaves the
//!   caller's value untouched
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 22.3
//! expect: run
//! output: 16
//! issue: 9543
//! notes: UseP(g, 5): f := lambda() => 15, f() = 15; g() = Mk(1)() = 1. 15 + 1 =
//!   16.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method UseP(f: () -> int, n: int): int
    f := lambda() => n * 3;
    return f();
  end UseP;
  public static method Main(): int
    var g := Mk(1);
    Console.WriteLine(UseP(g, 5) + g()); return 0;
  end Main;
end Program;
