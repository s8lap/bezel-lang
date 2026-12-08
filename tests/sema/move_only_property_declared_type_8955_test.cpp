// fix #8955 (§23.5, §15.3, §35.4, v0.361) — a property or indexer whose
// DECLARED type is a move-only value type is not admitted.
//
// THE RULE (§23.5, *Restrictions*, v0.361, verbatim): "Properties and
// indexers whose declared type is a move-only value type (an owning inline
// array or an owning-classified choice, §15.3) are not admitted. A getter
// would need to either copy the move-only value (forbidden by move-only
// semantics) or move it out of the backing storage (which would exchange or
// empty the storage behind a read, conflicting with the property abstraction).
// Programs that need to expose an owning inline-array field interactively use
// a regular public field (with the inline array's `owned` slot marker
// conveying the ownership) or, for transfer-out semantics, an explicit method
// that returns the owned value. This is a general principle, named here:
// accessor read faces are lend-only; transfer-out is a method — a getter never
// transfers ownership out, while `set(owned)` remains the marker-free write
// face (axiom A4; §29.1's `TakeCurrent()` is the standard library's instance
// of the method half)."
//
// THE DEFECT (#8955). The compiler ADMITTED such a property. MEASURED on the
// base r30-c1 (`af51cca67`), `bezelc -c` on the issue's own repro:
//
//     public choice OChoice Text(owned r: Res), Empty; end OChoice;
//     class H
//       private _k: int := 0;
//       public constructor() end constructor;
//       public property P: OChoice
//         get => OChoice.Empty;
//         set => do _k := 1; end;
//       end P;
//     end H;
//
// compiled with NO diagnostic — a SILENT ADMISSION. The same held for the
// owning inline array kind (`[2 owned]Res` and `[2 owned]Res?`) and for an
// indexer whose element type is move-only.
//
// §15.3 names exactly TWO move-only value-type kinds: the owning inline array
// (`[N owned]T` / `[N owned]T?`, §15.1.1) and the owning-classified choice
// (§35.4) — "its nullable wrapper `C?` included (§35.9)". "Move-only
// membership follows from *structure*, never from a declaration form", so the
// decision is `common::isMoveOnlyValueType`, the single authority the §8.6
// boxing rejection and the §28.11 collection-element check also consult.
//
// THE FIX is a DECLARATION-SITE rejection: the property (or indexer) is
// refused where it is declared, so the shape never reaches codegen.
//
// THE ROWS.
//
//   R1  the issue's repro — the owning-classified choice in the block-form
//       property is rejected at its declaration.
//   R2  the owning inline array kind — `[2 owned]Res?` (the nullable
//       spelling) in an auto-property is rejected.
//   R3  the INDEXER form — an indexer whose element type is a move-only value
//       type is rejected (the rule names "Properties AND indexers").
//   R4  BOUNDARY CONTROL — a regular public FIELD of the same move-only type
//       stays admitted: §23.5's own sentence says so ("Programs that need to
//       expose an owning inline-array field interactively use a regular public
//       field"), and §15.3 admits a move-only value as a class field. RED
//       under a plausible wrong fix — one that keys the rule on the declared
//       TYPE NODE without checking the member is a property (the commit body
//       names it).
//   R5  BOUNDARY CONTROL — a property of a NON-move-only type stays admitted:
//       a value-like choice (no `owned` payload, §35.4 rule 3) is an ordinary
//       copyable value type, and an `int` property is not a value type at
//       all. RED under a plausible wrong fix — one that rejects ANY
//       choice-typed property (the commit body names it).
//
// Cite: §23.5, §15.3, §35.4, §35.9, §15.1.1, v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The prelude of every row: a class `Res` (so the owning choice has an
// `owned` class payload, §35.4 rule 1) and the owning choice itself.
const char* kPrelude =
    "module M8955; "
    "public class Res "
    "  public constructor() end constructor; "
    "end Res; "
    "public choice OChoice Text(owned r: Res), Empty; end OChoice; ";

}  // namespace

// R1 — the issue's own repro: the block-form property of an owning-classified
// choice is refused at its declaration.
BEZEL_TEST(sema_move_only_property_declared_type_8955,
           owning_choice_property_is_rejected_at_its_declaration) {
    auto r = runAot(std::string(kPrelude) +
        "public class H "
        "  private _k: int := 0; "
        "  public constructor() end constructor; "
        "  public property P: OChoice "
        "    get => OChoice.Empty; "
        "    set => do _k := 1; end; "
        "  end P; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be declared at"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "owning-classified choice"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§23.5"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§15.3"));
}

// R2 — the owning inline array kind, in the nullable spelling §15.3 names
// ("`[N owned]T` or `[N owned]T?`"), as an auto-property.
BEZEL_TEST(sema_move_only_property_declared_type_8955,
           owning_inline_array_property_is_rejected_at_its_declaration) {
    auto r = runAot(std::string(kPrelude) +
        "public class H "
        "  public constructor() end constructor; "
        "  public property P: [2 owned]Res?; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be declared at"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "owning inline array"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§23.5"));
}

// R3 — the INDEXER form: the rule names "Properties and indexers", and an
// indexer's DECLARED type is its element type.
BEZEL_TEST(sema_move_only_property_declared_type_8955,
           owning_choice_indexer_is_rejected_at_its_declaration) {
    auto r = runAot(std::string(kPrelude) +
        "public class H "
        "  public constructor() end constructor; "
        "  public property [i: int]: OChoice "
        "    get => OChoice.Empty; "
        "  end; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "an indexer may not be declared at"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "owning-classified choice"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§23.5"));
}

// R4 — BOUNDARY CONTROL: a regular public FIELD of the same move-only type
// stays admitted. §23.5's own sentence names the field as the way to expose
// the value, and §15.3 admits a move-only value as a class field.
BEZEL_TEST(sema_move_only_property_declared_type_8955,
           control_a_regular_public_field_of_the_same_type_stays_admitted) {
    auto r = runAot(std::string(kPrelude) +
        "public class H "
        "  public constructor() end constructor; "
        "  public P: OChoice := OChoice.Empty; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// R5 — BOUNDARY CONTROL: a property whose declared type is NOT a move-only
// value type stays admitted — a value-like choice (§35.4 rule 3: no `owned`
// payload, no borrow-bearing payload) is an ordinary copyable value type.
BEZEL_TEST(sema_move_only_property_declared_type_8955,
           control_a_value_like_choice_property_stays_admitted) {
    auto r = runAot(std::string(kPrelude) +
        "public choice Plain Some(n: int), None; end Plain; "
        "public class H "
        "  private _k: int := 0; "
        "  public constructor() end constructor; "
        "  public property P: Plain "
        "    get => Plain.None; "
        "    set => do _k := 1; end; "
        "  end P; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}
