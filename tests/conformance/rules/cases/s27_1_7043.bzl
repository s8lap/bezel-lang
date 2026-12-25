//! case: s27_1_7043
//! doc: spec
//! section: 27.1
//! title: a function value called with more arguments than it has slots is refused
//! rule: Calls are positional. ... a function type declares no defaults, so §22.5's
//!   optional-parameter and named-binding machinery is never reached.
//! cites: 27.1, 22.5
//! expect: reject
//! diagnostic: but the function value expects
//! notes: Harvested from the #9984 review's function-value family (§27.1). The
//!   value has one parameter slot and the call supplies two arguments, so one
//!   argument binds no slot; a function type declares no defaults and its slots
//!   are fixed, so the call is refused. The accepting twin is the same
//!   one-slot value called with one argument (the same file with `g(1)` in
//!   place of `g(1, 2)`); s27_1_7024 is the twin of s27_1_7023, not of this
//!   case.
module Conf;
import System;
public class Program
  public static method Main(): int
    var g := lambda(x: int) => x + 1;
    Console.WriteLine(g(1, 2).ToString());
    return 0;
  end Main;
end Program;
