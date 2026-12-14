//! case: s27_6_9916
//! doc: spec
//! section: 27.6
//! title: a method reference passed directly as a call argument computes through it
//! rule: A reference's **formed type** ([§12.7](#sec-type-tests-is-is-not-as) *Function-typed
//!   targets*) is the callee's own signature read as a function type
//! cites: 27.6, 2.5, 22.6
//! expect: run
//! stdout: 2020-01-02T03:04:05
//! notes: Harvested from the #10712 review's own harvest probes (r46-rev-10710-10712,
//!   probes/p_arg_passed_directly.bzl). THE SPEC'S VERDICT: the program compiles, runs and prints
//!   `2020-01-02T03:04:05`.
//!   THE DECIDING SENTENCE: §27.6 (spec line 6400) "A reference's **formed type** ... is the
//!   callee's own signature read as a function type", read with §22.6's *Method-reference
//!   arguments* paragraph, which says the reference is formed per candidate against that
//!   candidate's parameter type. The callee is stdlib §2.5's `public static method Parse(s: string):
//!   DateTime;` (stdlib line 345), so the formed type is `(string) -> DateTime` — exactly the
//!   parameter type of `Apply` — and the call through it parses. The rendering is the ISO 8601
//!   round-trippable form `yyyy-MM-ddTHH:mm:ss` (stdlib §2.5).
//!   THE POSITION IS THE POINT: the reference is not bound to a local first; it is handed to the
//!   callee at the call, so the formation happens against the callee's declared parameter type.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `2020-01-02T03:04:05`.
//!   THE MUTANT: MEASURED BY THIS LANE on the base-leg compiler the #10712 review built
//!   (/var/tmp/bezel-scratch/r46-rev-10710-10712/bezelc-base-7bc6, the base `7bc636c9aa`): the same
//!   program is REFUSED at compile time, rc=1, with the internal diagnostic "lowerExpr returned null
//!   for call argument in buildOrderedArgs — #1386" — the reference at the ARGUMENT position does not
//!   lower at all on the base. So the row pins a behaviour the base did not have.
//!   The bound-to-a-local sibling is s27_6_9911.
module Conf;
// trace: §27.6 (spec line 6400): "A reference's **formed type** is the callee's own signature
// read as a function type", read with §22.6's *Method-reference arguments*: the reference is
// formed per candidate against that candidate's parameter type. `DateTime.Parse` is stdlib §2.5's
// `public static method Parse(s: string): DateTime;` (stdlib line 345), so the formed type is
// `(string) -> DateTime` — exactly `Apply`'s parameter type — and the call through it parses and
// renders the ISO 8601 form (stdlib §2.5). The program prints 2020-01-02T03:04:05.
public class Program
  public static method Apply(f: (string) -> DateTime): DateTime
    return f("2020-01-02T03:04:05");
  end Apply;
  public static method Main(): int
    Console.WriteLine(Apply(DateTime.Parse));
    return 0;
  end Main;
end Program;
