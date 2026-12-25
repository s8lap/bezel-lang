//! case: s22_5_7010
//! doc: spec
//! section: 22.5
//! title: a named argument that names no parameter is refused at the built-in console's stream member
//! rule: Each supplied argument binds exactly one parameter and each parameter is
//!   bound by at most one supplied argument
//! cites: 22.5
//! expect: reject
//! diagnostic: has no parameter named
//! issue: 11442
//! notes: Harvested from the #11442 review's corpus-candidates
//!   (s22_5_11442_console_out_writeline_positional's refused twin). The
//!   built-in console's stream member declares one parameter, `value`; the
//!   supplied argument names a parameter no declaration bears, so it binds no
//!   parameter and the call is a compile error. The accepting twin is
//!   s22_5_7012, the same call naming the declared parameter.
module Conf;
import System;
public class Program
  public static method Main(): int
    Console.Out.WriteLine(nope := "s");
    return 0;
  end Main;
end Program;
