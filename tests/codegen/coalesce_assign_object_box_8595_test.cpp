// fix #8595 (§8.6 *Boxing* / §5.1 *Implicit conversions* / §7.7
// *Null-coalescing*, v0.361): `Object? ??= 5` stored the UNBOXED int into the
// pointer slot and the program died with SIGSEGV.
//
// THE DEFECT (MEASURED on r30-c1 = a58e4fade, the staging tip this fix
// branches from). The issue's own repro, verbatim:
//
//     module M;
//     import System;
//     public class Program
//       public static method Main()
//         var q: Object? := null;
//         q ??= 5;
//         Console.WriteLine(q is int);
//       end Main;
//     end Program;
//
// bezelc exits 0 — the module even VERIFIES — and the BINARY dies with
// SIGSEGV (rc 139). The emitted IR (BEZEL_DUMP_IR=1) was:
//
//     call.cont:
//       %0 = alloca ptr, align 8
//       store ptr null, ptr %0, align 8
//       %2 = icmp eq ptr %1, null
//       br i1 %2, label %coaleq.do, label %coaleq.end
//     coaleq.do:
//       store i32 5, ptr %0, align 4        ; <- an i32 into a POINTER slot
//       br label %coaleq.end
//
// The store is malformed — a value where a pointer belongs — but the LLVM
// verifier does NOT reject it (an opaque pointer carries no element type to
// check the stored value against), so the defect reached the BINARY: `q is
// int` read a box vtable out of the pointer 0x5 and faulted.
//
// THE CAUSE. §5.1's `int` → `Object` conversion is §8.6's BOXING ("when a
// value type is used where `Object` … is expected, the value is boxed: a
// heap-allocated wrapper holds the value"), and §7.7's typing rule for the
// compound form ("the right operand must be implicitly convertible (§5.1) to
// `T` or to `T?`") admits it. The `:=` arm boxes (the shared `boxForTarget`
// helper); the `??=` arm returned before it, so the RAW `i32` was stored.
//
// THE FIX. The `??=` arm boxes the right operand against the TARGET's own
// type — §8.6's box — exactly as the `:=` arm does, and the slot's box-state
// bit (the bit the scope-end release consults) is set where the box is
// stored, so the box is discharged exactly once (§28.9: "boxed values are
// runtime-managed").
//
// THE ROWS.
//   T1 — the issue's own repro, VERBATIM: the stored value is a BOX, so
//        `q is int` answers True.
//   T2 — the BOOL sibling (`q ??= true`): the same defect, a different value
//        type — the stored value must be a box as well.
//   T3 — the LEAK leg: the §8.6 box is released exactly once, so 200
//        iterations under the AddressSanitizer / LeakSanitizer net leak
//        nothing.
//
// ALL THREE ROWS ARE RED ON THE BASE: the base's program SEGFAULTED (the
// `is` test read the box vtable out of the pointer 0x5), so none of them
// ran.
//
// NOTE (the IR verifier is NOT the oracle here). The base's module VERIFIED
// — an opaque pointer has no element type for the verifier to compare the
// stored value against — so the defect is only observable by RUNNING the
// program. The corpus candidates that pin the unchanged neighbours are in
// the lane's probe directory, not here: a green-on-base row pins nothing.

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
// normally with the program's own exit code and the exact expected output,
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

}  // namespace

// ===========================================================================
// T1 — the issue's own repro, verbatim. §8.6: the value-typed right operand
// is BOXED, so the slot holds a box and `q is int` answers True.
//
// RED on the base: the program died with SIGSEGV (rc 139) — the raw `i32`
// had been stored into the pointer slot.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_assign_object_box_8595,
           value_typed_rhs_is_boxed_into_the_object_slot_sec_8_6) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var q: Object? := null;\n"
        "    q ??= 5;\n"
        "    Console.WriteLine(q is int);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n");
}

// ===========================================================================
// T2 — the BOOL sibling: the same defect over a different value type. The
// stored value must be a §8.6 box as well.
//
// RED on the base: the program died with SIGSEGV (rc 139).
// ===========================================================================
BEZEL_TEST(codegen_coalesce_assign_object_box_8595,
           bool_rhs_is_boxed_into_the_object_slot_sec_8_6) {
    auto r = runAot(
        "module M8595b;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var q: Object? := null;\n"
        "    q ??= true;\n"
        "    Console.WriteLine(q is bool);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n");
}

// ===========================================================================
// T3 — the LEAK leg. §28.9: "boxed values are runtime-managed" — the §8.6
// box the compound form stores is the slot's own +1 and is discharged
// exactly once, so 200 iterations leak NOTHING (one 24 B box per iteration
// would be 4800 B / 200 allocations).
//
// The loop runs INSIDE the program, so the leak cannot hide under the
// sanitizer's noise.
//
// RED on the base: the program SEGFAULTED on the first iteration.
// ===========================================================================
BEZEL_TEST(codegen_coalesce_assign_object_box_8595,
           the_box_the_compound_form_stores_is_released_once_sec_28_9) {
    const std::string source =
        "module M8595c;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      var q: Object? := null;\n"
        "      q ??= 5;\n"
        "      if q is int then n := n + 1; end if;\n"
        "    end;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}
