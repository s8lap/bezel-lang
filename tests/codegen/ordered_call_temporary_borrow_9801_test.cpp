// Codegen -- spec section 28.3 *Calls mint for the mint-announcing families*
// clause 2 and the announcement table's row 4 (v0.360); issue 9801: the
// TEMPORARY receiver of a terminal, produced by an instance or extension call
// whose declared, unmarked return is `IOrderedEnumerable<T>`, was disposed at
// the end of the statement as if it were an owned frame.
//
// Clause 2: the derived query interfaces (`IOrderedEnumerable<T>`) "stay
// outside the head set at every declared-type-keyed boundary", so such a call
// is row 4 (a plain interface type), whose instance and extension cells read
// "Borrow, source = the receiver". The result is the receiver's own storage;
// the caller owes it no dispose. The base freed it under the owner, and the
// holder's destructor then freed `_ord` again (heap-use-after-free).
// Row 1 (`owned IOrderedEnumerable<T>`) is the caller's to dispose and stays
// so; the iterable heads (row 2: `IEnumerable<T>`) mint a frame per call and
// stay so; `Array<T>` (row 4, concrete) is not a materialized frame at all.
//
// Every row goes through runAotChecked (ASan + LSan; `internal:` fatal) and
// loops 200 times. Expected values are computed by hand: `[12, 25, 21, 18]`
// ordered by `x / 10` descending is the groups {25, 21} then {12, 18}, each
// group in source order (stdlib 4.4 (1)).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const std::string text = diagnosticText(r);
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("internal:") == std::string::npos);
}

// The holder (an owned array and an owned ordered query over it) and the
// extension; `body` runs 200 times against `h`, counting failures in `bad`.
std::string program(const std::string& body) {
    return R"BZL(
module M;
public class H
  private owned _a: Array<int>;
  private owned _ord: IOrderedEnumerable<int>;
  public constructor()
    _a := [12, 25, 21, 18];
    _ord := _a.OrderByDescending(lambda(x) => x / 10);
  end constructor;
  public method Ord(): IOrderedEnumerable<int> => _ord;
  public method Fresh(): owned IOrderedEnumerable<int> => _a.OrderBy(lambda(x) => x);
  public method Items(): IEnumerable<int>
    for var v in _a do yield return v; end;
  end Items;
  public method Arr(): Array<int> => _a;
end H;
extension H
  public method Ord2(): IOrderedEnumerable<int> => this.Ord();
end;
public static class Program
  public static method Main(): int
    var bad := 0;
    for var i in 0..<200 do
      using var h := new H();
)BZL" + body + R"BZL(
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
)BZL";
}

}  // namespace

// The issue's repro, spelled as the issue spells it (200x): First over the
// temporary. Red on the base: heap-use-after-free in the holder's destructor.
BEZEL_TEST(ordered_call_temporary_borrow_9801,
           issue_repro_first_on_call_temporary_28_3_row_4) {
    expectClean(runAotChecked(program(
        "      if h.Ord().First() <> 25 then bad += 1; end if;\n")),
                "0\n");
}

// Count and ToArray over the temporary: 4 elements, 25 first and 18 last.
BEZEL_TEST(ordered_call_temporary_borrow_9801,
           count_and_toarray_on_call_temporary_28_3_row_4) {
    expectClean(runAotChecked(program(
        "      if h.Ord().Count() <> 4 then bad += 1; end if;\n"
        "      var arr := h.Ord().ToArray();\n"
        "      if arr[0] <> 25 or arr[3] <> 18 then bad += 1; end if;\n")),
                "0\n");
}

// ThenBy(x) breaks the {25, 21} tie, so First is 21 (stdlib 5); Select(x + 1)
// then ToArray keeps query order: first 26, last 19.
BEZEL_TEST(ordered_call_temporary_borrow_9801,
           thenby_and_select_on_call_temporary_28_3_row_4) {
    expectClean(runAotChecked(program(
        "      if h.Ord().ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;\n"
        "      var sel := h.Ord().Select(lambda(x) => x + 1).ToArray();\n"
        "      if sel[0] <> 26 or sel[3] <> 19 then bad += 1; end if;\n")),
                "0\n");
}

// The extension callee: row 4's extension cell reads "Borrow, source = the
// receiver parameter", so its result is no more the caller's than an instance
// method's. `Ord2` forwards the receiver's own query.
BEZEL_TEST(ordered_call_temporary_borrow_9801,
           extension_callee_on_call_temporary_28_3_row_4) {
    expectClean(runAotChecked(program(
        "      if h.Ord2().First() <> 25 then bad += 1; end if;\n"
        "      if h.Ord2().Count() <> 4 then bad += 1; end if;\n")),
                "0\n");
}

// CONTROL (base-green): an `owned IOrderedEnumerable<T>` return is row 1, the
// caller's to dispose; the fresh ascending query's First is 12 and Count is 4.
BEZEL_TEST(ordered_call_temporary_borrow_9801,
           control_owned_return_is_still_disposed_by_the_caller_28_3_row_1) {
    expectClean(runAotChecked(program(
        "      if h.Fresh().First() <> 12 then bad += 1; end if;\n"
        "      if h.Fresh().Count() <> 4 then bad += 1; end if;\n")),
                "0\n");
}

// CONTROL (base-green): an iterable HEAD return mints a frame per call (row
// 2), so its temporary is still disposed (an iterator over the 4 elements,
// sum 76); and an `Array<T>` return is a borrow of the array (row 4).
BEZEL_TEST(ordered_call_temporary_borrow_9801,
           control_iterable_head_and_array_returns_unchanged_28_3_rows_2_4) {
    expectClean(runAotChecked(program(
        "      if h.Items().Count() <> 4 then bad += 1; end if;\n"
        "      if h.Items().Sum() <> 76 then bad += 1; end if;\n"
        "      if h.Arr().First() <> 12 then bad += 1; end if;\n")),
                "0\n");
}
