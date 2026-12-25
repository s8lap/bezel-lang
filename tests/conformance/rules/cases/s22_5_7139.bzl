//! case: s22_5_7139
//! doc: spec
//! section: 22.5
//! title: a named argument at a stdlib generic factory binds the parameter it names
//! rule: public static method FromResult<T>(value: T): Task<T>;
//!   ... Each supplied argument binds exactly one parameter and each parameter is bound by
//!   at most one supplied argument
//! cites: 22.5, 6.7
//! expect: run
//! stdout: 42
//! issue: 11466
//! notes: Harvested from the #11466 review's corpus-candidates
//!   (l22_5_11466_0001). The stdlib declares
//!   `public static method FromResult<T>(value: T): Task<T>;` (stdlib §6.7), so
//!   the argument named `value` binds the parameter of that name, and the
//!   task's result is the value that was supplied. The corpus's own search
//!   for this rule ("Each supplied argument binds exactly one parameter")
//!   found the console rows s22_5_7010 and s22_5_7012, which are a reject
//!   and its accepting twin at the built-in console; this row is the pair at
//!   a stdlib generic factory, and its refusing twin is s22_5_7140.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    using var t := Task.FromResult<int>(value := 42);
    Console.WriteLine(t.Result);
    return 0;
  end Main;
end Program;
