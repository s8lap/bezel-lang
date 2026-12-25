//! case: s22_3_7161
//! doc: spec
//! section: 22.3
//! title: a function value with an `out` parameter is called with `out`
//! rule: Function-type compatibility requires modifiers to match exactly; there is no
//!   implicit conversion between modified and unmodified parameter slots
//! cites: 22.3, 27.1
//! expect: run
//! stdout: 42
//! notes: The accepting twin of s22_3_7020: the SAME function value called
//!   with the modifier its own slot declares. The rule says the modifiers
//!   must match exactly, so the `out` slot is called with `out` and the
//!   callee's write lands in the caller's location.
module Conf;
import System;

public class Program
  public static method Main(): int
    var g := lambda(out x: int) => do x := 42; end;
    var a := 0;
    g(out a);
    Console.WriteLine(a.ToString());
    return 0;
  end Main;
end Program;
