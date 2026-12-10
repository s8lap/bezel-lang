// Sema — §14.5 phase 1 / §14.2 row *(none)* / #8703: a NULLABLE argument at
// a BARE `v: T` formal is ACCEPTED, because §14.5 phase 1 binds `T` to the
// argument's static type and §14.2's unconstrained row admits any type.
//
// THE RULE.
//
// §14.5 (v0.361), *Inputs and phases*, phase 1: "a parameter type that is a
// bare type parameter X binds X to the argument's static type". The argument
// `x` here has static type `int?`, so the binding is `T := int?` — the
// binding CARRIES the nullability, because §7.1 makes nullability part of a
// type's identity.
//
// §14.2 (v0.361), the `where`-clause table, row *(none)*: "Any type, nullable
// or not. T is treated conservatively as possibly nullable." An
// UNCONSTRAINED type parameter therefore admits `int?`.
//
// §7.10 (v0.361), *Generics and nullability*: "Inside an unconstrained
// generic body, `T` is treated conservatively as possibly nullable." That is
// the conservative reading — a bare `T` may be either, so a nullable argument
// is not a mismatch.
//
// THE DEFECT (#8703, MEASURED on the base `r30-c1` @ 3733d7373).
// `ExprTC::checkAssignable` (src/sema/ExprTypecheck.cpp) ends with the PURE
// nullability drop:
//
//     if (from->nullable && !to->nullable) { reportNullable(); return; }
//
// The `to` side there is the SUBSTITUTED parameter type — but a BARE callee
// type parameter is deliberately NOT substituted (the §14.5 phase-1 rule
// makes the ARGUMENT the target in that position, so `checkAssignable` is
// asked to compare the argument against the still-free `T`). The bare `T` is
// spelled NON-nullable, so the drop fired on the very nullability the
// binding had just taken over.
//
// MEASURED on the base:
//
//     Util.Map(x, 1)     rejected with
//       "the argument `v` to call to `Map` is nullable but the target type
//        is non-nullable (§7)"
//
// — a §7 message for a §5.1 position that does not exist. The call's own
// inference had already succeeded (`T := int?`).
//
// THE FIX. The pure nullability drop does not fire when the target is a
// still-free CALLEE type parameter — an inference slot, not a conversion
// target. The `where T: notnull` spelling is NOT lost by this: §14.2's
// `notnull` row excludes a nullable type and is checked against the INFERRED
// type argument, so that call is still rejected, with the constraint's own
// diagnostic.
//
// ORACLE. The accept row asserts that the program COMPILES, RUNS, exits 0
// and prints the expected value — the issue's repro prints `k`. The 200×
// loop row is the leak/ASan boundary control: it exercises the call under the
// sanitizer and asserts 0 leaked allocations / 0 leaked bytes.
//
// Cite: spec §14.5 phase 1, §14.2 (row *(none)* and row *notnull*), §7.1,
// §7.10, v0.361.
//
// ── FIX-FORWARD 1 (the review's Finding 1) ─────────────────────────────────
// The rows above pin the ACCEPT side of the bare-`T` formal: an UNCONSTRAINED
// `T` admits a nullable argument (§14.2 row *(none)*). The rows below pin the
// other side, the one the review found missing: a free callee type parameter
// is an INFERENCE SLOT, so the §14.2 bound check runs on the INFERRED type
// argument — and §14.2 case 2 says "a nullable type argument does not satisfy
// an interface or class type bound". A nullable inferred `T` is therefore
// admitted ONLY where it satisfies every §14.2 bound; at a type bound it is
// refused, with the constraint's own diagnostic (the same one an EXPLICIT
// `F<Dog?>(d)` draws).
//
// Before the fix the exempting arm in `checkAssignable` skipped the §7
// nullability drop for ANY still-free callee type parameter, so the bound
// never reached the inferred type argument and the call compiled — and the
// callee, specialised at the non-nullable `Dog`, dereferenced the null it was
// handed (a SEGV, not a diagnostic).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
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

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
// LSan prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

// The issue's own repro, byte for byte (§14.5 phase 1's bare-`T` binding
// against a nullable argument; §14.2's unconstrained row admits any type).
//
// `loops` is 1 for the cheap row and 200 for the leak row.
std::string program(int loops) {
    return "module M; "
           "public class Util "
           "  public static method Map<T>(v: T, w: int): string "
           "    return \"k\"; "
           "  end Map; "
           "end Util; "
           "public class Program "
           "  public static method Main() "
           "    var x: int? := null; "
           "    for var i in 0..<" +
           std::to_string(loops) +
           " do "
           "      Console.WriteLine(Util.Map(x, 1)); "
           "    end for; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ── THE ISSUE'S REPRO ───────────────────────────────────────────────────────
// §14.5 phase 1: the bare `T` formal binds to the argument's static type
// (`T := int?`); §14.2 row *(none)*: an unconstrained type parameter admits
// any type, nullable or not.
//
// Pre-fix: rejected with "the argument `v` to call to `Map` is nullable but
// the target type is non-nullable (§7)".
// Post-fix: compiles, runs, prints `k`.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           issue_repro_nullable_argument_at_bare_t_formal_runs) {
    auto r = runAot(program(1));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "k\n");
}

// ── THE BOUNDARY CONTROL: 200× UNDER THE SANITIZER ──────────────────────────
// The nullable value is passed through the generic parameter 200 times under
// ASan/LSan: the row asserts 0 leaked allocations and 0 leaked bytes, and the
// exact stdout.
//
// This control is RED under a plausible wrong fix: a fix that ACCEPTS the
// call but leaves the callee's `T` bound to the NON-nullable `int` (so the
// nullable payload is written into a non-nullable slot) makes the program
// fail to compile or misbehave, so the row fails.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           nullable_argument_at_bare_t_is_leak_free_200x_control) {
    auto r = runAotChecked(program(200));
    didNotCrash(r, 0, [] {
        std::string expected;
        for (int i = 0; i < 200; ++i) expected += "k\n";
        return expected;
    }());
    assertNoLeak(r);
}

// ── FIX-FORWARD 1: THE BOUNDED CALLEE ────────────────────────────────────────
// The rows above pin the ACCEPT side of a bare `T` formal (an UNCONSTRAINED
// `T` admits a nullable argument — §14.2 row *(none)*). The rows below pin
// the side the review found missing: the §14.2 bound check runs on the
// INFERRED type argument as well, so a nullable inferred `T` is admitted only
// where it satisfies every §14.2 bound.
//
// §14.2 case 2 (v0.361): "a nullable type argument does not satisfy an
// interface or class type bound" — and a type bound "implies non-null T". The
// inferred type argument IS a type argument (§14.5 phase 1 binds it to the
// argument's static type), so the rule reaches it.
//
// Before the fix the exempting arm in `checkAssignable` skipped the §7
// nullability drop for ANY still-free callee type parameter, so these
// programs COMPILED — and the callee, specialised at the non-nullable `Dog`,
// dereferenced the null it was handed (a SEGV, not a diagnostic).

// The three bound kinds, each with its own diagnostic. The program is refused
// at COMPILE time, so it never runs: there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows — #10107's —
// assert the same way).
//
// `kind` is the bound's spelling and `argType` the argument's declared type;
// the expected diagnostic names the INFERRED type argument (§14.2's own
// wording), so the two are spelled by the caller.
std::string boundedProgram(const std::string& bound,
                            const std::string& argType) {
    return "module M; "
           "public interface IFoo "
           "  method Foo(): int; "
           "end IFoo; "
           "public class Dog: IFoo "
           "  public Name: string; "
           "  public constructor(n: string) Name := n; end constructor; "
           "  public method Foo(): int return 7; end Foo; "
           "end Dog; "
           "public class Animal "
           "  public Name: string; "
           "  public constructor(n: string) Name := n; end constructor; "
           "end Animal; "
           "public class H "
           "  public static method F<T>(v: T): int where T: " +
           bound +
           " "
           "    return 1; "
           "  end F; "
           "end H; "
           "public class Program "
           "  public static method Run(d: " +
           argType +
           ") "
           "    Console.WriteLine(H.F(d)); "
           "  end Run; "
           "  public static method Main() "
           "    Run(new Dog(\"d\")); "
           "    Run(null); "
           "  end Main; "
           "end Program;";
}

// ── Row 1: the INTERFACE bound (`where T: IFoo`) ─────────────────────────────
// MEASURED on the base: refused with "the argument `v` to call to `F` is
// nullable but the target type is non-nullable (§7)". On the review's tip:
// COMPILED. After the fix: refused, with §14.2's own diagnostic.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           interface_bound_refuses_an_un_narrowed_nullable_argument) {
    auto r = runAot(boundedProgram("IFoo", "Dog?"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Dog?` does not satisfy the constraint `where T: "
           "IFoo` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ── Row 2: the CLASS-SUBTYPE bound (`where T: Animal`) ───────────────────────
// The class bound of §14.2's table, read as a type bound: a nullable type
// argument satisfies no class type bound either.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           class_subtype_bound_refuses_an_un_narrowed_nullable_argument) {
    auto r = runAot(boundedProgram("Animal", "Animal?"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Animal?` does not satisfy the constraint `where T: "
           "Animal` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ── Row 3: the `IComparable<T>` bound ───────────────────────────────────────
// The stdlib's own comparable bound — the shape #10449's report names.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           icomparable_bound_refuses_an_un_narrowed_nullable_argument) {
    auto r = runAot(
        "module M; "
        "public class H "
        "  public static method Cmp<T>(v: T): int where T: IComparable<T> "
        "    return 1; "
        "  end Cmp; "
        "end H; "
        "public class Program "
        "  public static method Run(n: int?) "
        "    Console.WriteLine(H.Cmp(n)); "
        "  end Run; "
        "  public static method Main() "
        "    Run(3); "
        "    Run(null); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `int?` does not satisfy the constraint `where T: "
           "IComparable<T>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ── Row 4: the CRASH shape — the null never reaches the callee ──────────────
// The callee dereferences the argument (`v.Foo()`), so a null handed to it
// faults: on the review's tip the program COMPILED and the run SEGV'd in the
// callee (specialised at the non-nullable `Dog`). The row is the boundary:
// the program is refused at COMPILE time, so the loop never runs and no null
// is ever dereferenced.
//
// The 200× loop is the shape that made the review's tip crash: the SEGV came
// from the SECOND call (`Run(null)`), so the loop is what turns "a null is
// passed" into "the callee faults".
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           a_null_argument_never_reaches_a_bounded_callee) {
    auto r = runAotChecked(
        "module M; "
        "public interface IFoo "
        "  method Foo(): int; "
        "end IFoo; "
        "public class Dog: IFoo "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "  public method Foo(): int return 7; end Foo; "
        "end Dog; "
        "public class H "
        "  public static method S<T>(v: T): int where T: IFoo "
        "    return v.Foo(); "
        "  end S; "
        "end H; "
        "public class Program "
        "  public static method Run(d: Dog?) "
        "    for var i in 0..<200 do "
        "      Console.WriteLine(H.S(d)); "
        "    end for; "
        "  end Run; "
        "  public static method Main() "
        "    Run(new Dog(\"d\")); "
        "    Run(null); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Dog?` does not satisfy the constraint `where T: "
           "IFoo` (\xC2\xA7" "14.2)"));
    // No sanitizer report: the program never ran, so nothing was executed.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ── Row 5: THE CONTROL — a NARROWED read still reaches the callee ───────────
// §22.6: "a read of a binding §7.4 has narrowed non-null is of its
// non-nullable type" — so a narrowed `d` binds a NON-nullable type argument,
// which satisfies the type bound. The row pins that admission: the program
// COMPILES, RUNS and prints the callee's value.
//
// This control is RED under a plausible wrong fix: one that refuses every
// inferred nullable at a type bound (reading the substitution's carried
// nullability, and not the §7.4 facts) refuses this program too.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           a_narrowed_read_at_a_bounded_callee_is_still_admitted) {
    auto r = runAot(
        "module M; "
        "public interface IFoo "
        "  method Foo(): int; "
        "end IFoo; "
        "public class Dog: IFoo "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "  public method Foo(): int return 7; end Foo; "
        "end Dog; "
        "public class H "
        "  public static method F<T>(v: T): int where T: IFoo "
        "    return 1; "
        "  end F; "
        "end H; "
        "public class Program "
        "  public static method Run(d: Dog?) "
        "    if d <> null then "
        "      Console.WriteLine(H.F(d)); "
        "    end if; "
        "  end Run; "
        "  public static method Main() "
        "    Run(new Dog(\"d\")); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}
