// Codegen — #10215 (§15.4 / §15.1 / §7.2 / §3.3, v0.361): a collection
// literal RETURNED at an INLINE-array target with a NULLABLE element type
// stored the element UNCONVERTED — the raw payload where the §7.2 tagged
// `{i8 hasValue, T}` slot was expected, so the read-back was uninitialised
// stack memory.
//
// THE DEFECT. `lowerReturnCollectionLiteral` — the shared "materialize this
// literal against this target type" helper (fix #6325, v0.338) — has an
// INLINE-array arm (§15.3's `[N x elem]` aggregate returned BY VALUE) that
// built the aggregate element-by-element and stored each element RAW:
//
//     ev = boxForTarget(ev, targetTy->arrayElement, ...);
//     builder_.CreateStore(ev, gep);          // <-- RAW
//
// The EXPLICIT-ARGUMENT arm of `buildOrderedArgs` (#1382) builds the SAME
// aggregate and stores each element through `coerceToNullableSlot`; so do
// the static-field initializer and the local-decl initializer (both in
// LlvmBackend_Setup.cpp). The RETURN arm was the only spelling of "build an
// inline array from a literal" that did not — the mirror of #2924's
// four-way-mirror finding — and the two DISAGREE when the element type is
// NULLABLE.
//
// For `[3]int?` the element slot is the §7.2 tagged `{i8 hasValue, i32}`
// struct (a nullable VALUE type; `int?` is not a nullable reference). The
// raw `i32` element landed at the slot's address, so the value's LOW BYTE
// became the `hasValue` byte and the 4-byte payload was left UNINITIALISED.
// The read-back was therefore the low half of a stack address.
//
// MEASURED on r30-c1 (afc515db9), the issue's repro verbatim:
//
//     explicit: len=3 e0=1
//     r=13
//     ret: len=3 e0=32764        <- the RETURN path; garbage
//
// (the issue measured 32765 / 32766 — the value varies between runs, which
// is the signature of uninitialised stack memory). The EXPLICIT-argument path
// in the same program reads `e0=1`, which is what the return path must read
// too: §15.4 — "a `return [1, 2, 3]` is admitted when the enclosing method's
// return type determines the target type", and "Inline-array targets are
// value types and are outside this [owned-transfer] requirement".
//
// THE FIX. The return arm's element store now routes through
// `coerceToNullableSlot` — the SAME helper the explicit-argument arm uses,
// not a parallel conversion. The helper returns its argument UNCHANGED
// unless the destination slot IS the tagged struct, so every non-nullable
// element type is byte-identical to before.
//
// ORACLE. `runAot` for the value rows (exact stdout + exit code) and
// `runAotChecked` for the rows that carry the AddressSanitizer /
// LeakSanitizer leg — the 200-iteration loop is what keeps a leak or a
// crash from hiding under the sanitizer's noise. The looped rows read the
// DATA the fix builds (the element values), so a degenerate zero-fill cannot
// pass.
//
// RED on the base (r30-c1 = afc515db9), proved mechanically by reverting the
// one-file source change and re-running the filter with `--no-results-cache`:
// rows 1-4 below read `e0=32764` / `e0=31710` / `e0=2,1061378064` / a
// garbage sum. GREEN with the fix.
//
// NOT IN THIS ISSUE: the `[N]string?` element's RELEASE edge. A
// nullable-REFERENCE element (`string?`) lowers to a plain `ptr` (§7.1), and
// the scope-end walker skips a nullable element
// (`inlineArrayElementCarriesString` / `emitInlineArrayStringReleases_impl`),
// so a runtime-built string in a `[N]string?` leaks — on the EXPLICIT-
// argument arm too, i.e. on the arm this issue leaves alone. Filed
// separately; the boundary control below uses a string LITERAL so the leak
// oracle measures the fix's own effect and not that defect.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the EXACT expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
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
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// THE ISSUE'S REPRO, VERBATIM. The EXPLICIT-argument arm (`AW(10, [1, null,
// 3])`) is the CONTROL: it builds the same aggregate through
// `coerceToNullableSlot` and reads `e0=1` on the base too. The RETURN arm
// (`RF()`) is the arm that was wrong.
//
// Pre-fix (r30-c1): "ret: len=3 e0=32764" — uninitialised stack memory.
const char* kIssueRepro =
    "module M10215; "
    "public class Program "
    "  public static method AW(n: int, xs: [3]int?): int "
    "    Console.WriteLine($\"explicit: len={xs.Length} e0={xs[0]}\"); "
    "    return xs.Length + n; "
    "  end AW; "
    "  public static method RF(): [3]int? "
    "    return [1, null, 3]; "
    "  end RF; "
    "  public static method Main(): int "
    "    var r := AW(10, [1, null, 3]); "
    "    Console.WriteLine($\"r={r}\"); "
    "    var v := RF(); "
    "    Console.WriteLine($\"ret: len={v.Length} e0={v[0]}\"); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The issue's repro LOOPED 200× under the sanitizer, reading the element
// VALUES (all three, including the null one) so a zero-fill cannot pass.
// `?? 0` (§7.7) reads the nullable element's value; the null element
// contributes 0, the two present elements 1 and 3 — so the sum is
// 200 * (1 + 0 + 3) = 800.
//
// Pre-fix: the sum is garbage (the first element's payload is uninitialised
// stack memory), so this row is RED on the base.
const char* kIssueReproLooped =
    "module M10215Loop; "
    "public class Program "
    "  public static method RF(): [3]int? "
    "    return [1, null, 3]; "
    "  end RF; "
    "  public static method Main(): int "
    "    var sum := 0; "
    "    for var k in 0..<200 do "
    "      var v := RF(); "
    "      sum := sum + ((v[0] ?? 0) + (v[1] ?? 0) + (v[2] ?? 0)); "
    "    end; "
    "    Console.WriteLine($\"sum={sum}\"); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The NESTED RETURN: the literal is returned through a LOCAL (`var v := RF();
// return v;`). The aggregate is copied out of the callee and copied back in,
// so the defect reaches the caller through two more spellings of the same
// value. §15.4's target typing is the RETURN's declared type, and the local
// carries that type, so the element must be the tagged representation on both
// hops.
//
// Pre-fix (r30-c1): "ret: len=3 e0=31710" — uninitialised stack memory.
const char* kNestedReturn =
    "module M10215Nested; "
    "public class Program "
    "  public static method RF(): [3]int? "
    "    return [1, null, 3]; "
    "  end RF; "
    "  public static method RF2(): [3]int? "
    "    var v := RF(); "
    "    return v; "
    "  end RF2; "
    "  public static method Main(): int "
    "    var v := RF2(); "
    "    Console.WriteLine($\"ret: len={v.Length} e0={v[0]}\"); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// A NULLABLE RECORD element (§15.1's element-type rule: "A value type other
// than an inline array — a primitive, a record, an enum or a choice, nullable
// or not"). The slot is the tagged `{i8 hasValue, {i32, i32}}` struct.
//
// Pre-fix (r30-c1): "e0=2,1061378064" — the raw record struct landed at the
// slot's address, so the payload was read one field late (X read Y) and the
// second field was uninitialised stack memory.
const char* kNullableRecordElement =
    "module M10215Record; "
    "record Point(X: int, Y: int); "
    "public class Program "
    "  public static method RF(): [2]Point? "
    "    return [new Point(1, 2), null]; "
    "  end RF; "
    "  public static method Main(): int "
    "    var v := RF(); "
    "    Console.WriteLine($\"len={v.Length}\"); "
    "    var e := v[0]; "
    "    if e <> null then "
    "      Console.WriteLine($\"e0={e.X},{e.Y}\"); "
    "    else "
    "      Console.WriteLine(\"e0=null\"); "
    "    end; "
    "    return 0; "
    "  end Main; "
    "end Program;";

// THE BOUNDARY CONTROL: a NULLABLE REFERENCE element (`string?`). §7.1 — a
// nullable reference is a plain pointer, NOT the tagged struct, so the
// element store is byte-identical before and after the fix. This row is
// GREEN on the base (it pins nothing about #10215's own defect): it is the
// suite's boundary control, and it is RED under a plausible WRONG fix — one
// that coerces EVERY element into a tagged struct instead of only a
// nullable-VALUE element, which would clobber the string pointer.
//
// The element is a string LITERAL (not a runtime-built one): the nullable
// element's RELEASE edge is a separate defect (the scope-end walker skips a
// nullable element, and `string?` lowers to a plain `ptr`, so a runtime-built
// string in a `[N]string?` leaks — on the explicit-argument arm too). Filed
// separately; using a literal here keeps this row's leak oracle measuring
// the fix's own effect.
//
// The loop is 200× so a leak or a crash cannot hide under the sanitizer's
// noise.
const char* kNullableStringElement =
    "module M10215String; "
    "public class Program "
    "  public static method RF(): [3]string? "
    "    return [\"a\", null, \"c\"]; "
    "  end RF; "
    "  public static method Main(): int "
    "    var n := 0; "
    "    for var k in 0..<200 do "
    "      var v := RF(); "
    "      Console.WriteLine($\"e0={v[0]} e1={v[1]} e2={v[2]}\"); "
    "      n := n + v.Length; "
    "    end; "
    "    Console.WriteLine($\"n={n}\"); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The 200 lines the boundary control's program prints, plus its final line.
std::string nullableStringElementExpected() {
    std::string out;
    for (int i = 0; i < 200; ++i) out += "e0=a e1=null e2=c\n";
    out += "n=600\n";
    return out;
}

}  // namespace

// ---------------------------------------------------------------------
// (1) THE ISSUE'S REPRO, VERBATIM. The explicit-argument arm is the
// control (green before and after); the return arm is the defect.
// ---------------------------------------------------------------------
BEZEL_TEST(codegen_collection_literal_nullable_element_return_10215,
           issue_repro_inline_array_nullable_element_return_spec_15_4) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "explicit: len=3 e0=1\n"
                    "r=13\n"
                    "ret: len=3 e0=1\n");
}

// ---------------------------------------------------------------------
// (2) The same shape LOOPED 200× under the sanitizer: the element VALUES
// are read (so a zero-fill cannot pass) and the leak oracle runs.
// ---------------------------------------------------------------------
BEZEL_TEST(codegen_collection_literal_nullable_element_return_10215,
           issue_repro_loop_200_no_leak_spec_28_3) {
    JitResult r = runAotChecked(kIssueReproLooped);
    expectClean(r, 0, "sum=800\n");
}

// ---------------------------------------------------------------------
// (3) The NESTED RETURN through a local (`var v := RF(); return v;`).
// ---------------------------------------------------------------------
BEZEL_TEST(codegen_collection_literal_nullable_element_return_10215,
           nested_return_through_local_spec_15_4) {
    JitResult r = runAot(kNestedReturn);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ret: len=3 e0=1\n");
}

// ---------------------------------------------------------------------
// (4) A NULLABLE RECORD element (§15.1's element-type rule).
// ---------------------------------------------------------------------
BEZEL_TEST(codegen_collection_literal_nullable_element_return_10215,
           nullable_record_element_spec_15_1) {
    JitResult r = runAot(kNullableRecordElement);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "len=2\n"
                    "e0=1,2\n");
}

// ---------------------------------------------------------------------
// (5) THE BOUNDARY CONTROL: a NULLABLE REFERENCE element (`string?`), the
// suite's one named control. Green on the base (it pins nothing about
// #10215's defect); red under a plausible wrong fix — one that coerces
// every element into a tagged struct instead of only a nullable-VALUE one.
// ---------------------------------------------------------------------
BEZEL_TEST(codegen_collection_literal_nullable_element_return_10215,
           nullable_string_element_boundary_control_spec_15_1) {
    JitResult r = runAotChecked(kNullableStringElement);
    expectClean(r, 0, nullableStringElementExpected());
}
