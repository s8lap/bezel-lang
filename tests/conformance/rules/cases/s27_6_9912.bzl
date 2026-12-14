//! case: s27_6_9912
//! doc: spec
//! section: 27.6
//! title: two method references over two built-in members each compute their own value
//! rule: A reference's **formed type** ([§12.7](#sec-type-tests-is-is-not-as) *Function-typed
//!   targets*) is the callee's own signature read as a function type
//! cites: 27.6, 2.5, 2.6
//! expect: run
//! output: 2020-01-02T03:04:05
//!   11111111-1111-1111-1111-111111111111
//! notes: Harvested from the #10712 review's own harvest probes (r46-rev-10710-10712,
//!   probes/p_cache_guid_parse_and_datetime_parse.bzl). THE SPEC'S VERDICT: the program compiles,
//!   runs and prints the two values, one per line.
//!   THE DECIDING SENTENCE: §27.6 (spec line 6400) "A reference's **formed type** ... is the
//!   callee's own signature read as a function type". `DateTime.Parse` (stdlib §2.5 line 345) forms
//!   `(string) -> DateTime` and `Guid.Parse` (stdlib §2.6 line 500) forms `(string) -> Guid` — two
//!   DIFFERENT formed types, each bound to its own slot, so each call reaches its own callee: the
//!   first parses the date-time and renders it as the ISO 8601 form `yyyy-MM-ddTHH:mm:ss` (stdlib
//!   §2.5), the second parses the guid and renders it in the canonical `D` form, hyphenated and
//!   lowercase (stdlib §2.18's `Guid` row: "`D` (hyphenated, lowercase) ... no-format = `D`").
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `2020-01-02T03:04:05` then `11111111-1111-1111-1111-111111111111`.
//!   THE MUTANT: MEASURED BY THIS LANE on the base-leg compiler the #10712 review built
//!   (/var/tmp/bezel-scratch/r46-rev-10710-10712/bezelc-base-7bc6, the base `7bc636c9aa`): the same
//!   program COMPILES, rc=0, and then SEGFAULTS — run rc=139 (SIGSEGV), no stdout. So the row pins a
//!   behaviour the base did not have. The two renderings differ, so a conflation of the two
//!   references (one thunk serving both) would print the same value twice and fail this row.
//!   SCOPE — THE #10719 QUESTION IS NOT BANKED: both slots here are the EXACT formed types. The
//!   contested shape is the NULLABLE LIFT of a record-typed return slot, `(string) -> DateTime? :=
//!   DateTime.Parse` (issue #10719, an OPEN spec-question). No case in this commit banks that
//!   shape, and this one does not touch it.
//!   The single-reference sibling is s27_6_9911.
module Conf;
// trace: §27.6 (spec line 6400): "A reference's **formed type** is the callee's own signature
// read as a function type". `DateTime.Parse` forms `(string) -> DateTime` (stdlib §2.5 line 345)
// and `Guid.Parse` forms `(string) -> Guid` (stdlib §2.6 line 500) — two different formed types, so
// each call reaches its own callee. The date-time renders as the ISO 8601 form (stdlib §2.5) and
// the guid in the canonical hyphenated lowercase `D` form (stdlib §2.18). The program prints
// 2020-01-02T03:04:05 and then 11111111-1111-1111-1111-111111111111.
public class Program
  public static method Main(): int
    var f1: (string) -> DateTime := DateTime.Parse;
    var f2: (string) -> Guid := Guid.Parse;
    var a := f1("2020-01-02T03:04:05");
    var b := f2("11111111-1111-1111-1111-111111111111");
    Console.WriteLine(a);
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
