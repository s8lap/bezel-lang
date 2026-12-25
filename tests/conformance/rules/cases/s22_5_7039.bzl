//! case: s22_5_7039
//! doc: spec
//! section: 22.5
//! title: naming the same parameter twice at one call is refused
//! rule: Each supplied argument binds exactly one parameter and each parameter is
//!   bound by at most one supplied argument: naming a parameter already bound
//!   positionally (`Log("Failed", message := "Retry")` against `Log(message: string,
//!   level: string := "INFO")`), or naming the same parameter twice, is a compile
//!   error at the call naming that parameter
//! cites: 22.5
//! expect: reject
//! diagnostic: bound more than once
//! notes: Harvested from the #11442 review's named-argument family (§22.5). The
//!   call supplies two arguments and both name the parameter `x`, so that
//!   parameter is bound by two supplied arguments, which the rule forbids: the
//!   second naming is a compile error at the call naming that parameter. The
//!   accepting twin names two different parameters and compiles.
module Conf;
import System;
public class Program
  public static method M(x: int, y: int): int => x + y;
  public static method Main(): int
    Console.WriteLine(M(x := 1, x := 2).ToString());
    return 0;
  end Main;
end Program;
