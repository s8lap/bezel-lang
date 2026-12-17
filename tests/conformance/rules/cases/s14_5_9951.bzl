//! case: s14_5_9951
//! doc: spec
//! section: 14.5
//! title: named arguments in textual order: g written before the f that binds R is rejected
//! rule: The pass visits each lambda once: a lambda whose parameter positions are open at its turn is
//!   not revisited, and the failure just stated applies to it ("If a lambda's parameter positions are
//!   still open after this phase, inference fails"). Argument order is call-site textual order, named
//!   arguments included.
//! cites: 22.5, 27.4
//! expect: reject
//! diagnostic: open
//! issue: 10073
//! notes: The #10073 named reversal (v0.362 clarification). Naming binds g and f to their parameters
//!   but does not reorder the pass; the in-order named spelling is admitted and prints 31.
module Conf;

public class G
  public static method Two<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return g(f(x));
  end Two;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Two(x := 3, g := lambda(r) => (r + 1).ToString(), f := lambda(v) => v * 10));
  end Main;
end Program;
