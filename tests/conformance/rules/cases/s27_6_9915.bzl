//! case: s27_6_9915
//! doc: spec
//! section: 27.6
//! title: a built-in's ParseOrNull call at a nullable slot is admitted and carries the value
//! rule: public static method ParseOrNull(s: string): DateTime?;
//! cites: 27.6, 2.5, 5.1, 7.2
//! expect: run
//! stdout: parsed 2020-01-02T03:04:05
//! notes: Harvested from the #10710 review's harvest material (r46-prod-10710,
//!   corpus-candidates/parse_or_null_call_at_the_nullable_slot_still_prints.bzl — the review's
//!   "must still be admitted" twin). THE SPEC'S VERDICT: the program compiles, runs and prints
//!   `parsed 2020-01-02T03:04:05`.
//!   THE DECIDING SENTENCE: stdlib §2.5's declaration (stdlib line 347)
//!   `public static method ParseOrNull(s: string): DateTime?;` — the call's result type is the
//!   built-in's own NULLABLE form, so the explicitly nullable slot `var x: DateTime?` is the very
//!   type the call produces (§5.1 admits the identity and the nullable forms, §7.2 the nullable
//!   form of a value type), and the slot holds the PARSED value rather than a degraded zero. The
//!   rendering is the ISO 8601 round-trippable form `yyyy-MM-ddTHH:mm:ss` (stdlib §2.5's
//!   `public method ToString(): string; // ISO 8601: "yyyy-MM-ddTHH:mm:ss"`).
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `parsed 2020-01-02T03:04:05`.
//!   THE MUTANT: MEASURED BY THIS LANE on the base-leg compiler the #10710 review built
//!   (/var/tmp/bezel-scratch/r46-rev-10710-10712/bezelc-base-7bc6, the base `7bc636c9aa`): the same
//!   program prints the SAME line — this row is base-GREEN, so it is a "must still be admitted" row: it
//!   pins that the class-typed ParseOrNull call keeps being ADMITTED at a nullable slot, which a
//!   fix that tightened the built-in arm must not break. The inferred-slot sibling, which is
//!   RED-on-base, is s27_6_9914.
//!   SCOPE — THE #10719 QUESTION IS NOT BANKED: this is a CALL, not a method reference, and no
//!   function type appears in it. The contested shape is the NULLABLE LIFT of a record-typed
//!   RETURN SLOT in a formed reference, `(string) -> DateTime? := DateTime.Parse` (issue #10719,
//!   an OPEN spec-question). No case in this commit banks that shape.
module Conf;
// trace: stdlib §2.5 (line 347) declares `public static method ParseOrNull(s: string): DateTime?;`
// — the call's result type is the built-in's own nullable form, so the explicitly nullable slot
// `var x: DateTime?` is the type the call produces and holds the PARSED value, rendered in the
// ISO 8601 round-trippable form (stdlib §2.5). The program prints parsed 2020-01-02T03:04:05.
public class Program
  public static method Main(): int
    var x: DateTime? := DateTime.ParseOrNull("2020-01-02T03:04:05");
    if x <> null then
      Console.WriteLine($"parsed {x}");
    end if;
    return 0;
  end Main;
end Program;
