// Sema — #10039 / §14.2 *Interface conformance* + §22.6 *Overloading*
// (v0.361).
//
// THE DEFECT. A bare type parameter's member surface was ONE bound's members,
// not the UNION of every bound's: the §14.2 constraint walk
// (`ExprTC::resolveMemberAccess`'s, over `ExprTC::forEachConstraintBound`)
// stopped at the FIRST bound that declared the name, and the §22.6 candidate
// set was then that one bound's overloads. With
//
//     public interface IA  method Get(n: int): int;  end IA;
//     public interface IB  method Get(s: string): string;  end IB;
//     static method D<T>(e: T): string where T: IA, IB
//       return e.Get("x");        // REFUSED
//     end D;
//
// the call was ranked against `IA.Get(n: int)` alone and refused —
// "the argument `n` to call to `Get` has a type that is not implicitly
// convertible to the target type (§5.1)" — while `e.Get(1)` was admitted.
//
// THE RULE. §14.2 (v0.361), *Interface conformance*: "`where T: IFoo` admits
// exactly the substitutions for which T conforms to `IFoo` per the rule above.
// Inside the generic body, T's surface includes IFoo's members, regardless of
// which conformance category T belongs to" — for EVERY bound, so `where T: IA,
// IB` puts IA's members AND IB's members on T's surface. The candidate set is
// therefore the union of the bounds' overloads, and §22.6's ordinary
// resolution runs over it ("Applicability over the (substituted) signatures",
// then "Exact-match ranking over the applicable candidates"). §7.5 rule 2
// resolves `x?.M` as `x.M` does, so the `?.` spelling asks the same question
// and gets the same answer.
//
// THE AMBIGUITY. Two bounds that declare the SAME overload identity (§22.6:
// number, types, the `ref`/`out` modifiers, the member's own type-parameter
// count) but DISAGREE on the result type give the body a call it cannot
// settle: no substitution conforms to both (a type's one member cannot have
// two result types — §11.2's matching rule), and §22.6's ranking finds no
// candidate unambiguously better, so the call is ambiguous — "If no candidate
// is unambiguously better ... the call is ambiguous and is a compile error.
// The compiler reports the error and cites the candidate overloads". The
// pre-fix behaviour was first-bound-wins, which silently picked one result.
//
// THE VALUES. Every accepted row asserts the program's EXACT stdout, so a
// member that was admitted but not lowered (a degraded slot) fails the row,
// and the accepted rows run the call 200 times so the sanitizer leg has a
// leak signal.
//
// ORACLE. `runAot`. The reject row asserts the diagnostic by needle AND that
// it was a compile-time reject with a real location, so a crash or an
// unrelated compile error cannot pass. The accept rows assert EXACT stdout,
// the exit code, and no leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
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

// The issue's two interfaces, each declaring an OVERLOAD of the same name,
// and the class that implements both.
const char* kBounds =
    "public interface IA  method Get(n: int): int;  end IA; "
    "public interface IB  method Get(s: string): string;  end IB; "
    "public class Impl: IA, IB "
    "  public constructor() end constructor; "
    "  public method Get(n: int): int return n + 1; end Get; "
    "  public method Get(s: string): string return s + \"!\"; end Get; "
    "end Impl; ";

// The program: the generic method `D` over `where T: IA, IB` whose body
// makes the call, and a `Main` that runs it `loops` times and prints the
// LAST result. `loops` of 1 keeps the cheap rows cheap; the leak row uses 200.
std::string program(const std::string& body, int loops) {
    return std::string("module M10039; ") + kBounds +
           "public class Prog "
           "  static method D<T>(e: T): string where T: IA, IB " + body +
           "  end D; "
           "  public static method Main() "
           "    var last: string := \"\"; "
           "    for var i in 0..<" + std::to_string(loops) + " do "
           "      using var a := new Impl(); "
           "      last := D<Impl>(a); "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Prog;";
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// §14.2 (v0.361): "Inside the generic body, T's surface includes IFoo's
// members" — for EVERY bound, so `where T: IA, IB` gives `T` the members of
// BOTH, and `e.Get("x")` reaches `IB.Get(s: string): string`.
//
// MEASURED pre-fix (r30-c1): REJECTED — "the argument `n` to call to `Get`
// has a type that is not implicitly convertible to the target type (§5.1)" —
// the call was resolved against `IA.Get(n: int)` alone.
BEZEL_TEST(constraint_bound_overload_union_10039, dot_spelling_reaches_the_other_bounds_overload_spec_14_2) {
    JitResult r = runAot(program("return e.Get(\"x\");", 200));
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

// The `?.` spelling of the same call. §7.5 rule 2 (v0.359): "`x?.M` resolves
// `M` as `x.M` does" — so the `?.` spelling asks the SAME question and gets
// the SAME answer. The result is nullable (§7.5: "The result type is always
// nullable"), so the body coalesces it.
//
// MEASURED pre-fix (r30-c1): REJECTED with the same §5.1 argument
// diagnostic as the `.` spelling.
BEZEL_TEST(constraint_bound_overload_union_10039, nullcond_spelling_reaches_the_other_bounds_overload_spec_14_2) {
    JitResult r = runAot(program("return e?.Get(\"x\") ?? \"<null>\";", 1));
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

// The same call through a `where T: U` CHAIN: `T`'s bounds are `IA` and `U`,
// and `U`'s own bound is `IB`. §14.2's walk follows the chain ("T conforms to
// every interface that U's own constraints guarantee"), so `IB`'s overload is
// on `T`'s surface too.
//
// MEASURED pre-fix (r30-c1): REJECTED — the walk stopped at `IA`, the first
// bound that declared `Get`.
BEZEL_TEST(constraint_bound_overload_union_10039, bound_chain_reaches_the_other_bounds_overload_spec_14_2) {
    std::string src =
        "module M10039; " + std::string(kBounds) +
        "public class Prog "
        "  static method D<T, U>(e: T): string where T: IA, U where U: IB "
        "    return e.Get(\"x\"); "
        "  end D; "
        "  public static method Main() "
        "    using var a := new Impl(); "
        "    Console.WriteLine(D<Impl, IB>(a)); "
        "  end Main; "
        "end Prog;";
    JitResult r = runAot(src);
    didNotCrash(r, 0, "x!\n");
    assertNoLeak(r);
}

// A PROPERTY from one bound and an OVERLOADED METHOD from the two: `IA`
// declares the `Label` property and `Get(n: int): int`, `IB` declares
// `Get(s: string): string`. The body reads the property AND makes the
// overloaded call, so the union must keep the property reachable while the
// method call selects the other bound's overload.
//
// MEASURED pre-fix (r30-c1): REJECTED — "the argument `n` to call to `Get`
// has a type that is not implicitly convertible to the target type (§5.1)".
BEZEL_TEST(constraint_bound_overload_union_10039, property_and_method_from_different_bounds_spec_14_2) {
    std::string src =
        "module M10039; "
        "public interface IA "
        "  readonly property Label: string; "
        "  method Get(n: int): int; "
        "end IA; "
        "public interface IB  method Get(s: string): string;  end IB; "
        "public class Impl: IA, IB "
        "  public constructor() end constructor; "
        "  public property Label: string => \"L\"; "
        "  public method Get(n: int): int return n + 1; end Get; "
        "  public method Get(s: string): string return s + \"!\"; end Get; "
        "end Impl; "
        "public class Prog "
        "  static method D<T>(e: T): string where T: IA, IB "
        "    return e.Label + e.Get(\"x\"); "
        "  end D; "
        "  public static method Main() "
        "    using var a := new Impl(); "
        "    Console.WriteLine(D<Impl>(a)); "
        "  end Main; "
        "end Prog;";
    JitResult r = runAot(src);
    didNotCrash(r, 0, "Lx!\n");
    assertNoLeak(r);
}

// The TRUE AMBIGUITY: both bounds declare `Get(n: int)`, and they disagree on
// the RESULT (`int` against `string`). §14.2 puts both on `T`'s surface;
// §22.6's ranking finds no candidate unambiguously better (both are exact at
// the argument), so the call is ambiguous and is a compile error — "The
// compiler reports the error and cites the candidate overloads". No
// substitution conforms to both bounds (a type's one member cannot have two
// result types — §11.2), so the body is checked once against a surface it
// cannot settle.
//
// MEASURED pre-fix (r30-c1): ACCEPTED — first-bound-wins picked `IA.Get` and
// the call compiled, which is the defect this row pins.
BEZEL_TEST(constraint_bound_overload_union_10039, same_signature_in_two_bounds_is_ambiguous_spec_22_6) {
    std::string src =
        "module M10039; "
        "public interface IA  method Get(n: int): int;     end IA; "
        "public interface IB  method Get(n: int): string;  end IB; "
        "public class Prog "
        "  static method D<T>(e: T): string where T: IA, IB "
        "    return e.Get(1).ToString(); "
        "  end D; "
        "  public static method Main() "
        "    Console.WriteLine(\"unused\"); "
        "  end Main; "
        "end Prog;";
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "ambiguous call to `Get`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xc2\xa7""22.6"));
}
