// Regression tests for issue #10266 — a bare `move` of a NON-nullable owned
// field inside a CONSTRUCTOR body is a compile error (§28.8.1 *The replacing
// `move`*).
//
// Spec (§28.8.1, v0.336 — the replacing `move`; §28.8.1 *Constructors and
// destructors*, v0.337; K9.3, v0.337):
//
//   "Where the location's declared type is **nullable** — read as declared:
//    `T?`, a nullable slot type, and not a bare type parameter `T`, whatever its
//    substitution — the `with` clause may be omitted: `move x.f` stores
//    `null`. Where it is not, the clause is required; its absence is a compile
//    error naming the two remedies — `move x.f with fresh`, or a nullable
//    declaration ..."
//
//   "Inside a constructor body, the field has no value to move until it has
//    been assigned ... After the first assignment, the replacing `move` is
//    admitted as in any other body."
//
//   "no body takes a non-nullable owned location bare"  (K9.3)
//
// ⇒ in a constructor body the admitted take of an owned field is the replacing
// `move` (`move x.f with e`); the BARE take of a NON-nullable owned field is a
// compile error AT THE `move`.
//
// MEASURED on the base (r30-c1 @ 19a76fd58, `bezelc` built there): the issue's
// own repro is ACCEPTED (rc=0) — a silent acceptance. The compiler rejected
// the bare take of a non-nullable owned field only INDIRECTLY, through the
// restoration window §28.8.1's v0.336 replacing `move` deleted: the at-exit
// "left in moved-from state" report fires only when the field is NOT restored
// before the body's exit, so a constructor that restores the field (as the
// issue's repro does) slipped through. The required-`with` diagnostic itself
// was implemented nowhere — it is #5923's item 3.
//
// THE ROWS.
//
// (1) The raise row — the issue's repro, verbatim: a NON-nullable owned field
//     assigned, then taken BARE inside the constructor body, then reassigned.
//     REJECTED at the `move` with the diagnostic naming the required `with`
//     clause. FAILS on the base: the program compiles there, so `r.ran` is
//     true and the row's expectations fail.
//
// (2) The admitting twin — the same shape with a NULLABLE owned field. A bare
//     take of a NULLABLE location is the replacing `move` and stores `null`
//     (§28.8.1), so it is admitted, and the field reads null afterwards. This
//     row is the over-rejection control: it is RED under a fix that rejects
//     the bare take without reading the location's DECLARED nullability (the
//     plausible wrong fix the commit body names). It is green on the base —
//     the base admits it too — so it pins the BOUNDARY of the fix, not a
//     regression.
//
// A THIRD shape, the replacing `move` itself (`move x.f with e`), is NOT
// pinned here: the compiler rejects that spelling today with its own
// diagnostic ("the replacing `move` (`move loc with e`) is not yet supported
// by this compiler", tracker #5923), so a row for it would be green on the
// base and pin nothing. This fix does not touch that verdict; the
// handback's probe table carries the measurement.
//
// The oracle is `runAot` (the strict AOT path: a fork-isolated in-process
// `Driver::compileFile`, a clang link and a native exec). The JIT harness is
// deprecated. The ASan leg is not required for this change: it is a
// compile-time rejection in the type checker — no allocation, no layout, no
// retain/release — and the control row's emitted code is unchanged by
// construction (the check reports and nothing else, so a program it does not
// reject lowers exactly as it did before).

#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"           // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's repro, verbatim: a NON-nullable owned field, assigned, then
// taken BARE inside the constructor body, then reassigned.
const char* kCtorNonNullableBare =
    "module M; "
    "class Res "
    "  destructor "
    "  end destructor; "
    "end Res; "
    "class Program "
    "  public owned R: Res; "
    "  public constructor() "
    "    this.R := new Res(); "
    "    using var x := move this.R; "
    "    this.R := new Res(); "
    "  end constructor; "
    "  public static method Main(): int "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// The admitting twin: the same shape with a NULLABLE owned field. The bare
// take stores `null` (§28.8.1), so it is admitted — and the field reads null
// afterwards, which the printed line observes.
const char* kCtorNullableBare =
    "module M; "
    "class Res "
    "  public readonly property Name: string; "
    "  public constructor(name: string) Name := name; end constructor; "
    "end Res; "
    "class Program "
    "  public owned R: Res?; "
    "  public constructor() "
    "    this.R := new Res(\"first\"); "
    "    using var x := move this.R; "
    "    Console.WriteLine($\"{x!.Name} {this.R = null}\"); "
    "    this.R := new Res(\"second\"); "
    "  end constructor; "
    "  public static method Main(): int "
    "    using var p := new Program(); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// ===========================================================================
// THE RAISE ROW — the issue's repro: a bare `move` of a NON-nullable owned
// field inside a CONSTRUCTOR body.
// ===========================================================================

// §28.8.1 (v0.336) *The replacing `move* + *Constructors and destructors*
// (v0.337), K9.3 (v0.337): the `with` clause is required at a non-nullable
// location, and in a constructor body the admitted take is the replacing
// `move`. REJECTED at the `move`.
//
// FAILS on the base (r30-c1 @ 19a76fd58): the program COMPILES there (the
// restoration window is closed by the reassignment), so `r.ran` is true and
// this row's expectations fail.
BEZEL_TEST(ctor_move_nonnullable_owned_field_requires_with_10266,
           ctor_bare_move_of_nonnullable_owned_field_is_rejected_spec_28_8_1) {
    auto r = runAot(kCtorNonNullableBare);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The diagnostic is named explicitly, so a DIFFERENT rule rejecting this
    // program cannot make the row pass (the #2988 "which rule fired"
    // discipline).
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "the `with` clause is required"));
    // A real compile-time rejection at a real source location — not a crash,
    // a hang or a sanitizer report wearing a diagnostic's clothes.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ===========================================================================
// THE ADMITTING TWIN — the same shape at a NULLABLE owned field.
// ===========================================================================

// §28.8.1 (v0.336): "Where the location's declared type is **nullable** ...
// the `with` clause may be omitted: `move x.f` stores `null`." So the bare
// take of a NULLABLE owned field inside a constructor body is the replacing
// `move` and is ADMITTED — and the field holds `null` afterwards.
//
// The over-rejection control: RED under a fix that rejects the bare take
// without reading the location's DECLARED nullability.
BEZEL_TEST(ctor_move_nonnullable_owned_field_requires_with_10266,
           ctor_bare_move_of_nullable_owned_field_is_admitted_spec_28_8_1) {
    auto r = runAot(kCtorNullableBare);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The take stored `null`: the field reads null right after it, and the
    // taken value is the one the taker holds.
    BEZEL_EXPECT_TRUE(r.stdoutText.find("first True") != std::string::npos);
}
