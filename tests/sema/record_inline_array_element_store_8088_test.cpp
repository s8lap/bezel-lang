// Regression tests for #8088: a record member body's element store into the
// record's OWN inline-array field (`this._cells[i] := e`) is a store into the
// receiver's own storage, which §9.4 (v0.355) makes a compile error at the
// member body. Spec §9.4, "Value receivers are borrows": "The receiver's own
// storage is what an lvalue chain rooted at `this` reaches without leaving the
// value — an explicit `this.X := e`, a bare `X := e` resolving to the
// receiver's storage or settable property, or an inline-array-field chain
// `this._arr[i] := e` (a `[N]T` field is stored inline in the record, §15)."
//
// The rule keys on where the store WOULD LAND, so the sibling shapes that
// land elsewhere stay legal and are pinned by the conformance corpus:
// s9_4_0012 (this case's own reject shape) and s9_4_0020 (the store into a
// LOCAL copy).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {
bool diagContains(const bezel::test::JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}
// §9.4's own diagnostic wording — reused verbatim, no new text.
constexpr const char* kStore = "to the receiver's own storage";
const char* kMain =
    "public class Program "
    "  public static method Main() "
    "    Console.WriteLine(1); "
    "  end Main; "
    "end Program;";
}  // namespace

// The issue's literal repro (s9_4_0012): `this._cells[i] := 1` in a record
// method body. The `[3]int` field is stored inline in the record (§15), so the
// slot the store lands in is storage inside the receiver's own value.
BEZEL_TEST(record_inline_array_element_store_8088,
           this_element_store_into_own_inline_array_rejected_spec_9_4) {
    auto r = runAot(
        std::string("module Conf; "
        "public record Grid "
        "  private _cells: [3]int; "
        "  public constructor() "
        "    _cells := [0, 0, 0]; "
        "  end constructor; "
        "  public method Mark(i: int) "
        "    this._cells[i] := 1; "
        "  end Mark; "
        "end Grid; ") + kMain);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kStore));
}

// The bare implicit-`this` spelling of the same store: `_cells[i] := 1`. It is
// the same store (§2.7), and it lands in the same slot.
BEZEL_TEST(record_inline_array_element_store_8088,
           bare_element_store_into_own_inline_array_rejected_spec_9_4) {
    auto r = runAot(
        std::string("module Conf; "
        "public record Grid "
        "  private _cells: [3]int; "
        "  public constructor() "
        "    _cells := [0, 0, 0]; "
        "  end constructor; "
        "  public method Mark(i: int) "
        "    _cells[i] := 1; "
        "  end Mark; "
        "end Grid; ") + kMain);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kStore));
}

// The NESTED spelling: the chain reaches an inline array inside a record
// element of the receiver's own inline array — `this._grid[i].V[j] := 1`. The
// element record is stored inline in the receiver (§9.2), so the slot is still
// the receiver's own storage.
BEZEL_TEST(record_inline_array_element_store_8088,
           nested_element_store_into_own_inline_array_rejected_spec_9_4) {
    auto r = runAot(
        std::string("module Conf; "
        "public record Inner "
        "  public V: [2]int; "
        "  public constructor() "
        "    V := [0, 0]; "
        "  end constructor; "
        "end Inner; "
        "public record Grid "
        "  private _grid: [2]Inner; "
        "  public constructor() "
        "    _grid := [new Inner(), new Inner()]; "
        "  end constructor; "
        "  public method Mark(i: int, j: int) "
        "    this._grid[i].V[j] := 1; "
        "  end Mark; "
        "end Grid; ") + kMain);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kStore));
}

// The compound-assignment spelling (§6.6 puts the assignment semantics on the
// same site): `this._cells[i] += 1`.
BEZEL_TEST(record_inline_array_element_store_8088,
           compound_element_store_into_own_inline_array_rejected_spec_9_4) {
    auto r = runAot(
        std::string("module Conf; "
        "public record Grid "
        "  private _cells: [3]int; "
        "  public constructor() "
        "    _cells := [0, 0, 0]; "
        "  end constructor; "
        "  public method Mark(i: int) "
        "    this._cells[i] += 1; "
        "  end Mark; "
        "end Grid; ") + kMain);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kStore));
}

// The `ref` ARGUMENT spelling (§22.3): the chain passed as a `ref` argument is
// judged as the store it is — `Util.Bump(ref this._cells[i])`.
BEZEL_TEST(record_inline_array_element_store_8088,
           ref_argument_over_own_inline_array_element_rejected_spec_9_4) {
    auto r = runAot(
        std::string("module Conf; "
        "public class Util "
        "  public static method Bump(ref v: int) v := v + 1; end Bump; "
        "end Util; "
        "public record Grid "
        "  private _cells: [3]int; "
        "  public constructor() "
        "    _cells := [0, 0, 0]; "
        "  end constructor; "
        "  public method Mark(i: int) "
        "    Util.Bump(ref this._cells[i]); "
        "  end Mark; "
        "end Grid; ") + kMain);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kStore));
}

// The ACCESSOR-BODY spelling (§9.4: "a *setter body* whose store lands in the
// receiver's own storage is rejected like any other member body"): a setter
// body writing the receiver's own inline-array slot.
BEZEL_TEST(record_inline_array_element_store_8088,
           setter_body_element_store_into_own_inline_array_rejected_spec_9_4) {
    auto r = runAot(
        std::string("module Conf; "
        "public record Grid "
        "  private _items: [3]int; "
        "  public constructor() "
        "    _items := [0, 0, 0]; "
        "  end constructor; "
        "  public property Cell: int "
        "    get => _items[0]; "
        "    set => do _items[0] := value; end; "
        "  end Cell; "
        "end Grid; ") + kMain);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kStore));
}
