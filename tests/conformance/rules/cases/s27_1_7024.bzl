//! case: s27_1_7024
//! doc: spec
//! section: 27.1
//! title: a function value called with the matching argument count is admitted
//! rule: Calls are positional. ... a function type declares no defaults, so §22.5's
//!   optional-parameter and named-binding machinery is never reached.
//! cites: 27.1, 22.5
//! expect: run
//! output: 10\n10
//! notes: The accepting twin of s27_1_7023: the same value, called with one
//!   argument per slot. The callee's write through the `ref` alias is visible
//!   in the caller.
module Conf;
public class Program
  public static method Main(): int
    var g := lambda(ref x: int, y: string) => do x := x + y.Length; return x; end;
    var a := 7;
    Console.WriteLine(g(ref a, "abc").ToString());
    Console.WriteLine(a.ToString());
    return 0;
  end Main;
end Program;
