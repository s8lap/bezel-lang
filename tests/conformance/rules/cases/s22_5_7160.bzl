//! case: s22_5_7160
//! doc: spec
//! section: 22.5
//! title: a named argument at the declared parameter name is admitted at the console's static member
//! rule: Each supplied argument binds exactly one parameter and each parameter is bound by
//!   at most one supplied argument
//! cites: 22.5
//! expect: run
//! stdout: s
//! notes: The accepting twin of s22_5_6301: the SAME call naming the declared
//!   parameter binds it and is admitted, and the static member writes the
//!   value. The corpus's own other pair at this rule is s22_5_7010 and
//!   s22_5_7012, both at the console's STREAM member; this row is the
//!   accepting arm at the STATIC spelling of the same member.
module Conf;
import System;

public class Program
  public static method Main(): int
    Console.WriteLine(value := "s");
    return 0;
  end Main;
end Program;
