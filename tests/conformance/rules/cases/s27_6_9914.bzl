//! case: s27_6_9914
//! doc: spec
//! section: 27.6
//! title: a built-in's ParseOrNull call carries the built-in's own nullable result type
//! rule: public static method ParseOrNull(s: string): Guid?;
//! cites: 27.6, 2.6, 5.1, 1
//! expect: run
//! output: parsed 11111111-1111-1111-1111-111111111111
//!   null
//! notes: Harvested from the #10710 review's harvest material (r46-prod-10710,
//!   corpus-candidates/guid_parse_or_null_call_computes.bzl). THE SPEC'S VERDICT: the program
//!   compiles, runs and prints `parsed 11111111-1111-1111-1111-111111111111` then `null`.
//!   THE DECIDING SENTENCE: stdlib §2.6's declaration (stdlib line 502)
//!   `public static method ParseOrNull(s: string): Guid?;` — the call's result type is the
//!   built-in's OWN nullable form, so the inferred local `g` is a `Guid?` that holds the PARSED
//!   value. The stdlib's own note on the same declaration (lines 502-503) states the tier's
//!   contract: "null exactly where Parse(s) raises; otherwise the parsed value" — so the second
//!   call, on "not-a-guid", yields `null`. The rendering is the canonical `D` form, hyphenated and
//!   lowercase (stdlib §2.18's `Guid` row: "`D` (hyphenated, lowercase) ... no-format = `D`").
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints the two lines above.
//!   THE MUTANT: MEASURED BY THIS LANE on the base-leg compiler the #10710 review built
//!   (/var/tmp/bezel-scratch/r46-rev-10710-10712/bezelc-base-7bc6, the base `7bc636c9aa`): the same
//!   program prints `parsed 0` then `null` — the DEGRADED zero value instead of the parsed guid. So
//!   the row pins a behaviour the base did not have: the call's result type really is the built-in's
//!   own nullable form, carrying the parsed value.
//!   The DateOnly and TimeOnly arms of this family are the same shape over other stdlib types and
//!   are not banked here (see the harvest handback's follow-up list).
//!   The typed-slot sibling is s27_6_9915.
module Conf;
// trace: stdlib §2.6 (line 502) declares `public static method ParseOrNull(s: string): Guid?;` —
// the call's result type is the built-in's own nullable form, so the inferred local `g` is a
// `Guid?` holding the PARSED value, rendered in the canonical hyphenated lowercase `D` form
// (stdlib §2.18). The same declaration's note states the tier's contract — "null exactly where
// Parse(s) raises; otherwise the parsed value" — so the call on "not-a-guid" yields `null`. The
// program prints `parsed 11111111-1111-1111-1111-111111111111` and then `null`.
public class Program
  public static method Main(): int
    var g := Guid.ParseOrNull("11111111-1111-1111-1111-111111111111");
    if g <> null then
      Console.WriteLine($"parsed {g.ToString()}");
    end if;
    var bad := Guid.ParseOrNull("not-a-guid");
    if bad = null then
      Console.WriteLine("null");
    end if;
    return 0;
  end Main;
end Program;
