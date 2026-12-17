// Regression tests for #10644 — a §27.6 bound method reference over a BARE
// TYPE PARAMETER whose type argument is a stdlib VALUE-BUILTIN (`where T:
// IComparable<T>`, `D<Guid>`) compiled and SEGFAULTed: the thunk was built
// for the interface member's DISPATCH shape and loaded the captured value as
// a POINTER.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ f30ec0d8d — the issue's
// own repro, `bezelc --sanitize=address`).
//
//   ERROR: AddressSanitizer: SEGV on unknown address 0x000000000000
//     #0 in thunk$1
//     #1 in Prog$D$spec
//     #2 in main
//
// The captured value is a `Guid` — 16 bytes. The thunk was emitted as
//
//   define internal i32 @"thunk$1"(ptr %0, %bz.guid %1) {
//     %2 = load ptr, ptr %0        ; the captured Guid, loaded AS A POINTER
//     %3 = load ptr, ptr %2        ; …and read as a vtable word
//     … bz_itable_lookup … %thunk.ifn(ptr %2, %bz.guid %1)
//
// — the §13 itable dispatch shape, applied to a receiver that is a VALUE.
//
// THE RULE. §27.6 (v0.361): "the instance is captured at formation — by
// reference for class- or interface-typed receivers, by copy for value-shaped
// receivers — a record, an enum, a copyable choice, a non-owning inline
// array, a primitive, …" — so a VALUE-BUILTIN receiver (stdlib §2.5–§2.6
// declare `Guid` / `DateTime` / `TimeSpan` / `DateOnly` / `TimeOnly` as
// `public record`s, so they are VALUE types, not primitives) is captured BY
// COPY: the capture holds the value's bytes (it did), and the reference's own
// parameter is the instantiated argument type (it was: the specialised thunk
// is `(ptr, %bz.guid) -> i32` at `D<Guid>`). What the dispatch needs is an
// OBJECT, and §8.6 (v0.361) is how a value gets one: "When a value type is
// used where `Object` (or an interface implemented by the value type) is
// expected, the value is boxed: a heap-allocated wrapper holds the value." —
// and a VALUE-BUILTIN's conformance to `IComparable<T>` / `IEquatable<T>` IS
// that box (stdlib §2.5–§2.6: `Guid: IComparable<Guid>, IEquatable<Guid>`;
// the compiler realises it as the box vtable `pvtvb$<nm>`, whose itmap
// carries the `IComparable` / `IEquatable` pairs — `bz$vbcmpT$<nm>` /
// `bz$vbeqT$<nm>`, #8288).
//
// THE FIX. The thunk loads the captured value with ITS OWN type and
// materialises the §8.6 boxed view of it, then dispatches through the box's
// itable — the same dispatch every other interface call uses. The capture
// stays a by-COPY capture of the value's bytes (§27.6); only the dispatch
// shape changes. §14.2 (v0.361) is the reason the shape may not depend on
// the type argument: "the body cannot tell whether T was satisfied by a
// class, a record, an enum, an interface, a primitive, or another type
// parameter, and does not need to." This is the sibling of #10477 (the
// PRIMITIVE case), whose fix this one mirrors.
//
// ORACLE: the strict AOT path. ROW 1 is the issue's literal repro (the
// program's own output and exit value). ROW 2 is the `IEquatable<T>` twin —
// the other builtin interface a value-builtin conforms to (stdlib §2.5–§2.6),
// so the fix's second conformance arm is pinned too. ROW 3 is the OTHER FOUR
// value-builtins at `CompareTo`, each answering exactly as the direct call
// `e.CompareTo(o)` in the same body answers (§27.6: the reference forms "the
// member resolved on the value exactly as the call `v.Scaled()` is" — §26.5).
// ROW 4 is the same four at `Equals`. ROW 5 LOOPS (200 iterations inside the
// program) under the checked AOT oracle — the AddressSanitizer pass over the
// GENERATED module and LeakSanitizer at exit — so the box the thunk mints per
// call (§8.6: a heap-allocated wrapper) must be released when the call returns
// (§28.3 / §28.9) and a per-call leak cannot hide under the sanitizer's
// noise. ROW 6 is the reference STORED IN A LOCAL, PASSED to another method
// and RETURNED from one.
//
// FAIL-WITHOUT / PASS-WITH. All six rows are RED on the base (r30-c1 @
// f30ec0d8d: the program compiles and SEGFAULTS, so it never prints) and
// GREEN with the fix. The USER-RECORD receiver (a value-shaped receiver whose
// §27.6 formation devirtualises to the value type's own witness) and the
// PRIMITIVE receiver (#10477's arm) are GREEN on the base, so they pin
// nothing as gtest rows: they are in the lane's probe directory under
// `corpus-candidates/`.
//
// NOT EXPRESSIBLE (MEASURED): a §27.6 method reference to the §8.1 universal
// surface over a type parameter — `var f: () -> string := e.ToString;` — is
// REFUSED at the formation site with "the initializer for `f` has a type that
// is not implicitly convertible to the target type (§5.1)". The refusal is
// RECEIVER-INDEPENDENT (a user record's `r.ToString` and a `Guid`'s
// `g.ToString` are refused the same way), so it is a sema-level limitation of
// the method-reference form, not part of this defect. The CALL spellings
// `e.ToString()` / `e.GetHashCode()` over the same type parameter do compile
// and run, on the base as well as on this tip.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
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
// a stdlib VALUE-BUILTIN.
//
// §27.6 (v0.361) resolves the reference "the member resolved on the value
// exactly as the call `v.Scaled()` is" (§26.5), and §14.2 (v0.361) says the
// body "cannot tell whether T was satisfied by a class, a record, an enum, an
// interface, a primitive, or another type parameter" — so `D<Guid>` must give
// the same answer as the direct call `e.CompareTo(o)` in the same body.
//
// `D` is spelled with the loop count as a parameter so the rows share one
// program shape.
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

// The `IEquatable<T>` twin of the same shape: the other builtin interface a
// value-builtin conforms to (stdlib §2.5–§2.6), so the fix's second
// conformance arm is pinned by the same defect.
std::string equatableProgram(const char* body) {
    return std::string(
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
// at the VALUE-BUILTIN type argument `Guid` captures the receiver by copy and
// compares it as the value it is — the same answer the direct call
// `e.CompareTo(o)` gives in the same body (0), so the program prints "0".
//
// RED on the base (r30-c1 @ f30ec0d8d): the program COMPILES and SEGFAULTS —
// "AddressSanitizer: SEGV on unknown address 0x000000000000 … in thunk$1 <-
// Prog$D$spec <- main" (the captured Guid's bytes read as a vtable pointer).
// GREEN with the fix: "0".
BEZEL_TEST(bound_method_ref_type_param_value_builtin_10644,
           method_reference_over_a_type_parameter_bound_to_a_value_builtin_runs_spec_27_6_14_2) {
    const std::string source =
        "module M;\n"
        "public class Prog\n"
        "  static method D<T>(e: T, o: T): int where T: IComparable<T>\n"
        "    var f: (T) -> int := e.CompareTo;\n"
        "    return f(o);\n"
        "  end D;\n"
        "  public static method Main()\n"
        "    Console.WriteLine(D<Guid>(Guid.Empty, Guid.Empty));\n"
        "  end Main;\n"
        "end Prog;\n";
    expectRan(runAot(source), 0, "0\n");
}

// ---- ROW 2: the IEquatable<T> twin ------------------------------------------
//
// The same shape over the other builtin interface a value-builtin conforms to:
// `e.Equals` captured by copy over a `Guid` receiver, answering the same as
// the direct call would (two empty Guids are equal; an empty and a fresh one
// are not).
//
// RED on the base (r30-c1 @ f30ec0d8d): the program COMPILES and SEGFAULTS
// (the same thunk, the same pointer load). GREEN with the fix: "True" then
// "False".
BEZEL_TEST(bound_method_ref_type_param_value_builtin_10644,
           method_reference_over_a_type_parameter_bound_to_an_iequatable_value_builtin_runs_spec_27_6_14_2) {
    const std::string source = equatableProgram(
        "    Console.WriteLine(D<Guid>(Guid.Empty, Guid.Empty));\n"
        "    Console.WriteLine(D<Guid>(Guid.Empty, Guid.NewGuid()));\n");
    expectRan(runAot(source), 0, "True\nFalse\n");
}

// ---- ROW 3: the other four value-builtins at CompareTo -----------------------
//
// stdlib §2.5–§2.6 (v0.361): `DateTime`, `TimeSpan`, `DateOnly` and `TimeOnly`
// are VALUE-BUILTIN records too, and each one's order is its OWN
// (`DateTime`'s is the tick order, `TimeSpan`'s its signed span). The
// reference must answer exactly as the direct call `e.CompareTo(o)` in the
// same body answers — the program prints `f(o) * 10 + e.CompareTo(o)`, so
// "-11" says both spellings agree on "-1" (the reference is not off by a
// factor of ten and does not answer 0).
//
// RED on the base (r30-c1 @ f30ec0d8d): the program COMPILES and SEGFAULTS on
// the first call, so it never prints. GREEN with the fix: four "-11".
BEZEL_TEST(bound_method_ref_type_param_value_builtin_10644,
           method_reference_over_a_type_parameter_bound_to_the_temporal_value_builtins_agrees_with_the_direct_call_spec_27_6) {
    const std::string source = issueProgram(
        "    Console.WriteLine(D<DateTime>(new DateTime(2024, 3, 15), new DateTime(2024, 3, 16)));\n"
        "    Console.WriteLine(D<TimeSpan>(TimeSpan.Zero, TimeSpan.FromHours(1)));\n"
        "    Console.WriteLine(D<DateOnly>(new DateOnly(2024, 3, 15), new DateOnly(2024, 3, 16)));\n"
        "    Console.WriteLine(D<TimeOnly>(new TimeOnly(12, 30), new TimeOnly(13, 30)));\n");
    expectRan(runAot(source), 0, "-11\n-11\n-11\n-11\n");
}

// ---- ROW 4: the other four value-builtins at Equals -------------------------
//
// The same four at the `IEquatable<T>` member: each value-builtin's
// conformance to `IEquatable<T>` is its OWN boxed view (§8.6), so the
// reference answers each value's own equality — `True` for four equal pairs.
//
// RED on the base (r30-c1 @ f30ec0d8d): the program COMPILES and SEGFAULTS on
// the first call. GREEN with the fix: four "True".
BEZEL_TEST(bound_method_ref_type_param_value_builtin_10644,
           method_reference_over_a_type_parameter_bound_to_the_temporal_value_builtins_equals_runs_spec_27_6) {
    const std::string source = equatableProgram(
        "    Console.WriteLine(D<DateTime>(new DateTime(2024, 3, 15), new DateTime(2024, 3, 15)));\n"
        "    Console.WriteLine(D<TimeSpan>(TimeSpan.Zero, TimeSpan.Zero));\n"
        "    Console.WriteLine(D<DateOnly>(new DateOnly(2024, 3, 15), new DateOnly(2024, 3, 15)));\n"
        "    Console.WriteLine(D<TimeOnly>(new TimeOnly(12, 30), new TimeOnly(12, 30)));\n");
    expectRan(runAot(source), 0, "True\nTrue\nTrue\nTrue\n");
}

// ---- ROW 5: the same shape, 200 iterations, under the sanitizer -------------
//
// The thunk mints a §8.6 box per call (the value-builtin's boxed view, the
// object the §13 dispatch runs on) and releases it when the call returns
// (§28.3 / §28.9). 200 iterations × (one `CompareTo` reference + one `Equals`
// reference) must leave nothing behind, and the capture — a by-COPY capture
// of the value's bytes — must own nothing either.
//
// The total is 200 × (-11 + 0 + 1 + 1) = -1800.
//
// RED on the base (r30-c1 @ f30ec0d8d): the program SEGFAULTS on the first
// call, so it never reaches the total. GREEN with the fix: "-1800", ASan
// clean, LSan clean (0 allocations / 0 bytes).
BEZEL_TEST(bound_method_ref_type_param_value_builtin_10644,
           method_reference_over_a_type_parameter_bound_to_a_value_builtin_looped_is_leak_free_spec_27_6_28_9) {
    const std::string source =
        "module M;\n"
        "public class Prog\n"
        "  static method C<T>(e: T, o: T): int where T: IComparable<T>\n"
        "    var f: (T) -> int := e.CompareTo;\n"
        "    return f(o) * 10 + e.CompareTo(o);\n"
        "  end C;\n"
        "  static method E<T>(e: T, o: T): bool where T: IEquatable<T>\n"
        "    var f: (T) -> bool := e.Equals;\n"
        "    return f(o);\n"
        "  end E;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      total := total + C<DateTime>(new DateTime(2024, 3, 15), new DateTime(2024, 3, 16));\n"
        "      total := total + C<Guid>(Guid.Empty, Guid.Empty);\n"
        "      if E<DateTime>(new DateTime(2024, 3, 15), new DateTime(2024, 3, 15)) then total := total + 1; end;\n"
        "      if E<Guid>(Guid.Empty, Guid.Empty) then total := total + 1; end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Prog;\n";
    expectClean(runAotChecked(source), 0, "-1800\n");
}

// ---- ROW 6: stored in a local, PASSED, RETURNED ------------------------------
//
// §27.6 (v0.361): the reference is a VALUE — it is stored in a local, handed
// to another method and returned from one — and the capture it holds must
// survive every one of those handovers (the capture is the receiver's BYTES,
// §27.6's by-copy capture, so it outlives the frame that formed it).
//
// RED on the base (r30-c1 @ f30ec0d8d): the program COMPILES and SEGFAULTS
// (the same thunk, the same pointer load). GREEN with the fix: "0" then "0".
BEZEL_TEST(bound_method_ref_type_param_value_builtin_10644,
           method_reference_over_a_type_parameter_bound_to_a_value_builtin_survives_a_local_a_pass_and_a_return_spec_27_6) {
    const std::string source =
        "module M;\n"
        "public class Prog\n"
        "  static method Make<T>(e: T): (T) -> int where T: IComparable<T>\n"
        "    return e.CompareTo;\n"
        "  end Make;\n"
        "  static method Use<T>(f: (T) -> int, o: T): int where T: IComparable<T>\n"
        "    return f(o);\n"
        "  end Use;\n"
        "  public static method Main()\n"
        "    var f: (Guid) -> int := Make<Guid>(Guid.Empty);\n"
        "    Console.WriteLine(f(Guid.Empty));\n"
        "    Console.WriteLine(Use<Guid>(Make<Guid>(Guid.Empty), Guid.Empty));\n"
        "  end Main;\n"
        "end Prog;\n";
    expectRan(runAot(source), 0, "0\n0\n");
}
