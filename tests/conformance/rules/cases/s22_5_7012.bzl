//! case: s22_5_7012
//! doc: spec
//! section: 22.5
//! title: a named argument at the declared parameter name is admitted at the console writer
//! rule: Each supplied argument binds exactly one parameter and each parameter is
//!   bound by at most one supplied argument
//! cites: 22.5
//! expect: run
//! output: s
//! notes: The accepting twin of s22_5_7010: the SAME call naming the declared
//!   parameter binds it and is admitted, and the stream member writes the
//!   value.
module Conf;
import System;
public class Program
  public static method Main(): int
    Console.Out.WriteLine(value := "s");
    return 0;
  end Main;
end Program;
