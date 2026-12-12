// Regression tests for #10477 — a §27.6 bound method reference over a BARE
// TYPE PARAMETER whose type argument is a PRIMITIVE (`where T: IComparable<T>`,
// `D<int>`) compiled and SEGFAULTed: the thunk was built for the interface
// member's DISPATCH shape and loaded the captured primitive as a POINTER.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 76e9e067a — the issue's
// own repro, `bezelc --sanitize=address`).
//
//   ERROR: AddressSanitizer: SEGV on unknown address 0x000000000005
//     #0 in thunk$0
//     #1 in Prog$D$spec
//     #2 in main
//
// 0x5 is the RECEIVER (5). The thunk was emitted as
//
//   define internal i32 @"thunk$0"(ptr %0, i32 %1) {
//     %2 = load ptr, ptr %0        ; the captured receiver, loaded AS A POINTER
//     %3 = load ptr, ptr %2        ; …and read as a vtable word
//     … bz_itable_lookup … %thunk.ifn(ptr %2, i32 %1)
//
// — the §13 itable dispatch shape, applied to a receiver that is a primitive
// VALUE.
//
// THE RULE. §27.6 (v0.361): "the instance is captured at formation — by
// reference for class- or interface-typed receivers, by copy for value-shaped
// receivers — a record, an enum, a copyable choice, a non-owning inline
// array, a primitive, …" — so a PRIMITIVE receiver is captured BY COPY: the
// capture holds the primitive's value (it did), and the reference's own
// parameter is the instantiated argument type (it was: the specialised thunk
// is `(ptr, i64) -> i32` at `D<long>`). What the dispatch needs is an OBJECT,
// and §8.6 (v0.361) is how a value gets one: "When a value type is used
// where `Object` (or an interface implemented by the value type) is expected,
// the value is boxed: a heap-allocated wrapper holds the value." — and a
// primitive's conformance to `IComparable<T>` / `IEquatable<T>` IS that box
// (stdlib §2.8: the stdlib's primitives conform at their own type only; the
// compiler realises the conformance as the boxed primitive's itable
// `itmap$prim$<T>`, whose slot is `bz$primcmp$<T>`).
//
// THE FIX. The thunk loads the captured primitive with ITS OWN type and
// materialises the §8.6 boxed view of it, then dispatches through the box's
// itable — the same dispatch every other interface call uses. The capture
// stays a by-COPY capture of the primitive's value (§27.6); only the dispatch
// shape changes. §14.2 (v0.361) is the reason the shape may not depend on
// the type argument: "the body cannot tell whether T was satisfied by a
// class, a record, an enum, an interface, a primitive, or another type
// parameter, and does not need to."
//
// ORACLE: the strict AOT path. ROW 1 is the issue's literal repro (the
// program's own output and exit value). ROW 2 is the `IEquatable<T>` twin —
// the other builtin interface a primitive conforms to (§9.1–§9.5), so the
// fix's second conformance arm is pinned too. ROW 3 LOOPS (200 iterations
// inside the program) under the checked AOT oracle — the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit — so the box the
// thunk mints per call (§8.6: a heap-allocated wrapper) must be released when
// the call returns (§28.3 / §28.9) and a per-call leak cannot hide under the
// sanitizer's noise. ROW 4 is the CROSS-MODULE shape: the exported body of a
// generic method is the ERASED template (§11.8 / §14.1), and it is LIVE for
// the binding that crosses a module boundary — so its reference is formed
// with NO active substitution and its receiver's type is the placeholder
// primitive. ROW 5 is the UNSIGNED primitive: each primitive's conformance is
// its OWN boxed view, so the thunk's identity includes the receiver's
// primitive (`bz$primcmp$int` orders signed, `bz$primcmp$uint` unsigned).
// ROW 6 is the `decimal` primitive: a STRUCT payload (§4.4) whose ordering is
// the runtime's `bz_decimal_cmp`.
//
// FAIL-WITHOUT / PASS-WITH. All six rows are RED on the base (r30-c1 @
// 76e9e067a: the program compiles and SEGFAULTS, so it never prints) and
// GREEN with the fix. The reference-type instantiation of the same shape
// (`D<string>`, a REFERENCE receiver — §27.6's "by reference for class- or
// interface-typed receivers") is GREEN on the base, so it pins nothing as a
// gtest row: it is in the lane's probe directory under `corpus-candidates/`.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModules;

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the exact expected output. This is the
// `runAot` row's oracle — the strict AOT path, no sanitizer leg (the
// sanitizer assertions live in `didNotCrash`, which the `runAotChecked` row
// uses).
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The issue's program, as a string: a §27.6 bound method reference over a
// bare type parameter bounded by the builtin `IComparable<T>`, instantiated at
// a PRIMITIVE.
//
// §27.6 (v0.361) resolves the reference "the member resolved on the value
// exactly as the call `v.Scaled()` is" (§26.5), and §14.2 (v0.361) says the
// body "cannot tell whether T was satisfied by a class, a record, an enum, an
// interface, a primitive, or another type parameter" — so `D<int>` must give
// the same answer as the direct call `e.CompareTo(o)` in the same body.
//
// `D` is spelled with the loop count as a parameter so ROW 1 and ROW 3 share
// one program shape.
std::string issueProgram(const char* body) {
    return std::string(
        "module M;\n"
        "public class Prog\n"
        "  static method D<T>(e: T, o: T): int where T: IComparable<T>\n"
        "    var f: (T) -> int := e.CompareTo;\n"
        "    return f(o) * 10 + e.CompareTo(o);\n"
        "  end D;\n"
        "  public static method Main()\n") + body +
           "  end Main;\n"
           "end Prog;\n";
}

// The `decimal` variant: §4.4 (v0.361) makes `decimal` a PRIMITIVE whose
// value is a `{i32×4}` STRUCT, not a scalar — so its boxed view carries
// struct bytes and its ordering is the runtime's `bz_decimal_cmp` (§4.4), not
// a signed/unsigned integer compare.
//
// The body spells ONLY the reference (no direct `e.CompareTo(o)`): the
// DIRECT call over a `decimal` type argument does not lower at all — the
// internal #2491 diagnostic ("return-value expression failed to lower to a
// value") degrades the enclosing expression to zero. That is a SEPARATE
// defect (filed alongside this fix), and a row that mixes the two would
// pin the degraded answer instead of the reference's.
std::string decimalProgram(const char* body) {
    return std::string(
        "module M;\n"
        "public class Prog\n"
        "  static method D<T>(e: T, o: T): int where T: IComparable<T>\n"
        "    var f: (T) -> int := e.CompareTo;\n"
        "    return f(o);\n"
        "  end D;\n"
        "  public static method Main()\n") + body +
           "  end Main;\n"
           "end Prog;\n";
}

// The `IEquatable<T>` twin of the same shape: the other builtin interface a
// primitive conforms to (stdlib §9.1–§9.5), so the fix's second conformance
// arm is pinned by the same defect.
std::string equatableProgram(const char* body) {    return std::string(
        "module M;\n"
        "public class Prog\n"
        "  static method D<T>(e: T, o: T): bool where T: IEquatable<T>\n"
        "    var f: (T) -> bool := e.Equals;\n"
        "    return f(o);\n"
        "  end D;\n"
        "  public static method Main()\n") + body +
           "  end Main;\n"
           "end Prog;\n";
}

}  // namespace

// ---- ROW 1: the issue's own repro ------------------------------------------
//
// §27.6 (v0.361) / §14.2 (v0.361): the reference over `where T: IComparable<T>`
// at the PRIMITIVE type argument `int` captures the receiver by copy and
// compares it as the primitive it is — the same answer the direct call
// `e.CompareTo(o)` gives in the same body (1), so the program prints
// `1 * 10 + 1` = "11".
//
// RED on the base (r30-c1 @ 76e9e067a): the program COMPILES and SEGFAULTS —
// "AddressSanitizer: SEGV on unknown address 0x000000000005 … in thunk$0 <-
// Prog$D$spec <- main" (0x5 is the receiver). GREEN with the fix: "11".
BEZEL_TEST(bound_method_ref_type_param_primitive_10477,
           method_reference_over_a_type_parameter_bound_to_a_primitive_runs_spec_27_6_14_2) {
    const std::string source = issueProgram(
        "    Console.WriteLine(D<int>(5, 3));\n");
    expectRan(runAot(source), 0, "11\n");
}

// ---- ROW 2: the IEquatable<T> twin ------------------------------------------
//
// The same shape over the other builtin interface a primitive conforms to:
// `e.Equals` captured by copy over a primitive receiver, answering the same
// as the direct call would (5 ≠ 3, 5 = 5).
//
// RED on the base (r30-c1 @ 76e9e067a): the program COMPILES and SEGFAULTS
// (the same thunk, the same pointer load). GREEN with the fix: "False" then
// "True".
BEZEL_TEST(bound_method_ref_type_param_primitive_10477,
           method_reference_over_a_type_parameter_bound_to_an_iequatable_primitive_runs_spec_27_6_14_2) {
    const std::string source = equatableProgram(
        "    Console.WriteLine(D<int>(5, 3));\n"
        "    Console.WriteLine(D<int>(5, 5));\n");
    expectRan(runAot(source), 0, "False\nTrue\n");
}

// ---- ROW 3: the same shape, 200 iterations, under the sanitizer -------------
//
// The thunk mints a §8.6 box per call (the primitive's boxed view, the object
// the §13 dispatch runs on) and releases it when the call returns (§28.3 /
// §28.9). 200 calls must leave nothing behind, and the capture — a by-COPY
// capture of the primitive's value — must own nothing either.
//
// The total is 200 × 11 = 2200.
//
// RED on the base (r30-c1 @ 76e9e067a): the program SEGFAULTS on the first
// call, so it never reaches the total. GREEN with the fix: "2200", ASan
// clean, LSan clean (0 allocations / 0 bytes).
BEZEL_TEST(bound_method_ref_type_param_primitive_10477,
           method_reference_over_a_type_parameter_bound_to_a_primitive_looped_is_leak_free_spec_27_6_28_9) {
    const std::string source = issueProgram(
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      total := total + D<int>(5, 3);\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n");
    expectClean(runAotChecked(source), 0, "2200\n");
}

// ---- ROW 4: the CROSS-MODULE shape (the ERASED template) --------------------
//
// §14.1 / §11.8 (v0.361): a generic method's body is formed at the type
// arguments the use site names — but the EXPORTED body of a generic method is
// the ERASED template (`bz$M.Program$D`), and it is LIVE for the binding that
// crosses a module boundary: the importer calls it at the i32 placeholder
// (the #1943/#428 width gate admits a type argument whose representation fits
// the placeholder — `int` does).
//
// ⇒ the erased body's §27.6 reference is formed with NO active substitution,
// so its receiver's type is the PLACEHOLDER primitive — the reading
// `templatePlaceholderIntFor` makes — and the same by-COPY capture holds.
//
// RED on the base (r30-c1 @ 76e9e067a): the erased body loads the captured
// primitive as a pointer and SEGFAULTS. GREEN with the fix: "11" — the same
// answer the specialized body gives.
BEZEL_TEST(bound_method_ref_type_param_primitive_10477,
           method_reference_over_a_type_parameter_in_an_imported_generic_method_runs_spec_27_6_11_8) {
    const std::string lib =
        "module Lib; "
        "public class Prog "
        "  public static method D<T>(e: T, o: T): int where T: IComparable<T> "
        "    var f: (T) -> int := e.CompareTo; "
        "    return f(o) * 10 + e.CompareTo(o); "
        "  end D; "
        "end Prog; ";
    const std::string app =
        "module App; import Lib; class C "
        "  public static method Main(): int "
        "    Console.WriteLine(Lib.Prog.D<int>(5, 3)); "
        "    return 0; "
        "  end Main; end C; ";
    const JitResult r = runAotModules({ModuleSource{"Lib", lib},
                                        ModuleSource{"App", app}},
                                       "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "11\n");
}

// ---- ROW 5: the UNSIGNED primitive (the thunk's identity) -------------------
//
// §4.4 / stdlib §2.8 (v0.361): the primitives' conformance to
// `IComparable<T>` is the BOXED primitive's, and each primitive's own
// ordering is its own: `bz$primcmp$int` orders SIGNED and `bz$primcmp$uint`
// orders UNSIGNED. The two are therefore not the same thunk — even though
// their LLVM signatures are identical (`int`, `uint` and `char` are all
// `i32`), and even though the ERASED template's thunk (the placeholder `int`)
// is emitted FIRST and would otherwise be inherited.
//
// MEASURED: `4000000000U` is `-294967296` as an `i32`. A SIGNED order reads
// it as less than `1`, so the reference would answer `-1` where the direct
// call `e.CompareTo(o)` in the same body answers `1` — the two spellings of
// §27.6's "the member resolved on the value exactly as the call `v.Scaled()`
// is" (§26.5) disagreeing.
//
// RED on the base (r30-c1 @ 76e9e067a): the program SEGFAULTS (the same
// thunk, the same pointer load). RED with the boxing half alone: the answer
// is "-11" (the signed order) where the direct call gives "11". GREEN with
// the fix: "11" — the reference and the direct call agree.
BEZEL_TEST(bound_method_ref_type_param_primitive_10477,
           method_reference_over_a_type_parameter_bound_to_an_unsigned_primitive_agrees_with_the_direct_call_spec_27_6) {
    const std::string source = issueProgram(
        "    Console.WriteLine(D<uint>(4000000000U, 1U));\n");
    expectRan(runAot(source), 0, "11\n");
}

// ---- ROW 6: the `decimal` primitive (a STRUCT payload) ----------------------
//
// §4.4 (v0.361): `decimal` is a primitive whose value is a `{i32×4}` struct,
// so its §8.6 box carries struct bytes and its ordering is the runtime's
// `bz_decimal_cmp` (§4.4) — the slot the boxed decimal's itmap holds. The
// reference over a `decimal` type argument must therefore answer the
// DECIMAL's order: 12.5m is less than 13.5m, so `-1`.
//
// RED on the base (r30-c1 @ 76e9e067a): the program SEGFAULTS (the same
// thunk, the same pointer load). GREEN with the fix: "-1".
BEZEL_TEST(bound_method_ref_type_param_primitive_10477,
           method_reference_over_a_type_parameter_bound_to_a_decimal_primitive_answers_the_decimal_ordering_spec_27_6) {
    const std::string source = decimalProgram(
        "    Console.WriteLine(D<decimal>(12.5m, 13.5m));\n");
    expectRan(runAot(source), 0, "-1\n");
}
