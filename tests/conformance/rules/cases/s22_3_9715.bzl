//! case: s22_3_9715
//! doc: spec
//! section: 22.3
//! title: a ref argument naming a by-value function parameter shows the callee's
//!   write through the parameter
//! rule: A `ref` argument naming a mutable local or writable field is a true alias:
//!   callee writes are visible through the caller's location immediately
//! cites: 22.3
//! expect: run
//! output: 9
//! issue: 10425
//! notes: Harvested from the r47 rev-c-hB review (#10425, probe by-value function
//!   parameter named by ref).
module Conf;
// trace: inside Run, f is a mutable parameter variable; Set9(ref f) aliases it and writes lambda() => 9; the write is visible through f at once, so f() returns 9.
public class Program
  public static method Mk(n: int): () -> int
    return lambda() => n;
  end Mk;
  public static method Set9(ref g: () -> int)
    g := lambda() => 9;
  end Set9;
  public static method Run(f: () -> int): int
    Set9(ref f);
    return f();
  end Run;
  public static method Main()
    var k := Mk(4);
    Console.WriteLine(Run(k));
  end Main;
end Program;
