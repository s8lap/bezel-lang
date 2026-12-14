//! case: s2_7_9902
//! doc: spec
//! section: 2.7
//! title: a user class named DateTime keeps its own static method when a method reference is formed
//!   over it
//! rule: 1. **Resolve the leftmost segment `A` as a bare name**: local scope, then the enclosing
//!   type's accessible members **in the position given below**, then the current module's
//!   declarations, then unambiguous imported bare names (per [§2.2](#sec-imports)'s collision
//!   rule), then import aliases. — §2.3 (spec line 164): "every other always-available name may be
//!   shadowed by local declarations under the normal name-resolution rules, and stands in those
//!   rules where an imported bare name does"
//! cites: 2.7, 2.2, 2.3, 27.6
//! expect: run
//! stdout: 99
//! notes: Harvested from the #10712 review's own harvest probes (r46-rev-10710-10712,
//!   probes/p10712_user_type_shadow.bzl). THE SPEC'S VERDICT: the program compiles, runs and
//!   prints `99` — the USER type's own `Parse`, not the built-in's.
//!   THE DECIDING SENTENCES: §2.7 rule 1 (spec line 200) resolves the leftmost segment `A` as a
//!   bare name — "local scope, then the enclosing type's accessible members ... then the current
//!   module's declarations, then unambiguous imported bare names" — and §2.3 (spec line 164) says
//!   "every other always-available name may be shadowed by local declarations under the normal
//!   name-resolution rules, and stands in those rules where an imported bare name does". The
//!   current module's declaration `DateTime` therefore outranks the always-available
//!   `System.DateTime`, so the head of the chain `DateTime.Parse` is the USER class, and the
//!   reference formed over it has the USER's signature `(string) -> int` (§27.6's formed type),
//!   not the built-in's `(string) -> DateTime`.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `99`.
//!   THE MUTANT: the same program with the user class `DateTime` DELETED is REFUSED, rc=1, with
//!   the diagnostic "the initializer for `f` has a type that is not implicitly convertible to the
//!   target type (§5.1)" — the built-in's `Parse` forms `(string) -> DateTime`, which does not fit
//!   the `(string) -> int` slot. So the shadowing is load-bearing, and the row does not rest on a
//!   spelling the compiler happens to accept.
//!   The #10712 review measured the same program on the base leg and on the tip: both print `99`,
//!   unchanged — this row pins the rule, not a recent fix.
//!   The `Guid`/`NewGuid` twin of this shape is not banked here (see the harvest handback's
//!   follow-up list).
//!   THE AUDIT REPORT, EXPLAINED: `corpus.py audit` lists this row in its order-or-count report,
//!   because the quoted §2.7 rule 1 text carries two `then`s within sixty characters ("then the
//!   current module's declarations, then"). The report is about a case that claims an ORDER or a
//!   COUNT and checks only its first line; this case claims no order — its single line, `99`, IS
//!   the user type's own `Parse` result and cannot be produced by the built-in's, so the one line
//!   checks the whole claim completely.
module Conf;
// trace: §2.7 rule 1 (spec line 200): "Resolve the leftmost segment `A` as a bare name: local
// scope, then the enclosing type's accessible members, then the current module's declarations,
// then unambiguous imported bare names". §2.3 (spec line 164): "every other always-available name
// may be shadowed by local declarations under the normal name-resolution rules". The current
// module declares `DateTime`, so the head of the chain `DateTime.Parse` is the USER class and the
// reference formed over it has the USER's signature `(string) -> int` (§27.6's formed type). The
// call returns 99. The program prints 99.
public class DateTime
  public static method Parse(s: string): int
    return 99;
  end Parse;
end DateTime;
public class Program
  public static method Main(): int
    var f: (string) -> int := DateTime.Parse;
    Console.WriteLine(f("x"));
    return 0;
  end Main;
end Program;
