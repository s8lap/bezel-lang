//! case: s28_9_5607
//! doc: spec
//! section: 28.9
//! title: an instance method may reassign its function-typed parameter
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 22.3
//! expect: run
//! output: 19900
//! issue: 9543
//! notes: p.UseP(Mk(1), i): f := Mk(i); returns i. Sum 0..199 = 19900.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public method UseP(f: () -> int, n: int): int
    f := Mk(n);
    return f();
  end UseP;
  public static method Main(): int
    using var p := new Program();
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + p.UseP(Mk(1), i);
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
