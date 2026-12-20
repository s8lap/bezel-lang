// #10808 (§4.6 / §5.1 / §29.2 / §28.2 / §28.3; stdlib §9.6, v0.363): a
// `string` held in an `IEnumerable<char>` SLOT is a BARE `bz_string*`, and
// the interface dispatch reads it as an itable.
//
// THE RULE. stdlib §9.6 declares
//   `public class String: IEnumerable<char>, IComparable<string>,
//    IEquatable<string>`
// and §4.6 says "`string` implements `IEnumerable<char>`, so strings may be
// iterated with `for`". §5.1 admits the reference conversion (a type to an
// interface it implements). So the conversion is well-typed — and it must
// produce a value the interface dispatch can iterate (§29.2's desugaring
// reads the source's `GetEnumerator` (slot 4) and the enumerator's
// `MoveNext` (slot 2) / `Current` (slot 3)).
//
// THE DEFECT. A Bezel string's run-time representation is a BARE
// `bz_string*` — its first word is the `char* data`, NOT a vtable — so the
// `IEnumerable<char>` slot held a pointer whose first word the dispatch
// read as a vtable, and `vtable[4]` was read out of the string's own
// payload buffer.
//
// MEASURED on the base (r30-c1, 6714958fc) with
// `scripts/agent_check.sh --probe --asan`:
//   ERROR: AddressSanitizer: global-buffer-overflow on address 0x00000024a160
//   READ of size 8 at 0x00000024a160 thread T0
//       #0 in main
//   0x00000024a160 is located 32 bytes before global variable '.bz.nl'
//   SUMMARY: AddressSanitizer: global-buffer-overflow in main
// — the read landed past the end of the "abc" literal's payload, and the
// program never printed its count. The SAME fault, byte for byte, at an
// `IEnumerable<char>` FORMAL, at a `return`, and behind every
// compiler-known `IEnumerable<T>` member (`Count()`, `First()`,
// `ToArray()`, `GetEnumerator()`): they all dispatch through the same bare
// value.
//
// THE REPAIR. The conversion materializes the string's code points
// (`bz_str_to_char_array` — the runtime helper stdlib §9.6's
// `ToCharArray()` is built on: one i32 code point per slot, elem_size 4)
// and wraps them in the EXISTING owning array enumerator, the same
// machinery the lazy-pipeline drain uses (#1911 / #1916). §4.6's "the
// internal representation is implementation-defined" and "strings are
// immutable" make the copy observationally identical to iterating the
// string itself. The frame is OWNING — its slot-1 Dispose frees the frame
// AND the materialized array exactly once (§28.2) — and the local that
// holds it claims that disposal at its scope end (§28.3).
//
// THE ORACLE. Row 1 is the issue's literal repro on `runAot` (stdout + exit
// code). Rows 2-4 are `runAotChecked` (generated-code ASan + LSan), 200
// iterations, and assert the arithmetic the program fixes.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("global-buffer-overflow") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("AddressSanitizer") == std::string::npos);
}

}  // namespace

// Row 1 — THE ISSUE'S LITERAL REPRO. A `string` bound to an
// `IEnumerable<char>` local and iterated with `for`. RED on the base: the
// ASan global-buffer-overflow above aborts the program, so the count is
// never printed and the exit code is not 0.
static const char* k_string_in_ienumerable_local_for = R"BZL(
module P;
public class Program
  public static method Main(): int
    var e: IEnumerable<char> := "abc";
    var n: int := 0;
    for var c in e do n := n + 1; end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(string_as_ienumerable_char_slot_10808,
           issue_repro_string_bound_to_ienumerable_char_then_for) {
    JitResult r = runAot(k_string_in_ienumerable_local_for);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3\n");
}

// Row 2 — the STRICT ORACLE (generated-code ASan + LSan), 200 iterations of
// the local declaration + iteration. It pins BOTH halves of the repair: the
// fault (the base aborts with the global-buffer-overflow) and the frame's
// reclamation — the wrapper frame and the materialized code-point array are
// freed exactly once at the local's scope end (§28.2 / §28.3), so LSan
// counts nothing. 200 x 3 = 600.
static const char* k_string_in_ienumerable_local_loop = R"BZL(
module P;
public class Program
  public static method Main(): int
    var tot: int := 0;
    for var i in 0..<200 do
      var e: IEnumerable<char> := "abc";
      var n: int := 0;
      for var c in e do n := n + 1; end for;
      tot := tot + n;
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(string_as_ienumerable_char_slot_10808,
           loop_200_no_leak_no_asan_fault_spec_28_2) {
    JitResult r = runAotChecked(k_string_in_ienumerable_local_loop);
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "600\n");
}

// Row 3 — the FORMAL and the RETURN faces, and the compiler-known
// `IEnumerable<T>` members that dispatch through the same bare value
// (`Count()`, `First()`, `ToArray()`). Each of the four reads the same
// dispatch, so each was a fault on the base. The counts are 3, 3, 3 and the
// first code point is 'a' (97).
static const char* k_string_in_ienumerable_faces = R"BZL(
module P;
public class Program
  public static method Count(p: IEnumerable<char>): int
    var n: int := 0;
    for var c in p do n := n + 1; end for;
    return n;
  end Count;
  public static method Make(): IEnumerable<char>
    return "abc";
  end Make;
  public static method Main(): int
    var a: int := Count("abc");
    using var m: IEnumerable<char> := Make();
    var b: int := Count(m);
    var c: int := 0;
    var e: IEnumerable<char> := "abc";
    for var ch in e do c := c + 1; end for;
    var d: int := e.Count();
    var f: int := e.ToArray().Count;
    var g: int := e.First();
    Console.WriteLine($"{a} {b} {c} {d} {f} {g}");
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(string_as_ienumerable_char_slot_10808,
           formal_return_and_linq_members_spec_5_1) {
    JitResult r = runAotChecked(k_string_in_ienumerable_faces);
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "3 3 3 3 3 97\n");
}

// Row 4 — the `using var` scope-end claim (§28.10). The frame the coercion
// mints is OWNING (its slot-1 Dispose frees the frame AND the materialized
// code-point array exactly once), so the binding that holds it must dispose
// it at the scope end — and the `using var` spelling is the explicit form of
// that claim. This row is the one that pins the `using var` half of the
// repair: rows 2 and 3 exercise the plain `var` claim, and a change that
// dropped only the `using var` arm would leave them green.
//
// 200 iterations, one frame + one code-point array each: LSan counts 0 if
// every one of the 200 is released, and the ASan leg catches the double
// free if any is released twice (§28.2: disposed exactly once).
static const char* k_string_in_ienumerable_using_loop = R"BZL(
module P;
public class Program
  public static method Main(): int
    var tot: int := 0;
    for var i in 0..<200 do
      using var e: IEnumerable<char> := "abc";
      var n: int := 0;
      for var c in e do n := n + 1; end for;
      tot := tot + n;
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(string_as_ienumerable_char_slot_10808,
           using_var_scope_end_disposal_spec_28_10) {
    JitResult r = runAotChecked(k_string_in_ienumerable_using_loop);
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "600\n");
}
