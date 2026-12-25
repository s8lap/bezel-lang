// Regression tests for #10431 — the `?.` spelling of a §27.6 method
// REFERENCE over a receiver whose type is a BARE TYPE PARAMETER (`where T:
// IA`) did not lower at all: the local's slot was left at the zero value (a
// NULL function value) and the call through it SEGFAULTED.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 012af5805).
//
// The `?.` member-access in VALUE position is a DISTINCT AST node
// (`ast::NullCondMemberExpr`), so the `.` spelling's method-reference
// formation (CG60 / `makeMethodThunk`) never ran for it: the `?.` arm has
// its own formation (LlvmBackend_Exprs.cpp's `ncmref` arm), and its
// receiver gate admitted only a receiver whose STATIC type is a Named type
// WITH a declaration —
//
//   ncMrefRecvTy->kind == sema::TypeRef::Kind::Named && ncMrefRecvTy->declaration
//
// A bare type parameter `T` has NO declaration (it is a Named TypeRef with
// an empty `declaration`), so the arm DECLINED, returned null, and
// `lowerLocalDecl`'s #2434 fallback left the local's slot at the zero value
// — a NULL function value. The program then called through it: SIGSEGV.
//
//   issue10431.bzl:13:28: warning: internal: lowerLocalDecl's initializer
//   expression failed to lower to a value for this local's slot (degraded to
//   a zero-initialized value) — #2434
//   ==429764==ERROR: AddressSanitizer: SEGV on unknown address
//   0x000000000008 ... in Prog$D$spec$Impl
//
// THE FIX (§7.5 / §14.1 / §14.2 / §26.5 / §27.6, v0.361). §14.2: "Inside
// the generic body, T's surface includes IFoo's members, regardless of which
// conformance category T belongs to; the body cannot tell whether T was
// satisfied by a class, a record, an enum, an interface, a primitive, or
// another type parameter, and does not need to." — so the body's own
// receiver type (the bare `T`) and the INSTANTIATION's (the substitution)
// are two different types, and the LOWERING reads the second one wherever
// the receiver's shape decides it (§14.1). The `?.` arm read the body's own
// type, which has no declaration, and declined; the `.` spelling reads the
// concrete type and lowers. §7.5 / §26.5: the `?.` spelling resolves the
// member as the `.` spelling does — and they now read the SAME
// concrete type through the ONE shared gate
// (`nullCondMethodRefReceiverOk`, LlvmBackend_NullCondMRef.hpp) the `?.`
// producer admission reads too.
//
// ORACLE: the strict AOT path. ROW 1 is the issue's own repro on `runAot`
// (the program's output and exit value). ROW 2 is the same shape looped 200
// times on `runAotChecked` — the checked AOT oracle the neighbouring §27.6
// rows use (#9505 / #9442 / #9492) — with the AddressSanitizer pass over
// the GENERATED module and LeakSanitizer at exit, so a row that runs the
// sanitizer leg asserts the program's own output and exit value as well as
// the leak count. ROW 2 LOOPS so a per-capture leak cannot hide under the
// sanitizer's noise. ROW 3 is the NULLABLE receiver — the §7.5 null arm —
// on `runAot`.
//
// The other shapes of the fix (the interface type argument, the record type
// argument, the concrete non-nullable record receiver) are in the lane's
// probe directory under `corpus-candidates/`, not here.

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the exact expected output.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's refcount over-release
// check fired. `runAotChecked` reports an abort and any sanitizer report as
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

// The issue's program, as a string. `D` is spelled with the loop count as a
// parameter so ROW 1 and ROW 2 share one program shape.
//
// fix #9646 (§7.5, v0.377) — the TARGET TYPE is NULLABLE, and the reason is
// §7.5's own sentence: "The result type is always nullable." The `?.`
// spelling's reference is null for a null receiver (§7.5's Evaluation), so
// its type is the nullable function type; the conformance corpus case
// `s7_5_0007` decides the same shape for a PROPERTY read ("the result of a
// null-conditional Count is nullable and does not convert to int" — "a
// non-nullable int binding of `b?.Count` is a compile error"). Before
// #9646 the `?.` node carried NO type at all and the #9614 synthesis minted
// a NON-nullable one, so this program bound the reference to a non-nullable
// slot — a slot the value cannot be in. The program keeps its shape (the
// reference is formed, the call runs, the output is 42) and takes the
// nullable slot §7.5 gives it; the null-forgiving `!` (§7.8) is the
// narrowing that reaches the call.
std::string issueProgram(const char* body) {
    return std::string(
        "module M;\n"
        "public interface IA\n"
        "  method Get(n: int): int;\n"
        "end IA;\n"
        "public class Impl: IA\n"
        "  public constructor() end constructor;\n"
        "  public method Get(n: int): int\n"
        "    return n + 1;\n"
        "  end Get;\n"
        "end Impl;\n"
        "public class Prog\n"
        "  static method D<T>(e: T): int where T: IA\n"
        "    var f: ((int) -> int)? := e?.Get;\n"
        "    return f!(41);\n"
        "  end D;\n"
        "  public static method Main()\n") + body +
           "  end Main;\n"
           "end Prog;\n";
}

// The NULLABLE receiver — the §7.5 null arm. The receiver is a bare type
// parameter with a `?` (`T?`), so the `?.` reference over it is null for a
// null receiver and the bound reference otherwise (§7.5: "`x?.M` returns
// null if `x` is null; otherwise it performs the access"). The `??` join
// (§7.7) selects the right operand for the null receiver, so the program's
// own output shows WHICH delegate was formed.
std::string nullableProgram(const char* body) {
    return std::string(
        "module M;\n"
        "public interface IA\n"
        "  method Get(n: int): int;\n"
        "end IA;\n"
        "public class Impl: IA\n"
        "  public constructor() end constructor;\n"
        "  public method Get(n: int): int\n"
        "    return n + 1;\n"
        "  end Get;\n"
        "end Impl;\n"
        "public class Prog\n"
        "  static method D<T>(e: T?): string where T: IA\n"
        "    var f: ((int) -> int)? := e?.Get;\n"
        "    var g := f ?? lambda(x: int) => 0;\n"
        "    return g(41).ToString();\n"
        "  end D;\n"
        "  public static method Main()\n") + body +
           "  end Main;\n"
           "end Prog;\n";
}

}  // namespace

// ---- ROW 1: the issue's own repro ------------------------------------------
//
// §27.6 (v0.361): the reference over the bare type parameter forms the
// bound §27.6 reference — "the member resolved on the value exactly as the
// call `v.Scaled()` is" — and the program prints `42`.
//
// RED on the base (r30-c1 @ 012af5805): the program COMPILES and
// SEGFAULTS — the local's slot holds the #2434 zero value (a NULL function
// value) and the call through it faults ("AddressSanitizer: SEGV on
// unknown address 0x000000000008 ... in Prog$D$spec$Impl").
BEZEL_TEST(null_cond_method_ref_type_param_10431,
           null_conditional_method_reference_over_a_type_parameter_forms_the_delegate_spec_7_5_27_6) {
    const std::string source = issueProgram(
        "    using var a := new Impl();\n"
        "    Console.WriteLine(D<Impl>(a).ToString());\n");
    expectRan(runAot(source), 0, "42\n");
}

// ---- ROW 2: the same shape, 200 iterations ---------------------------------
//
// The §27.6 capture of the receiver must leave nothing behind: 200 captures
// of 200 receiver instances must be leak-free and must print the same value
// every time (200 × 42 = 8400).
//
// RED on the base (r30-c1 @ 012af5805): the program SEGFAULTS on the first
// iteration, so it never reaches the total. GREEN with the fix: "8400",
// LSan clean, no AddressSanitizer report.
BEZEL_TEST(null_cond_method_ref_type_param_10431,
           null_conditional_method_reference_over_a_type_parameter_looped_is_leak_free_spec_7_5_27_6_28_9) {
    const std::string source = issueProgram(
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var a := new Impl();\n"
        "      total := total + D<Impl>(a);\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n");
    expectClean(runAotChecked(source), 0, "8400\n");
}

// ---- ROW 3: the NULLABLE receiver — the §7.5 null arm ----------------------
//
// §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it performs
// the access." The non-null receiver yields the bound §27.6 reference (the
// program prints "42"), and the NULL receiver yields a NULL delegate — the
// `??` join (§7.7) then selects its right operand, and the program prints
// "0".
//
// RED on the base (r30-c1 @ 012af5805): the program SEGFAULTS — the local's
// slot holds the #2434 zero value (a NULL function value) and the call
// through it faults.
BEZEL_TEST(null_cond_method_ref_type_param_10431,
           null_conditional_method_reference_over_a_nullable_type_parameter_yields_null_for_a_null_receiver_spec_7_5_7_7) {
    const std::string source = nullableProgram(
        "    using var a := new Impl();\n"
        "    Console.WriteLine(D<Impl>(a));\n"
        "    Console.WriteLine(D<Impl>(null));\n");
    expectRan(runAot(source), 0, "42\n0\n");
}
