//! case: s22_5_9947
//! doc: spec
//! section: 22.5
//! title: a body record that DECLARES a constructor is constructible with NAMED arguments
//! rule: Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//!   ... every construction site in the language reaches it through the same
//!   binding — a call, a `new` expression, and a record construction alike
//! cites: 9.2, 22.5, 22.7
//! expect: run
//! stdout: 7
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_twin_declared_ctor_named_args). The accepting twin of
//!   s9_2_9002: §22.5 binds a named argument to a declared parameter, and this
//!   record declares one.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record's body DECLARES a constructor with parameters `a` and
// `b`, so §22.5 binds `a := 3` and `b := 4` to exactly those parameters, one
// supplied argument each and each parameter bound once.

public record BoxCN
  public A: int;
  public B: int;
  public constructor(a: int, b: int)
    A := a;
    B := b;
  end constructor;
end BoxCN;

public class Program
  public static method Main()
    var n := new BoxCN(a := 3, b := 4);
    Console.WriteLine(n.A + n.B);
  end Main;
end Program;
