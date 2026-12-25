// Regression test for issue #8080 / #8154 -- the synthesized `Serialize` of a
// BODY record wrote its EXPLICIT field, so the wire carried a member the spec
// says was never a serialized component.
//
// THE DEFECT.
//
//   spec §9.8 (v0.377), verbatim: "The serialized components are the
//   auto-properties in declaration order", and -- the sentence that admits an
//   `equality skip` explicit field -- "explicit fields were never serialized
//   components".
//
//   The writer's predicate for a body record answered `true` for every
//   storage member, so the explicit field was written. MEASURED on the base
//   (this test's repro):
//
//       {"Lo":1,"Hi":5,"_cachedLen":4}      (base)
//       {"Lo":1,"Hi":5}                    (expected)
//
//   A third member a strict reader does not expect -- and the reader's
//   `EndObject` then reports the object as having a trailing comma, which is
//   how the corpus case `s9_8_0042` fails on the base.
//
// THE READ SIDE IS THE SAME FIX: the reader's component list is the same
// predicate, so an explicit field is neither written nor expected and the
// reader's field count matches the writer's.
//
// WHAT IS NOT CHANGED:
//
//   * a POSITIONAL record's serialized components are still its positional
//     fields, a skipped positional field INCLUDED (§9.8 / #2516) -- the
//     `positional` arm of the predicate is untouched;
//   * a COMBINED record's serialized components are still the positional
//     fields;
//   * a `serialized skip` component is still excluded from both the wire
//     count and the writes (§9.8 / #1612).
//
// THE ORACLE.
//
//   The rows assert the EXACT JSON the AOT program produced -- byte for
//   byte. Exit 0 alone is NOT an oracle: the pre-fix program exits 0 too,
//   with the wrong text.
//
//   The MEMORY row runs the serialization under the checked ASan/LSan oracle
//   (`runAotChecked`), 200 turns.
//
// Cite: spec §9.8 (v0.377), §9.2 (v0.377, ruling at #11381), §2.15
// (v0.377), §28.9 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAot / runAotOut / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

// The body record under test: two auto-properties and an `equality skip`
// explicit field (the shape §9.8's clause admits).
constexpr const char* kIntervalLib =
    "import System.Serialization; "
    "public record Interval: ISerializable, IDeserializable "
    "  public readonly property Lo: int; "
    "  public readonly property Hi: int; "
    "  private equality skip _cachedLen: int; "
    "  public constructor(lo: int, hi: int) "
    "    Lo := lo; "
    "    Hi := hi; "
    "    _cachedLen := hi - lo; "
    "  end constructor; "
    "end Interval; ";

std::string progWith(const std::string& decls, const std::string& body) {
    return "module M; " + decls +
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 -- the wire carries the AUTO-PROPERTIES and nothing else (§9.8).
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_serialize_components_8080,
           body_record_serialize_omits_the_equality_skipped_field) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        kIntervalLib,
        "    var r := new Interval(1, 5); "
        "    using var s := new JsonSerializer(); "
        "    r.Serialize(s); "
        "    Console.WriteLine(s.ToString()); ")),
        std::string("{\"Lo\":1,\"Hi\":5}"));
}

// ---------------------------------------------------------------------------
// Row 2 -- the READ side: the reader expects exactly the two fields the
// writer wrote, so `EndObject` succeeds (§9.8 / §2.15).
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_serialize_components_8080,
           body_record_deserialize_reads_exactly_the_written_fields) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        kIntervalLib,
        "    var r := new Interval(1, 5); "
        "    using var s := new JsonSerializer(); "
        "    r.Serialize(s); "
        "    using var d := new JsonDeserializer(s.ToString()); "
        "    _ := d.BeginObject(); "
        "    var n1 := d.ReadFieldName(); "
        "    var v1 := d.ReadInt(); "
        "    var n2 := d.ReadFieldName(); "
        "    var v2 := d.ReadInt(); "
        "    d.EndObject(); "
        "    Console.WriteLine($\"{n1}={v1} {n2}={v2}\"); ")),
        std::string("Lo=1 Hi=5"));
}

// ---------------------------------------------------------------------------
// Row 3 -- the MEMORY row: the serialization allocates, so the component-list
// change is re-measured under the checked ASan/LSan oracle -- 200 turns.
//
// It is GREEN on the base (the base's program also runs clean), so it is the
// suite's ONE boundary control -- a check a corpus case cannot express (an
// ASan leg over a loop), and RED under the plausible wrong fix this commit
// body names: a component-list change that drops or double-releases a
// component's value.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_serialize_components_8080,
           body_record_serialize_over_200_turns_is_leak_free) {
    JitResult r = runAotChecked(progWith(
        kIntervalLib,
        "    for var i in 0 ..< 200 do "
        "      var r := new Interval(1, 5); "
        "      using var s := new JsonSerializer(); "
        "      r.Serialize(s); "
        "      _ := s.ToString(); "
        "    end for; "
        "    Console.WriteLine(\"done\"); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("done\n"));
}

// ---------------------------------------------------------------------------
// The CONTROL for the POSITIONAL shape -- a positional record's skipped
// positional field is STILL a serialized component -- is GREEN ON BOTH ARMS,
// so it is NOT a gtest row (a row green on the base pins nothing): it is a
// conformance-corpus candidate, in the lane's probe directory under
// `corpus-candidates/`
// (`s9_8_0043_positional_skipped_field_is_written`), named in the handback
// for the harvest lane.
// ---------------------------------------------------------------------------
