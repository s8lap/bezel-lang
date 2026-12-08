//! case: s28_9_5604
//! doc: spec
//! section: 28.9
//! title: a function-typed parameter reassigned from a call is called and the
//!   caller's value is untouched
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 22.3
//! expect: run
//! output: 6
//! issue: 9543
//! notes: UseP(g, 5): f := Mk(5), f() = 5; g() is still 1 (the assignment rebinds
//!   the parameter only). 5 + 1 = 6.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method UseP(f: () -> int, n: int): int
    f := Mk(n);
    return f();
  end UseP;
  public static method Main(): int
    var g := Mk(1);
    Console.WriteLine(UseP(g, 5) + g()); return 0;
  end Main;
end Program;
