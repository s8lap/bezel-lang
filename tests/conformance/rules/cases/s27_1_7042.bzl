//! case: s27_1_7042
//! doc: spec
//! section: 27.1
//! title: a named argument at a call through a function-typed value is refused
//! rule: A call through a function-typed value admits no named argument (#4085).
//!   ... The named form (`Identifier :=`, §22.5) at an invocation whose callee is a
//!   function-typed value — a parameter, local, field, or property of function type,
//!   or any expression of one — is a compile error naming this rule
//! cites: 27.1, 22.5
//! expect: reject
//! diagnostic: not admitted at a function-value call site
//! notes: Harvested from the #9984 review's function-value family (§27.1). The
//!   callee `g` is a local of function type, so the call is a call through a
//!   function-typed value, and the named form is a compile error there: a
//!   function type's parameter names are declaration-internal, not caller-bindable
//!   API surface.
module Conf;
import System;
public class Program
  public static method Main(): int
    var g := lambda(x: int) => x + 1;
    Console.WriteLine(g(x := 1).ToString());
    return 0;
  end Main;
end Program;
