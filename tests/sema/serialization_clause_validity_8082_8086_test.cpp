// fix #8082, #8083, #8084, #8085, #8086 — the §9.8 (v0.376) `serialized`
// clause rules, stated ONCE and enforced at every site a clause can appear.
//
// THE CAUSE. The clause's rules were enforced PER-KIND, each at the sites
// that happened to implement one of them, and NOWHERE for the rest:
//
//   * the `$`-rename reservation existed for a record's positional field, a
//     record's auto-property, a choice's case and a choice's payload, and a
//     class's auto-property — but NOT for an enum constant;
//   * the defaultability rule for `skip` / `optional` existed for a record's
//     components (and only for §17.11's ENUM row) and for a choice payload's
//     `skip` — nowhere else, and never for §17.11's other rows;
//   * "the string must be a NON-EMPTY literal" existed NOWHERE;
//   * "a `serialized` clause on a type outside synthesis is inert" existed
//     NOWHERE;
//   * `skip` / `optional` on an enum constant existed NOWHERE.
//
// The rules are the rules; only the site differed. They are now stated once,
// in `Resolver::checkSerializedClauseValidity` (src/sema/
// TypeResolution_Checks.cpp), and every clause-bearing site goes through
// them.
//
// THE RULES (spec §9.8 v0.376, *Field-name customization*):
//
//   R1  "A `serialized` clause on a member of a type that declares no
//        serialization conformance, or on a member of a type whose
//        serialization is hand-written (synthesis suppressed — see below),
//        is a compile error: the clause only has meaning as an input to
//        synthesis."
//   R2  "The string must be a non-empty literal and must be unique among
//        the serialized names of the type's components".
//   R3  "A `serialized skip` component whose type is not defaultable
//        (§17.11) is a compile error at the conformance declaration (the
//        synthesized `Deserialize` would have no value to construct with)"
//        — and, for `serialized optional`, the identical rule ("a missing
//        field would have no value to supply").
//   R4  "Not admitted on enum constants (Appendix A grammar note): an enum
//        value is a single member, not an omittable field" — and, at §9.8's
//        choice rule, on a choice case ("a case is not omittable").
//
// VERIFY-FIRST (scripts/agent_check.sh --probe, pre-fix `bezelc`): every
// program below compiled with rc=0 and printed no diagnostic at all.
//
// All types/methods verified against Bezel_Language_Spec.md. No invented
// APIs.

#include <string>
#include <string_view>

#include "sema/ExprTypecheck.hpp"
#include "sema/SemaContext.hpp"
#include "sema/TypeResolution.hpp"
#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// A driver-level (AOT) rejection row: the whole pipeline must refuse the
// program, naming the given diagnostic substring, and must never crash /
// signal / IR-verifier-fail — distinguishing "rejected correctly" from
// "died" (the same discipline as fix #4500's `expectDriverRejectsBoolArithmetic`).
void expectDriverRejectsWithText(const std::string& src, const char* needle) {
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "Assertion"));
}

}  // namespace

// ===========================================================================
// #8082 — `serialized skip` / `serialized optional` on a non-defaultable
// component. §9.8 v0.376: "A `serialized skip` component whose type is not
// defaultable (§17.11) is a compile error at the conformance declaration (the
// synthesized `Deserialize` would have no value to construct with)" — and,
// for `optional`, "A `serialized optional` component whose type is not
// defaultable (§17.11) is a compile error at the conformance declaration (a
// missing field would have no value to supply), exactly as for `serialized
// skip` below".
// ===========================================================================

// The corpus repro (s9_8_0030), verbatim: `string` is a non-nullable
// reference type, so `default(string)` does not exist (§17.11).
BEZEL_TEST(sema_serialization_clause_validity_8082,
           skip_on_non_defaultable_string_field_rejected_spec_9_8_17_11) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Login(Id: int, Token: string serialized skip): "
        "ISerializable, IDeserializable;",
        "defaultable");
}

// The body-record auto-property form of the same rule — the OTHER clause
// site, exercised independently so a fix scoped to only one branch would
// still be caught.
BEZEL_TEST(sema_serialization_clause_validity_8082,
           skip_on_non_defaultable_string_property_rejected_spec_9_8_17_11) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Login: ISerializable, IDeserializable "
        "  public readonly property Id: int; "
        "  public readonly property Token: string serialized skip; "
        "  public constructor(id: int, token: string) "
        "    Id := id; Token := token; "
        "  end constructor; "
        "end Login;",
        "defaultable");
}

// `serialized optional` — the IDENTICAL rule, which the pre-fix code
// implemented only for §17.11's ENUM row.
BEZEL_TEST(sema_serialization_clause_validity_8082,
           optional_on_non_defaultable_string_field_rejected_spec_9_8_17_11) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Login(Id: int, Token: string serialized optional): "
        "ISerializable, IDeserializable;",
        "defaultable");
}

// §17.11's CLASS row: a class is a non-nullable reference type, so
// `default(C)` does not exist either.
BEZEL_TEST(sema_serialization_clause_validity_8082,
           skip_on_non_defaultable_class_component_rejected_spec_9_8_17_11) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public class Cache "
        "  public constructor() end constructor; "
        "end Cache; "
        "public record Holder(C: Cache serialized skip): "
        "ISerializable, IDeserializable;",
        "defaultable");
}

// ===========================================================================
// #8083 — a `serialized` clause on a type that declares NO serialization
// conformance. §9.8 v0.376: "A `serialized` clause on a member of a type
// that declares no serialization conformance, or on a member of a type whose
// serialization is hand-written (synthesis suppressed — see below), is a
// compile error: the clause only has meaning as an input to synthesis".
// ===========================================================================

// The corpus repro (s9_8_0031), verbatim.
BEZEL_TEST(sema_serialization_clause_validity_8083,
           clause_on_record_without_conformance_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Pair(A: int serialized \"alpha\", B: int);",
        "serialized");
}

// The ENUM site is NOT inert: §9.8 *Synthesis-eligibility*'s
// component-admissibility rule says "Enums need no conformance of their own:
// they are always eligible and are encoded as a name string rather than by
// calling a member", so an enum's constant rename is read by the ENCLOSING
// type's synthesized `Serialize` ("the enum-name string for an enum"), and the
// enclosing type may be in another module. So there is no row here: the
// admitting shape is green on the base, and a green-on-base gtest row pins
// nothing (lane contract). The shape is carried by the matrix program
// `v_enum_rename_without_conformance` and by the shipped
// `xmod_enum_serialization_3140.local_enum_serialized_rename_exchange_control`
// (module area), which is RED when the inert rule reaches an enum.

// The CHOICE site.
BEZEL_TEST(sema_serialization_clause_validity_8083,
           clause_on_choice_without_conformance_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public choice Msg "
        "  Note(text: string serialized \"body\"), Ping; "
        "end Msg;",
        "serialized");
}

// The CLASS site.
BEZEL_TEST(sema_serialization_clause_validity_8083,
           clause_on_class_without_conformance_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public class Box "
        "  public V: int := 1; "
        "  public property Name: string := \"x\" serialized \"n\"; "
        "  public constructor() end constructor; "
        "end Box;",
        "serialized");
}

// ===========================================================================
// #8084 — a `serialized` clause on a type whose serialization is
// hand-written (synthesis suppressed). Same sentence as #8083, second arm.
// ===========================================================================

// The corpus repro (s9_8_0032), verbatim: both directions are hand-written,
// so nothing is synthesized and the clause is inert.
BEZEL_TEST(sema_serialization_clause_validity_8084,
           clause_on_hand_written_record_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Point(X: int serialized \"x\", Y: int): "
        "ISerializable, IDeserializable "
        "  public method Serialize(s: ISerializer) "
        "    s.BeginObject(2); "
        "    s.WriteFieldName(\"x\"); s.WriteInt(X); "
        "    s.WriteFieldName(\"Y\"); s.WriteInt(Y); "
        "    s.EndObject(); "
        "  end Serialize; "
        "  public static method Deserialize(d: IDeserializer): Point "
        "    _ := d.BeginObject(); "
        "    var x := 0;  var y := 0; "
        "    d.EndObject(); "
        "    return new Point(x, y); "
        "  end Deserialize; "
        "end Point;",
        "serialized");
}

// ===========================================================================
// #8085 — the rename form's string must be a NON-EMPTY literal. §9.8
// v0.376: "The string must be a non-empty literal and must be unique among
// the serialized names of the type's components".
// ===========================================================================

// The corpus repro (s9_8_0033), verbatim.
BEZEL_TEST(sema_serialization_clause_validity_8085,
           empty_rename_on_record_field_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public record Pair(A: int serialized \"\", B: int): "
        "ISerializable, IDeserializable;",
        "non-empty");
}

// The ENUM site.
BEZEL_TEST(sema_serialization_clause_validity_8085,
           empty_rename_on_enum_constant_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public enum Level: ISerializable, IDeserializable "
        "  Low serialized \"\", High; "
        "end Level;",
        "non-empty");
}

// The CHOICE-PAYLOAD site.
BEZEL_TEST(sema_serialization_clause_validity_8085,
           empty_rename_on_choice_payload_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public choice Msg: ISerializable, IDeserializable "
        "  Note(text: string serialized \"\"), Ping; "
        "end Msg;",
        "non-empty");
}

// The CLASS site.
BEZEL_TEST(sema_serialization_clause_validity_8085,
           empty_rename_on_class_property_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public class Box: ISerializable "
        "  public V: int := 1; "
        "  public property Name: string := \"x\" serialized \"\"; "
        "  public constructor() end constructor; "
        "end Box;",
        "non-empty");
}

// ===========================================================================
// #8086 — `skip` / `optional` are not admitted on an enum constant. §9.8
// v0.376 / Appendix A.3: "`serialized skip` and `serialized optional` are not
// admitted on enum constants — an enum value is a single member, not a field
// that can be omitted or defaulted; using them here is a compile error."
// ===========================================================================

// The corpus repro (s9_8_0037), verbatim.
BEZEL_TEST(sema_serialization_clause_validity_8086,
           skip_on_enum_constant_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public enum Level: ISerializable, IDeserializable "
        "  Low serialized skip, High; "
        "end Level;",
        "skip");
}

// `serialized optional` — the same row, second form.
BEZEL_TEST(sema_serialization_clause_validity_8086,
           optional_on_enum_constant_rejected_spec_9_8) {
    expectDriverRejectsWithText(
        "module Conf; "
        "public enum Level: ISerializable, IDeserializable "
        "  Low serialized optional, High; "
        "end Level;",
        "skip");
}

// ===========================================================================
// The CONTROL row for R1 — the ADMITTING twins of the inert rule.
//
// The inert rule must NOT fire on a type that is inside synthesis:
//
//   * a type that holds the conformance THROUGH a user interface that extends
//     the built-in one (`interface IMsg: ISerializable`, `record R: IMsg`):
//     §9.8's opt-in is the conformance ("A record or enum that declares
//     conformance to `ISerializable` and/or `IDeserializable` ... has the
//     corresponding member bodies generated"), and the conformance is what
//     the type has — directly or through the interface;
//   * a type with an ordinary member that merely shares the NAME of a
//     synthesized member (`Serialize(n: int): int`): §9.8 *Suppression and
//     interaction* suppresses a direction with the RECOGNIZED member — the
//     `Serialize(s: ISerializer)` of §9.8's *Synthesized `Serialize`* and the
//     recognized static `Deserialize(d: IDeserializer)` factory of stdlib
//     §2.14 — and an overload is not that member.
//
// THIS IS A CONTROL, not a bug pin: both shapes compile on the base, so the
// row pins the rule's BOUNDARY and is red under the plausible wrong fix the
// commit body names (the inert rule as it stood before this repair, which
// refused both shapes). The spec's cases for the two shapes are carried by
// the corpus candidates under probe/corpus-candidates/.
// ===========================================================================
BEZEL_TEST(sema_serialization_clause_validity_8083,
           control_clause_on_a_type_inside_synthesis_admitted_spec_9_8) {
    // The conformance through a user interface.
    {
        auto r = runAot(
            "module Conf; "
            "import System; "
            "public interface IMsg: ISerializable end IMsg; "
            "public record R(A: int serialized \"a\"): IMsg; "
            "public class Program "
            "  public static method Main(): int "
            "    var r := new R(4); Console.WriteLine(r.A); "
            "    return 0; "
            "  end Main; "
            "end Program;");
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.stdoutText, "4\n");
    }
    // The ordinary overload that shares the name of a synthesized member.
    {
        auto r = runAot(
            "module Conf; "
            "import System; "
            "public record R(A: int serialized \"a\"): ISerializable "
            "  public method Serialize(n: int): int => n + A; "
            "end R; "
            "public class Program "
            "  public static method Main(): int "
            "    var r := new R(4); Console.WriteLine(r.Serialize(3)); "
            "    return 0; "
            "  end Main; "
            "end Program;");
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
    }
}
