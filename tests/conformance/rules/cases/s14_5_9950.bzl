//! case: s14_5_9950
//! doc: spec
//! section: 14.5
//! title: a lambda whose parameter type only a later lambda's return closes is rejected
//! rule: The pass visits each lambda once: a lambda whose parameter positions are open at its turn is
//!   not revisited, and the failure just stated applies to it ("If a lambda's parameter positions are
//!   still open after this phase, inference fails"). Argument order is call-site textual order, named
//!   arguments included.
//! cites: 27.4
//! expect: reject
//! diagnostic: open
//! issue: 10073
//! notes: The #10073 repro (v0.362 clarification, ruled 2026-12-02). At g's turn R is still free, so g
//!   is open and is not revisited. The in-order twin is s14_5_8901's family; s14_5_9951 is the named
//!   spelling.
module Conf;

public class G
  public static method Two2<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return g(f(x));
  end Two2;
end G;

public class Program
  public static method Main()
    Console.WriteLine("[" + G.Two2(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3) + "]");
  end Main;
end Program;
