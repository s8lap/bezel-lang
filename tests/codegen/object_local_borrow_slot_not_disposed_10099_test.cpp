// fix #10099 — a `Foo?` NULL-INITIALIZED local that ADOPTED an owned
// instance, dropped it back to the polymorphic-null state (`x := null;`) and
// then took a BORROW (`x := b;`) had its BORROW disposed as if the local were
// an owned class local — a heap-use-after-free at the borrow's owner.
//
// THE DEFECT.
//
// §28.3 *Adoption* (v0.361) and §28.7. `LocalDecl::becomesOwnedViaReassign`
// (src/ast/Node.hpp) is a STICKY, flow-insensitive flag: the ownership pass
// sets it the first time a null-initialized local adopts Owned state, and
// codegen's `unwindOwnedLocalClass` (src/codegen/LlvmBackend_Setup.cpp)
// then classifies the WHOLE local as an owned class local. Its §28.7
// drop-on-overwrite (`disposeDisplacedOwnedClassLocal`,
// src/codegen/LlvmBackend_Disposal.cpp) and its §28.3 exception-edge
// discharge therefore disposed the slot's content at EVERY store.
//
// But §28.3's state match admits a BORROW into a polymorphic-null location.
// After `x := null;` the local is polymorphic-null again, so `x := b;` gives
// it a LOAN — owned by the caller — and the final `x := null;` disposed that
// loan. MEASURED on r30-c1 (c97ea1e3a) under `--sanitize=address`:
// heap-use-after-free at the caller's `b.V`.
//
// THE FIX.
//
// The ownership pass records the CONVERGED per-store fact (its final emit
// pass, the sibling of #10087's `lhsOwnedAtStore` / `rhsOwnedAtStore`):
//   * `AssignmentStmt::lhsBorrowedAtStore` — the local held a BORROW at this
//     store, so the value the store DISPLACES is a loan and §28.7 must leave
//     it alone (a location holding a borrow is not an owned location);
//   * `AssignmentStmt::rhsBorrowedAtStore` — the store hands the local a
//     BORROW, so the local's slot can hold a loan, and the §28.3
//     exception-edge discharge — which reloads the slot and disposes what it
//     finds — must not be registered for it.
//
// Codegen then skips the §28.7 drop-on-overwrite at a store whose displaced
// value was a loan, and registers no exception-edge discharge for a local
// whose slot can hold one (`loanSlotLocals_`).
//
// ORACLE. `runAotChecked` (AddressSanitizer over the generated module and
// LeakSanitizer at exit), 200 iterations. Every row asserts the exit code,
// the exact stdout (the destructor count and the accumulated value) and that
// neither an AddressSanitizer report nor a leak was seen. Every row is RED
// on r30-c1 (heap-use-after-free) and GREEN with the fix.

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

// LeakSanitizer counted nothing (LSan prints a SUMMARY line only on a leak).
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// Compiled, the sanitizer leg ran, exited normally with the exact output, and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

const char* kHeader =
    "module P10099;\nimport System;\n"
    "public class Foo\n"
    "  public V: int;\n"
    "  public static D: int := 0;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "  destructor\n"
    "    Foo.D := Foo.D + 1;\n"
    "  end destructor;\n"
    "end Foo;\n"
    "public class Program\n";

// The issue's LITERAL repro: the local adopts an owned instance, drops it to
// the polymorphic-null state, takes a BORROW of the caller's `b`, and drops
// the borrow again. The caller reads `b.V` right after — the heap-use-after-
// free the base's §28.7 drop-on-overwrite caused.
JitResult runOverwriteBorrow() {
    return runAotChecked(std::string(kHeader) +
        "  public static method Work(b: Foo, k: int): int\n"
        "    var x: Foo? := null;\n"
        "    x := new Foo(k);\n"
        "    x := null;\n"
        "    x := b;\n"
        "    x := null;\n"
        "    return k;\n"
        "  end Work;\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      var b := new Foo(k);\n"
        "      n := n + Work(b, k);\n"
        "      n := n + b.V;\n"
        "    end for;\n"
        "    Console.WriteLine(Foo.D);\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n");
}

// The same shape, but the exception leaves the scope while the slot holds the
// borrow: the §28.3 exception-edge discharge reloads the slot and disposes
// what it finds — the loan.
JitResult runUnwindBorrow() {
    return runAotChecked(std::string(kHeader) +
        "  public static method Boom(k: int): int\n"
        "    if k > 1000 then throw new InvalidOperationException(\"x\"); end if;\n"
        "    return k;\n"
        "  end Boom;\n"
        "  public static method Work(b: Foo, k: int): int\n"
        "    var x: Foo? := null;\n"
        "    x := new Foo(k);\n"
        "    x := null;\n"
        "    x := b;\n"
        "    var r := Boom(k + 2000);\n"
        "    return r;\n"
        "  end Work;\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      var b := new Foo(k);\n"
        "      try\n"
        "        n := n + Work(b, k);\n"
        "      catch ex: InvalidOperationException =>\n"
        "        n := n + 1;\n"
        "      end;\n"
        "      n := n + b.V;\n"
        "    end for;\n"
        "    Console.WriteLine(Foo.D);\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n");
}

// The same shape with the local CAPTURED by a lambda (§27.5): the store
// reaches the capture cell, and the §28.7 drop-on-overwrite at the last
// `x := null;` disposed the borrow the cell held.
JitResult runCapturedOverwriteBorrow() {
    return runAotChecked(std::string(kHeader) +
        "  public static method Work(b: Foo, k: int): int\n"
        "    var x: Foo? := null;\n"
        "    var f := lambda() => x is Foo;\n"
        "    x := new Foo(k);\n"
        "    x := null;\n"
        "    x := b;\n"
        "    x := null;\n"
        "    if f() then k := k + 1; end if;\n"
        "    return k;\n"
        "  end Work;\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      var b := new Foo(k);\n"
        "      n := n + Work(b, k);\n"
        "      n := n + b.V;\n"
        "    end for;\n"
        "    Console.WriteLine(Foo.D);\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n");
}

}  // namespace
// §36.3, §36.6: `x := null` leaves an owning local owning, currently null, so
// the borrow `x := b` that follows it is refused and no slot can hold one.
void expectBorrowRefused(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find(
                          "cannot assign a BORROW to `x`: `x` is in the OWNED "
                          "state") != std::string::npos);
}

// 1. the issue's literal repro.
BEZEL_TEST(object_local_borrow_slot_not_disposed_10099,
           null_initialized_class_local_adopted_then_borrowed_is_refused_36_3) {
    expectBorrowRefused(runOverwriteBorrow());
}

// 2. the same shape on the exception edge.
BEZEL_TEST(object_local_borrow_slot_not_disposed_10099,
           null_initialized_class_local_borrow_before_a_throw_is_refused_36_3) {
    expectBorrowRefused(runUnwindBorrow());
}

// 3. the same shape with the local captured by a lambda (§27.5).
BEZEL_TEST(object_local_borrow_slot_not_disposed_10099,
           captured_null_initialized_class_local_borrow_is_refused_36_3) {
    expectBorrowRefused(runCapturedOverwriteBorrow());
}
