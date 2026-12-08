//! case: s28_9_5606
//! doc: spec
//! section: 28.9
//! title: a function-typed parameter reassigned twice yields the last value
//! rule: Function-typed fields, parameters, and locals are not subject to `owned`
//!   annotations and carry no disposal obligation
//! cites: 22.3
//! expect: run
//! output: 40400
//! issue: 9543
//! notes: UseP(Mk(2), n = i): a = 2; f := Mk(i), a = 2 + i; f := Mk(i+1); result 2
//!   + i + i + 1 = 2i + 3. Sum 0..199 = 40400.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method UseP(f: () -> int, n: int): int
    var a := f();
    f := Mk(n);
    a := a + f();
    f := Mk(n + 1);
    return a + f();
  end UseP;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      total := total + UseP(Mk(2), i);
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
