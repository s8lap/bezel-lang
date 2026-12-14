//! case: s27_6_9911
//! doc: spec
//! section: 27.6
//! title: a method reference to a built-in's static Parse forms its function type and computes
//! rule: A reference's **formed type** ([§12.7](#sec-type-tests-is-is-not-as) *Function-typed
//!   targets*) is the callee's own signature read as a function type
//! cites: 27.6, 2.5, 2.6
//! expect: run
//! stdout: 2020-01-02T03:04:05
//! notes: Harvested from the #10712 review's harvest material (r46-prod-10710,
//!   corpus-candidates/guid_parse_reference_computes.bzl — the DateTime arm of the same family is
//!   the review's own probe p_cache_datetime_parse_and_parseornull.bzl, whose sibling reference
//!   makes the case's shape; the review measured the DateTime arm on the base leg 7bc636c9aa).
//!   THE SPEC'S VERDICT: the program compiles, runs and prints `2020-01-02T03:04:05`.
//!   THE DECIDING SENTENCE: §27.6 (spec line 6400) "A reference's **formed type** ... is the
//!   callee's own signature read as a function type". The callee is stdlib §2.5's
//!   `public static method Parse(s: string): DateTime;` (stdlib line 345), so the formed type is
//!   `(string) -> DateTime` — EXACTLY the slot the reference is bound to, with no conversion and no
//!   adapter. The call through the formed value parses, and the no-argument `ToString()` renders the
//!   round-trippable ISO 8601 form `yyyy-MM-ddTHH:mm:ss` (stdlib §2.5's `public method ToString():
//!   string; // ISO 8601: "yyyy-MM-ddTHH:mm:ss"`).
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `2020-01-02T03:04:05`.
//!   THE MUTANT: MEASURED BY THIS LANE on the base-leg compiler the #10712 review built
//!   (/var/tmp/bezel-scratch/r46-rev-10710-10712/bezelc-base-7bc6, the base `7bc636c9aa`): the same
//!   program COMPILES, rc=0, and then SEGFAULTS — run rc=139 (SIGSEGV), no stdout. So the row pins a
//!   behaviour the base did not have.
//!   SCOPE — THE #10719 QUESTION IS NOT BANKED: the slot here is the EXACT formed type,
//!   `(string) -> DateTime`. The contested shape is the NULLABLE LIFT of a record-typed return
//!   slot, `(string) -> DateTime? := DateTime.Parse` (issue #10719, an OPEN spec-question: §27.1.1
//!   makes record-typed slots invariant, and the built-in arm's §5.1 slot check and the general
//!   formation path disagree about the lift). No case in this commit banks that shape, and this one
//!   does not touch it.
//!   The two-formed-references sibling is s27_6_9912; the mismatched-slot refusal is s27_6_9913.
module Conf;
// trace: §27.6 (spec line 6400): "A reference's **formed type** is the callee's own signature
// read as a function type". `DateTime.Parse` is stdlib §2.5's `public static method Parse(s: string):
// DateTime;` (stdlib line 345), so the formed type is `(string) -> DateTime` — the slot the
// reference is bound to, exactly. The call through the formed value parses "2020-01-02T03:04:05",
// and the no-argument `ToString()` renders the ISO 8601 round-trippable form (stdlib §2.5). The
// program prints 2020-01-02T03:04:05.
public class Program
  public static method Main(): int
    var f: (string) -> DateTime := DateTime.Parse;
    var x := f("2020-01-02T03:04:05");
    Console.WriteLine(x.ToString());
    return 0;
  end Main;
end Program;
