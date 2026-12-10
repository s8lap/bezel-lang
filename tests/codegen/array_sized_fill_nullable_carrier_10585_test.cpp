// Regression test for issue #10585 — `new Array<T?>(size, fill)` must store
// the fill in the ELEMENT's representation.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §7.2 *Nullable value types* (v0.361): "A value type wrapped in `?`
//     is an optional: it either holds a value or `null`." — an optional is
//     carried by the TAGGED `{ hasValue; value }` representation the compiler
//     uses for `T?` everywhere else (the `!` unwrap, the `??` merge and the
//     `is null` test all read it), so the `null` of `T?` is the carrier's
//     ZERO, not a null pointer.
//   * stdlib §4.4 (v0.361) declares, on `Array<T>`:
//         public constructor(size: int, fill: T);   // Count = size, every slot = fill
//     so the fill reaches EVERY slot, and it reaches it IN THE ELEMENT'S
//     REPRESENTATION — for a nullable-VALUE element that representation is
//     the §7.2 carrier.
//
// THE DEFECT. The constructor lowering spilled the RAW lowered fill into the
// element slot and stored it byte-for-byte, so the two fill shapes were both
// wrong:
//
//   * a `null` literal lowers to a bare null POINTER (the null literal is
//     context-typed only where a target type constrains it, and the
//     constructor's fill position does not constrain it), and the EIGHT-byte
//     pointer store OVERFLOWED the TWO-byte `bool?` carrier slot —
//     MEASURED on the base: an AddressSanitizer stack-buffer-overflow
//     ("WRITE of size 8" into the 2-byte slot) that aborts the program;
//   * a NON-NULL fill stored the bare inner value, so the carrier's
//     `hasValue` tag byte held the VALUE's low byte and the payload was
//     never written — MEASURED on the base: `new Array<int?>(3, 5)` read
//     back 0, and `new Array<bool?>(3, true)` read back `false`.
//
// The narrower the carrier, the worse: `bool?` / `byte?` are two-byte
// carriers and `short?` is four, so the pointer store overflowed them; the
// eight-byte carriers (`int?`, `char?`, `float?`) happened to take the eight
// zero bytes of a null pointer as a correct null carrier, which is why only
// the NARROW carriers crashed.
//
// MEASURED on the base (`r30-c1` = 7818b116a): the issue's own repro
// (`new Array<bool?>(3, null)`) aborts with
//   "ERROR: AddressSanitizer: stack-buffer-overflow ... WRITE of size 8"
// and the two non-null-fill rows read back the wrong value.
//
// WHY THE ORACLE IS THE CHECKED (ASan) ONE. The defect is a MEMORY-SAFETY
// one: without the sanitizer the eight-byte store lands in the stack's
// alignment gap and the program can print the right answer anyway, so a
// plain `runAot` row would be GREEN on the base and would pin nothing.
// `runAotChecked` compiles the generated code with AddressSanitizer, and the
// row asserts the sanitizer report is ABSENT — so the base's overflow fails
// the row instead of hiding in the gap.
//
// WHY EVERY ROW LOOPS 200 TIMES. The array is built and released 200× inside
// the program, so the sanitizer sees hundreds of fill stores and the
// LeakSanitizer leg has 200 arrays to account for (CLAUDE.md, *Test and oracle
// rules*: "one-shot leak repros (loop 50–500×)"), and the row asserts
// LeakSanitizer counted nothing.
//
// THE CONTROLS ARE NOT HERE. The admitting twins — a nullable REFERENCE
// element (`Array<string?>(3, null)`, whose slot is a plain pointer, NOT a
// carrier), a NON-nullable element (`Array<int>(3, 5)`) and a nullable
// element with a WIDE carrier (`Array<int?>(3, null)`) — are green on the
// BASE as well as on the fix, so they are not gtest rows; they are left in
// the lane's `probes/corpus-candidates/` directory for the harvest lane.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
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
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The 200-iteration loop, so the fill store runs hundreds of times under the
// sanitizer and 200 arrays reach the leak check.
const char* kLoop200 = "    for var i in 0..<200 do\n";

// The program's head, shared by every row.
const char* kHead =
    "module S;\n"
    "import System.Collections.Generic;\n"
    "public class M\n"
    "  public static method Main(): int\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// spec §7.2 + stdlib §4.4: `new Array<bool?>(3, null)` fills every slot with
// the `null` of `bool?` — the carrier's ZERO — and the fill must reach the
// slot IN the carrier's representation (TWO bytes), never as an eight-byte
// pointer.
//
// On the base this row is RED: the program aborts with an AddressSanitizer
// stack-buffer-overflow ("WRITE of size 8" into the two-byte carrier slot)
// before it can print anything.
BEZEL_TEST(array_sized_fill_nullable_carrier_10585,
           bool_nullable_null_fill_is_the_carrier_zero) {
    const JitResult r = runAotChecked(
        std::string(kHead) +
        kLoop200 +
        "      using var a := new Array<bool?>(3, null);\n"
        "      a[1] := true;\n"
        "      if a[1]! <> true then return 2; end;\n"
        "      if a[0] is not null then return 3; end;\n"
        "    end for;\n"
        "    using var b := new Array<bool?>(3, null);\n"
        "    b[1] := true;\n"
        "    Console.WriteLine(b[1]!);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end M;\n");
    expectClean(r, 0, "True\n");
}

// ── A NON-NULL fill into the same narrow carrier ─────────────────────────────
// stdlib §4.4: "every slot = fill" — the fill is the optional's PRESENT
// value, so the carrier's tag byte is 1 and its payload is the value.
//
// On the base this row is RED: the bare `i1` was stored into the carrier, so
// the tag byte held the value's low byte and the payload stayed zero — the
// element read back `false` and the program exited 1.
BEZEL_TEST(array_sized_fill_nullable_carrier_10585,
           bool_nullable_true_fill_is_a_present_carrier) {
    const JitResult r = runAotChecked(
        std::string(kHead) +
        kLoop200 +
        "      using var a := new Array<bool?>(3, true);\n"
        "      if a[0]! <> true then return 1; end;\n"
        "      if a[2]! <> true then return 2; end;\n"
        "    end for;\n"
        "    using var b := new Array<bool?>(3, true);\n"
        "    Console.WriteLine(b[0]!);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end M;\n");
    expectClean(r, 0, "True\n");
}

// ── A NON-NULL fill into a WIDE carrier ──────────────────────────────────────
// The eight-byte carriers (`int?` = `{ i8, i32 }`) took the eight zero bytes
// of a null pointer as a correct null carrier by ACCIDENT; a non-null fill
// still reached the slot untagged, so the payload was never written.
//
// On the base this row is RED: `new Array<int?>(3, 5)` read back 0 and the
// program exited 1.
BEZEL_TEST(array_sized_fill_nullable_carrier_10585,
           int_nullable_fill_is_a_present_carrier) {
    const JitResult r = runAotChecked(
        std::string(kHead) +
        kLoop200 +
        "      using var a := new Array<int?>(3, 5);\n"
        "      if a[0]! <> 5 then return 1; end;\n"
        "      if a[2]! <> 5 then return 2; end;\n"
        "    end for;\n"
        "    using var b := new Array<int?>(3, 5);\n"
        "    Console.WriteLine(b[0]!);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end M;\n");
    expectClean(r, 0, "5\n");
}

// ── The NARROWEST carrier but one: `byte?` ───────────────────────────────────
// `byte?` is `{ i8, i8 }` — TWO bytes, like `bool?` — so the eight-byte
// pointer store overflowed it exactly as it overflowed `bool?`.
//
// On the base this row is RED: the same AddressSanitizer stack-buffer-overflow.
BEZEL_TEST(array_sized_fill_nullable_carrier_10585,
           byte_nullable_null_fill_is_the_carrier_zero) {
    const JitResult r = runAotChecked(
        std::string(kHead) +
        kLoop200 +
        "      using var a := new Array<byte?>(3, null);\n"
        "      if a[0] is not null then return 1; end;\n"
        "    end for;\n"
        "    using var b := new Array<byte?>(3, null);\n"
        "    Console.WriteLine(b[0] is null);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end M;\n");
    expectClean(r, 0, "True\n");
}
