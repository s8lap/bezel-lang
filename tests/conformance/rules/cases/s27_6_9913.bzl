//! case: s27_6_9913
//! doc: spec
//! section: 27.6
//! title: a method reference bound to a value-typed slot is rejected, the formed type being a
//!   function type
//! rule: The reference's signature must be compatible with the target function type: its parameter
//!   and return types unify with the target's under the standard implicit-conversion rules
//!   ([§5.1](#sec-implicit-conversions)) — §5.1 (spec line 701) "A value of one type implicitly
//!   converts to another when no programmer-visible information is lost"
//! cites: 27.6, 5.1, 2.6
//! expect: reject
//! diagnostic: not implicitly convertible
//! notes: Harvested from the #10712 review's harvest material (r46-prod-10710,
//!   corpus-candidates/guid_new_guid_reference_at_the_result_type_slot_is_refused.bzl).
//!   THE SPEC'S VERDICT: REJECT.
//!   THE DECIDING SENTENCES: §27.6 (spec line 6400) "The reference's signature must be compatible
//!   with the target function type: its parameter and return types unify with the target's under the
//!   standard implicit-conversion rules (§5.1)", and §5.1 (spec line 701) "A value of one type
//!   implicitly converts to another when no programmer-visible information is lost". The callee is
//!   stdlib §2.6's `public static method NewGuid(): Guid;` (stdlib line 490), so the formed type is
//!   `() -> Guid` — a FUNCTION type. The slot `var g: Guid` is a value-typed slot, and §5.1's table
//!   has no row converting a function type to a value type, so the initializer's type is not
//!   implicitly convertible to the target type and the binding is a compile error.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): REFUSED, rc=1,
//!   with the diagnostic "the initializer for `g` has a type that is not implicitly convertible to
//!   the target type (§5.1)" — the §5.1 sentence the rule names.
//!   THE MUTANT: the same program with the slot made a FUNCTION slot (`var g: () -> Guid := Guid.
//!   NewGuid;`) compiles, rc=0, and the call through it returns a new guid — so the refusal is
//!   about the SLOT's type and not about the reference itself.
//!   THE DELETION TEST: delete the binding (and with it the use of `g`) and the remainder — the
//!   reference formation on its own — compiles, so this case has one ground for rejection and no
//!   second.
//!   The accepting twin at the exact formed-type slot is s27_6_9911.
module Conf;
// trace: §27.6 (spec line 6400): "The reference's signature must be compatible with the target
// function type: its parameter and return types unify with the target's under the standard
// implicit-conversion rules (§5.1)". `Guid.NewGuid` is stdlib §2.6's `public static method NewGuid():
// Guid;` (stdlib line 490), so the formed type is `() -> Guid`. The slot is `var g: Guid`, a
// value-typed slot; §5.1 (spec line 701) "A value of one type implicitly converts to another when no
// programmer-visible information is lost" admits no conversion from a function type to a value type,
// so the initializer's type is not implicitly convertible to the target type and the binding is a
// compile error.
public class Program
  public static method Main(): int
    var g: Guid := Guid.NewGuid;
    Console.WriteLine(g);
    return 0;
  end Main;
end Program;
