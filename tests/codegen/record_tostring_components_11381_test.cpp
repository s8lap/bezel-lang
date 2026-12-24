// Regression test for issue #11381 -- the generated `ToString` printed an
// EXPLICIT field of a body record, so a record's printed form carried a
// member §9.2 does not list.
//
// THE DEFECT.
//
//   spec §9.2 (v0.377), verbatim: "A body-only record receives auto-generated
//   `=`, `<>`, `Equals(T)`, `GetHashCode`, and `ToString` over its
//   auto-properties (and only its auto-properties)".
//
//   and §9.8 (v0.377): "explicit fields were never serialized components" —
//   the same list, on the serializer's side.
//
//   The compiler's component list was the record's whole STORAGE, so an
//   explicit field was printed. MEASURED on the base (this issue's repro):
//
//       Interval(Lo: 1, Hi: 5, _cachedLen: 4)      (base)
//       Interval(Lo: 1, Hi: 5)                    (expected)
//
//   The `equality skip` clause is what makes the shape reachable at all: an
//   explicit field WITHOUT the clause disqualifies the auto-equality package
//   (§9.2), so the record's `ToString` is the qualified-name default and the
//   field is never printed. The clause removes the member from EQUALITY, and
//   says nothing about the rendering — so the field is in neither package's
//   component list.
//
// WHAT IS NOT CHANGED, and is pinned by the CONTROL row and by the
// conformance corpus:
//
//   * a skipped AUTO-PROPERTY is still printed — it IS an auto-property, and
//     §9.2's clause removes a member from equality, not from the rendering;
//   * a skipped POSITIONAL field is still printed — §9.3: "the field is
//     excluded from equality but present, constructed, and rendered";
//   * a body record with an explicit field that is NOT skipped is not
//     auto-hashable, so its `ToString` is the qualified-name default
//     (§8.5) — unchanged.
//
// The last two are GREEN ON BOTH ARMS, so they are not gtest rows (a row
// green on the base pins nothing): they are conformance-corpus candidates,
// left in the lane's probe directory under `corpus-candidates/` and named in
// the handback.
//
// THE ORACLE.
//
//   The rows assert the EXACT stdout of the AOT program — the printed form,
//   byte for byte. Exit 0 alone is NOT an oracle: the pre-fix program exits 0
//   too, with the wrong text.
//
//   The MEMORY row runs the string-component case under the ASan/LSan net
//   (`runAotChecked`), so a double free or a leak introduced by the new
//   component list fails here.
//
// Cite: spec §9.2 (v0.377, ruling at #11381), §8.5 (v0.377), §9.1 (v0.377),
// §9.3 (v0.377), §9.8 (v0.377), §21.9 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAot / runAotOut / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

// The record under test: a body record with two auto-properties and an
// `equality skip` explicit field (the shape §9.2's clause admits).
constexpr const char* kIntervalLib =
    "public record Interval "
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
// THE VALUE ROWS -- the printed form is the auto-properties and nothing else.
// ---------------------------------------------------------------------------

// The issue's shape: the explicit field is NOT printed.
BEZEL_TEST(codegen_record_tostring_components_11381,
           body_record_tostring_omits_the_equality_skipped_field) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        kIntervalLib,
        "    var r := new Interval(1, 5); "
        "    Console.WriteLine($\"{r}\"); ")),
        std::string("Interval(Lo: 1, Hi: 5)"));
}

// The same rule over a GENERIC body record: the `T`-typed auto-property is
// rendered by its CONCRETE type (§14.1), and the explicit field is still
// absent.
BEZEL_TEST(codegen_record_tostring_components_11381,
           generic_body_record_tostring_omits_the_explicit_field) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "public record Box<T> "
        "  public readonly property Value: T; "
        "  private equality skip _n: int; "
        "  public constructor(v: T) "
        "    Value := v; "
        "    _n := 1; "
        "  end constructor; "
        "end Box; ",
        "    var r := new Box<string>(\"s\"); "
        "    Console.WriteLine($\"{r}\"); ")),
        std::string("Box(Value: s)"));
}

// The BOXED spelling: the record reaches `ToString` through `Object`, so the
// vtable slot (§8.6) carries the generated form.
BEZEL_TEST(codegen_record_tostring_components_11381,
           boxed_record_tostring_omits_the_explicit_field) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        kIntervalLib,
        "    var r := new Interval(1, 5); "
        "    var o: Object := r; "
        "    Console.WriteLine($\"{o}\"); ")),
        std::string("Interval(Lo: 1, Hi: 5)"));
}

// The INTERFACE spelling: the record reaches `ToString` through an interface
// it implements (§8.5 / §14.2), so the dispatched slot carries the generated
// form.
BEZEL_TEST(codegen_record_tostring_components_11381,
           interface_printed_record_tostring_omits_the_explicit_field) {
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "public interface IShow "
        "  method Describe(): string; "
        "end IShow; "
        "public record Show: IShow "
        "  public readonly property Lo: int; "
        "  private equality skip _n: int; "
        "  public constructor(lo: int) "
        "    Lo := lo; "
        "    _n := 1; "
        "  end constructor; "
        "  public method Describe(): string => \"d\"; "
        "end Show; ",
        "    var r := new Show(1); "
        "    var o: IShow := r; "
        "    Console.WriteLine($\"{o}\"); ")),
        std::string("Show(Lo: 1)"));
}

// The MEMORY row: a STRING component's value is freed once per rendering. The
// component list changed, so the accumulator's release discipline is
// re-measured here: 200 turns under ASan/LSan.
//
// The row is RED on the base for the VALUE reason (the base renders the
// explicit field too, so the output carries `_n: 1`) and GREEN only with the
// fix -- so it is a value row that happens to carry the ASan leg, not a
// boundary control.
//
// ASAN_OPTIONS is set by the harness with `detect_leaks=1` and the
// free-fill bytes, so a use-after-free of the freed component's bytes cannot
// pass unnoticed.
BEZEL_TEST(codegen_record_tostring_components_11381,
           string_component_value_is_freed_once_over_200_turns) {
    JitResult r = runAotChecked(progWith(
        "public record S "
        "  public readonly property Name: string; "
        "  private equality skip _n: int; "
        "  public constructor(n: string) "
        "    Name := n; "
        "    _n := 1; "
        "  end constructor; "
        "end S; ",
        "    for var i in 0 ..< 200 do "
        "      var r := new S(\"hello\"); "
        "      Console.WriteLine($\"{r}\"); "
        "    end for; "
        "    Console.WriteLine(\"done\"); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("S(Name: hello)") != std::string::npos);
    // The explicit field is not in the rendering (§9.2, v0.377, ruling at
    // #11381) -- the base prints `S(Name: hello, _n: 1)`.
    BEZEL_EXPECT_TRUE(r.stdoutText.find("_n:") == std::string::npos);
}

// ---------------------------------------------------------------------------
// THE CONTROL -- the shape the fix must NOT change: a skipped AUTO-PROPERTY
// is still printed, because it IS an auto-property (§9.2, v0.377, ruling at
// #11381: "A skipped auto-property is still printed").
//
// It is RED on the base (the base renders the explicit field too, so the
// output is `Skip(Lo: 1, Tag: 9, _n: 4)`), and it is RED under the plausible
// wrong fix the commit body names -- reusing the EQUALITY participant list for
// the rendering, which drops a skipped auto-property and prints
// `Skip(Lo: 1)`.
//
// The OTHER control -- a skipped POSITIONAL field is still rendered -- is
// GREEN on BOTH arms, so it is NOT a gtest row (a row green on the base pins
// nothing): it is a conformance-corpus candidate, named in the handback and
// left in the probe directory under `corpus-candidates/`.
//
// A body record with an UNSKIPPED explicit field is a third such shape: it is
// not auto-hashable, so its `ToString` is the qualified-name default (§8.5)
// -- a corpus candidate too.
// ---------------------------------------------------------------------------
BEZEL_TEST(codegen_record_tostring_components_11381,
           skipped_auto_property_is_still_printed) {
    // The skipped AUTO-PROPERTY is still printed: `Skip(Lo: 1, Tag: 9)`.
    BEZEL_EXPECT_EQ(runAotOut(progWith(
        "public record Skip "
        "  public readonly property Lo: int; "
        "  public readonly property Tag: int equality skip; "
        "  private equality skip _n: int; "
        "  public constructor(lo: int, tag: int, n: int) "
        "    Lo := lo; "
        "    Tag := tag; "
        "    _n := n; "
        "  end constructor; "
        "end Skip; ",
        "    var r := new Skip(1, 9, 4); "
        "    Console.WriteLine($\"{r}\"); ")),
        std::string("Skip(Lo: 1, Tag: 9)"));
}
