// Sema — #10064 / §14.2 *Interface conformance* + §22.6 *Overloading*
// (v0.361). Follow-up of #10039.
//
// THE DEFECT. #10039 made the §22.6 candidate set the UNION of every bound's
// same-name members, but each member kept its OWN declaring interface's type
// parameter: with
//
//     public interface IA<T>  method Get(v: T): int;  end IA;
//     public interface IB<U>  method Get(v: U): int;  end IB;
//     static method D<E>(e: E): string where E: IA<int>, IB<string>
//       return e.Get("abc").ToString();        // REFUSED
//     end D;
//
// the member contributed by the SECOND bound `IB<string>` was never
// applicable (the §22.6 merge compared the two members' UNSUBSTITUTED
// formals, `T` against `U`, and judged them one overload, dropping the second
// bound's), so the call was refused with "the argument `v` to call to `Get`
// has a type that is not implicitly convertible to the target type (§5.1)".
//
// THE RULE. §14.2 (v0.361): "Inside the generic body, T's surface includes
// IFoo's members, regardless of which conformance category T belongs to" —
// for EVERY bound, with THAT bound's own type arguments (`IB<string>.Get` is
// `Get(v: string): string`). §22.6 then runs ordinary resolution over the
// substituted signatures ("Applicability over the (substituted) signatures",
// then "Exact-match ranking"). Two members are the same overload (§22.6
// identity) when their SUBSTITUTED parameter lists are the same, so two
// interfaces that both spell the parameter `T` are not one member at
// `IA<int>, IB<string>`.
//
// The result types here do not mention the interface's parameter: the call
// RESULT through a bare type-parameter receiver keeps the declaring
// interface's own parameter on every bound (a separate defect, #10097), so
// the rows pin the applicability / identity half this issue names.
//
// ORACLE. `runAot`. Every row asserts EXACT stdout, the exit code and no
// leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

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
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}


// Two generic interfaces whose type parameters have the given names, and the
// class that implements both at int / string. The result is `int` on both, so
// the call's result type does not depend on the receiver substitution.
std::string bounds(const std::string& pa, const std::string& pb) {
    return "public interface IA<" + pa + ">  method Get(v: " + pa +
           "): int;  end IA; "
           "public interface IB<" + pb + ">  method Get(v: " + pb +
           "): int;  end IB; "
           "public class Impl: IA<int>, IB<string> "
           "  public constructor() end constructor; "
           "  public method Get(v: int): int return v + 1; end Get; "
           "  public method Get(v: string): int return v.Length; end Get; "
           "end Impl; ";
}

// The program: `D<E>` over the given `where` clause, a body, and a `Main`
// that runs it 200 times and prints the LAST result.
std::string program(const std::string& pa, const std::string& pb,
                    const std::string& where, const std::string& body) {
    return "module M10064; " + bounds(pa, pb) +
           "public class Prog "
           "  static method D<E>(e: E): string " + where + " " + body +
           "  end D; "
           "  public static method Main() "
           "    var last: string := \"\"; "
           "    for var i in 0..<200 do "
           "      using var a := new Impl(); "
           "      last := D<Impl>(a); "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Prog;";
}

}  // namespace

// THE ISSUE'S OWN REPRO. `IB<string>.Get` is `Get(v: string): int` on E's
// surface, so `e.Get("abc")` reaches it.
//
// MEASURED pre-fix (r30-c1): REJECTED — §5.1 argument diagnostic.
BEZEL_TEST(constraint_second_generic_bound_10064, second_bound_member_is_substituted_at_its_own_bound_spec_14_2) {
    JitResult r = runAot(program(
        "T", "U", "where E: IA<int>, IB<string>",
        "return e.Get(\"abc\").ToString();"));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// The issue's reversed order: the FIRST bound is the string one, so the int
// call reaches the SECOND bound's member.
//
// MEASURED pre-fix (r30-c1): REJECTED — §5.1 argument diagnostic.
BEZEL_TEST(constraint_second_generic_bound_10064, reversed_bound_order_reaches_the_int_member_spec_14_2) {
    JitResult r = runAot(program(
        "T", "U", "where E: IB<string>, IA<int>",
        "return e.Get(41).ToString();"));
    didNotCrash(r, 0, "42\n");
    assertNoLeak(r);
}

// Both interfaces spell the type parameter `T`: the same-name member on BOTH
// bounds has different type arguments, and each call resolves to ITS bound.
// The §22.6 identity compares the SUBSTITUTED parameter lists (`int` against
// `string`), so the two members are two overloads, not one.
//
// MEASURED pre-fix (r30-c1): REJECTED — the unsubstituted `Get(v: T)` of both
// bounds compare equal, so the second is merged away and `Get("x")` is refused.
BEZEL_TEST(constraint_second_generic_bound_10064, same_parameter_spelling_in_both_bounds_stays_two_overloads_spec_22_6) {
    JitResult r = runAot(program(
        "T", "T", "where E: IA<int>, IB<string>",
        "return e.Get(\"abc\").ToString() + e.Get(1).ToString();"));
    didNotCrash(r, 0, "32\n");
    assertNoLeak(r);
}

// The `?.` spelling of the same call (§7.5 rule 2: "`x?.M` resolves `M` as
// `x.M` does") reaches the second bound's member as well.
//
// MEASURED pre-fix (r30-c1): REJECTED — §5.1 argument diagnostic.
BEZEL_TEST(constraint_second_generic_bound_10064, nullcond_spelling_reaches_the_second_bounds_member_spec_14_2) {
    JitResult r = runAot(program(
        "T", "U", "where E: IA<int>, IB<string>",
        "return (e?.Get(\"abc\") ?? 0).ToString();"));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}
