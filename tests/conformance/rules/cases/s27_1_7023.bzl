//! case: s27_1_7023
//! doc: spec
//! section: 27.1
//! title: a function value called with too few arguments is rejected
//! rule: Calls are positional. ... a function type declares no defaults, so §22.5's
//!   optional-parameter and named-binding machinery is never reached.
//! cites: 27.1, 22.5
//! expect: reject
//! diagnostic: argument
//! issue: 9984
//! notes: Harvested from the #9984 review's table (row i06). A function type
//!   declares no defaults, so every parameter slot must be bound, and the call
//!   is positional: one argument per slot, in order. The accepting twin is
//!   s27_1_7024, the same value called with the matching count.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: int, y: string) => do x := x + y.Length; return x; end;
    var a := 7;
    _ := g(ref a);
    return 0;
  end Main;
end Program;
