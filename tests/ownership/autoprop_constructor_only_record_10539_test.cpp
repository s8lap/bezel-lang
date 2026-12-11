// Spec-derived tests for fix #10539 — §7.9 / §9.9 / §17.11 / §22.7
// (v0.361): the OWNERSHIP pass's no-constructor screen must refuse an
// AUTO-PROPERTY of a CONSTRUCTOR-ONLY RECORD type, exactly as it refuses
// the field twin.
//
// §7.9, verbatim (v0.361), *Default initialization*: "A field whose type is
// not defaultable — a non-nullable reference type, a choice, or a value type
// with a non-defaultable component — requires an explicit initializer: a
// field initializer, or assignment in every constructor … The compiler emits
// a definite-assignment error if neither path supplies a value."
//
// §9.9, verbatim (v0.307, proposal 0107): a CONSTRUCTOR-ONLY RECORD — a body
// record whose constructor carries a contract clause — is not defaultable
// (§17.11's "Not defaultable" list names it directly), so default
// initialization of `R`-typed storage (§7.9) would leave the slot holding a
// value with no constructor behind it, in violation of §9.9's provenance
// property.
//
// §22.7, verbatim (v0.361): "Direct field assignments and reads, and
// **auto-property** assignments and reads (compiler-known storage, §23.1 —
// each is the backing field's assignment or read, and the assignment counts
// toward the gate), are not observations — they keep their existing
// definite-assignment rules (§28.8.1, constructors paragraph)." So an
// auto-property's backing storage IS a field.
//
// The screen under test is Ownership.cpp's `checkOwnedFieldDA`, reached
// through `isNonNullableReferenceAutoProp` — the ownership mirror of
// DefiniteAssignment.cpp's `isSevenNineStrictAutoProp`. It reports the "no
// constructor at all" case, which the definite-assignment pass's
// per-constructor walk never visits (a class with no ConstructorDecl is not
// walked there), so this is the only screen that catches the shape below.
//
// Before the fix, the CONSTRUCTOR-ONLY-RECORD row of §7.9's classification
// was absent from BOTH of this pass's screens, so a class with no
// constructor and such a storage compiled clean — and the synthesized
// default construction could not supply a value for it.
//
// Each row below is RED on the pre-fix base (it compiled) and GREEN with the
// fix. The admitting controls — a storage with an initializer, a storage
// assigned in every constructor, a DEFAULTABLE record type, a NULLABLE
// record type — are spec-decided and green on the base, so they live in the
// conformance corpus, not here.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A constructor-only record: body form, one readonly auto-property, a single
// requires-clause-carrying constructor (§9.9, v0.307, proposal 0107).
const char* kPort =
    "record Port "
    "  public readonly property Value: int; "
    "  public constructor(value: int) "
    "    requires(value >= 0 and value <= 65535) "
    "    Value := value; "
    "  end constructor; "
    "end Port; ";

// Asserts a clean, real-location §7.9 rejection of a constructor-only-typed
// storage in a class with NO constructor, with the no-constructor screen's
// diagnostic.
void expectNoCtorStorageRejected(const std::string& program,
                                  const std::string& name) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ("non-nullable field `" + name +
            "` needs an initializer or a constructor that assigns it")
                .c_str()));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§7.9"));
}

}  // namespace

// The no-constructor form of the issue's shape: a class whose auto-property
// is a constructor-only record type, with NO constructor at all — so nothing
// assigns the backing storage and the synthesized default construction
// cannot satisfy §7.9. This is the screen `checkOwnedFieldDA` owns.
BEZEL_TEST(ownership_autoprop_constructor_only_record_10539,
           class_autoprop_constructor_only_record_no_ctor_rejected_spec_7_9_9_9) {
    expectNoCtorStorageRejected(
        std::string("module M; ") + kPort +
        "public class Box "
        "  public property P: Port; "
        "end Box; "
        "public class C "
        "  public static method Main(): int "
        "    var b := new Box(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end C;",
        "P");
}

// The FIELD twin of the same shape: §7.9's rule is the same rule for the
// field's storage (§22.7), so the no-constructor screen refuses it the same
// way — the row the shared classification makes the two screens agree on.
BEZEL_TEST(ownership_autoprop_constructor_only_record_10539,
           class_field_constructor_only_record_no_ctor_rejected_spec_7_9_9_9) {
    expectNoCtorStorageRejected(
        std::string("module M; ") + kPort +
        "public class Box "
        "  public v: Port; "
        "end Box; "
        "public class C "
        "  public static method Main(): int "
        "    var b := new Box(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end C;",
        "v");
}
