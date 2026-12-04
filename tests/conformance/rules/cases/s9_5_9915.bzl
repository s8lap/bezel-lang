//! case: s9_5_9915
//! doc: spec
//! section: 9.5
//! title: a with-clause over a declared constructor replaces the field without re-running the constructor
//! rule: `with` copies field values directly; it does not invoke the record's
//!   constructor.
//!   ... Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//! cites: 9.2, 9.5, 22.5, 22.7
//! expect: run
//! stdout: 2
//! issue: 10232
//! notes: Harvested from the #10232 review (the accepting twin of
//!   s9_2_9003). §9.5 says the `with` copies field values directly and does
//!   not invoke the record's constructor — which is why it cannot supply one.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record DECLARES a constructor, so the `new`'s argument list
// binds it; the `with` clause then replaces the field. §9.5 says the `with`
// copies the field value directly and does not re-run the constructor, so the
// value printed is the replacement, not the constructor's.

public record BoxW2
  public Value: int;
  public constructor(v: int)
    Value := v;
  end constructor;
end BoxW2;

public class Program
  public static method Main()
    var b := new BoxW2(1) with(Value := 2);
    Console.WriteLine(b.Value);
  end Main;
end Program;
