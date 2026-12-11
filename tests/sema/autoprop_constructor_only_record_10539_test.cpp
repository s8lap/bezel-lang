// Spec-derived tests for fix #10539 — §7.9 / §9.9 / §17.11 / §22.7
// (v0.361): an AUTO-PROPERTY of a CONSTRUCTOR-ONLY RECORD type is
// §7.9-strict backing storage — the constructor must initialize it,
// exactly like the field twin.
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
// auto-property's backing storage IS a field, and §7.9's must-initialize rule
// reaches it.
//
// Before the fix, the CONSTRUCTOR-ONLY-RECORD row of §7.9's classification
// lived in the FIELD screen alone — `isSevenNineStrictField`
// (DefiniteAssignment.cpp) carried it, `isSevenNineStrictAutoProp` did not —
// so `public property P: Port;` (Port a constructor-only record) compiled
// with no initializer and no assigning constructor, and the backing slot was
// then observed unset. Its field twin `public v: Port;` was refused by
// #4699's fix all along.
//
// Each row below is RED on the pre-fix base (it compiled) and GREEN with the
// fix. The admitting controls — an auto-property with an initializer, an
// auto-property assigned whole in every constructor, an auto-property of a
// DEFAULTABLE record type, and an auto-property of a NULLABLE constructor-
// only record type — are spec-decided and green on the base, so they live in
// the conformance corpus, not here.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A constructor-only record: body form, one readonly auto-property, a single
// requires-clause-carrying constructor (§9.9, v0.307, proposal 0107). Its own
// field is a defaultable value type, so nothing but the §9.9 property makes
// its storage non-defaultable.
const char* kPort =
    "record Port "
    "  public readonly property Value: int; "
    "  public constructor(value: int) "
    "    requires(value >= 0 and value <= 65535) "
    "    Value := value; "
    "  end constructor; "
    "end Port; ";

// Asserts a clean, real-location §7.9 rejection of a constructor-only-typed
// storage that lacks an initializer, with the diagnostic naming the §9.9
// reason — the field twin's exact diagnostic (the auto-property twin's is
// now the same one).
void expectCtorOnlyStorageRejected(const std::string& program,
                                   const std::string& name) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ("constructor does not initialize non-nullable field `" + name +
            "`")
                .c_str()));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§7.9"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "constructor-only record"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§9.9"));
}

}  // namespace

// Issue #10539's repro, verbatim: a class whose AUTO-PROPERTY has a
// constructor-only record type, with a constructor that assigns nothing.
// Pre-fix: compiled clean, and the backing slot was then observed unset.
BEZEL_TEST(sema_autoprop_constructor_only_record_10539,
           class_autoprop_constructor_only_record_unassigned_rejected_spec_7_9_9_9_22_7) {
    expectCtorOnlyStorageRejected(
        std::string("module M; ") + kPort +
        "public class Box "
        "  public property P: Port; "
        "  public constructor() end constructor; "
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

// The RECORD form: a record's auto-property backing storage is the same
// storage shape a class field's is (§22.7), so §7.9's rule reaches it the
// same way.
BEZEL_TEST(sema_autoprop_constructor_only_record_10539,
           record_autoprop_constructor_only_record_unassigned_rejected_spec_7_9_9_9_22_7) {
    expectCtorOnlyStorageRejected(
        std::string("module M; ") + kPort +
        "public record Box "
        "  public property P: Port; "
        "  public constructor() end constructor; "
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
