// fix #8534 (§14.5 phase 1, §26.5 rule 1, v0.361): a USER class that DECLARES
// a BUILTIN generic interface (`class MySeq: IEnumerable<int>`) at an
// `IEnumerable<T>` parameter must bind `T`.
//
// THE SPEC.
//
//   * §14.5 *Type-argument inference for generic methods*, phase 1
//     *Argument-driven unification* (v0.361): "a constructed parameter type
//     `G<P1, …, Pn>` unifies component-wise and **invariantly** against an
//     argument of the same generic type, or against **the unique
//     instantiation of `G` that the argument's type implements or extends**
//     (an `Array<int>` argument against `xs: IEnumerable<T>` binds `T` to
//     `int`); an argument whose type reaches no instantiation of `G` makes
//     the candidate inapplicable, and so does one whose type reaches **more
//     than one** (a type implementing both `I<int>` and `I<string>`, against
//     `p: I<X>`) — a non-unique instantiation is never resolved by choice".
//   * §26.5 rule 1 (v0.355): a class conforms to an interface it DECLARES in
//     its own base list — the conformance a user's base list states.
//   * §12 (v0.361): "circular inheritance" — a base-type chain that RE-ENTERS
//     a type is ill-formed, and the compiler reports it.
//
// THE DEFECT. §14.5 phase 1's unifier (`ExprTC::unifyArgSubst`,
// src/sema/ExprTypecheck_Calls.cpp) resolves the parameter's head `G` and
// then asks "which instantiation of `G` does the ARGUMENT's type reach?".
// For a USER-declared `G` it walks the argument's ancestor graph
// (`collectAncestorInstantiationsOf`); for a BUILTIN `G` (`IEnumerable` has no
// TypeSymbol) it consults the §26.5 builtin-hierarchy table
// (`collectBuiltinAncestorInstantiationsOf`), and that table REFUSES a
// user-declared class outright — it models the BUILTIN collection hierarchy,
// not a user's own base list. So a user class that DECLARES `IEnumerable<int>`
// reached NO instantiation of `IEnumerable`, `T` was never bound, and the
// call was refused with §14.5's phase-3 diagnostic:
//
//   "cannot infer the type argument `T` of `First`'s call — it is mentioned
//    only inside a parameter whose declared type did not unify with that
//    argument's actual type …"
//
// while `First<int>(s)` — the SAME call with the type argument WRITTEN —
// compiled. That is the asymmetry the issue names.
//
// THE FIX (src/sema/ExprTypecheck_Calls.cpp, `unifyArgSubst`'s
// constructed-generic-type branch; src/sema/ExprTypecheck.cpp,
// `collectUserBuiltinInstantiationsOf`): when `G` is a BUILTIN head and the
// argument is a USER class, the phase-1 walk now also reads the USER's
// declared base list — the same walk §5.1's reference conversion has always
// performed for a user type reaching a builtin head
// (`userTypeBuiltinInstantiationConverts`), so the inference and the
// assignability check cannot disagree about which instantiations a user type
// reaches.
//
// The "unique" of §14.5 is preserved: the walk collects EVERY distinct
// instantiation reached and binds only when there is exactly ONE, so a class
// declaring both `IEnumerable<int>` and `IEnumerable<string>` still reaches
// two and stays an inference failure ("a non-unique instantiation is never
// resolved by choice"). The MUST-STAY-GREEN controls — `Array<int>`,
// `Range<int>`, a user class implementing a USER generic interface — and the
// MUST-STAY-REJECTED control (two instantiations) are in the lane's
// `corpus-candidates/`, not here: they are decided by a spec sentence, and a
// base-green row pins nothing.
//
// ORACLE. The checked AOT path (`runAotChecked`): the real AOT front-end +
// LLVM backend + native execution, with the per-program AddressSanitizer /
// LeakSanitizer net. The plain `runAot` path runs every sanitized program
// with `detect_leaks=0`, so a leak assertion on a plain run would be
// vacuous — the checked oracle is the one that nets the 200 iterations'
// allocations. The row is run plain and under
// `BEZEL_AOT_FORCE_SANITIZE=address`.
//
// FAIL-WITHOUT / PASS-WITH: measured mechanically — the src/ change reverted
// (`git checkout <base> -- <the fix's own files>`), the test binary rebuilt,
// and the rows re-run with `--no-results-cache`: RED on the base (the program
// is REJECTED, so it never runs and prints nothing), GREEN with the fix (the
// program compiles, runs, and prints `2000`).

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"        // runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// THE ISSUE'S REPRO, looped 200× so the leak net has something to see.
//
// The issue's program is `First(s)` on a `MySeq` (a user class declaring
// `IEnumerable<int>`) with `T` INFERRED, printing the inferred `T`'s value.
// The sequence is NOT EMPTY: the enumerator yields three values (`7`, `14`,
// `21` — `n * 7` for `n` = 1, 2, 3), so the row pins the VALUES the inferred
// call yields and not merely that `T` was bound: `First(s)` must yield the
// FIRST of them (`7`) and `Sum(s)` must COUNT them (`3`). The loop repeats
// the whole allocation cycle 200 times (a `MySeq` per iteration, and two
// `IntEnum` enumerators minted by the for-in inside `First` and `Sum`), so an
// undischarged enumerator or an undisposed sequence would show up as a
// hundred-odd leaked allocations rather than as noise under LSan.
//
// The SUM is printed, so the observable is ONE value rather than six hundred
// lines — and it is the INFERRED `T` that is summed: at `T = int` the sum
// is `2000` (`200 × (7 + 3)`); a `T` the inference bound to anything else
// would not compile against `total := total + v` at all.
std::string issueRepro() {
    return "module P;\n"
           "public class Program\n"
           "  public class IntEnum: IEnumerator<int>\n"
           "    private n: int := 0;\n"
           "    public method MoveNext(): bool\n"
           "      n := n + 1;\n"
           "      return n <= 3;\n"
           "    end MoveNext;\n"
           "    public property Current: int get => n * 7; end Current;\n"
           "  end IntEnum;\n"
           "  public class MySeq: IEnumerable<int>\n"
           "    public method GetEnumerator(): IEnumerator<int> "
           "return new IntEnum(); end GetEnumerator;\n"
           "  end MySeq;\n"
           "  private static method First<T>(xs: IEnumerable<T>): T\n"
           "    for var x in xs do\n"
           "      return x;\n"
           "    end;\n"
           "    return default(T);\n"
           "  end First;\n"
           "  private static method Sum<T>(xs: IEnumerable<T>): int\n"
           "    var t := 0;\n"
           "    for var x in xs do\n"
           "      t := t + 1;\n"
           "    end;\n"
           "    return t;\n"
           "  end Sum;\n"
           "  public static method Main()\n"
           "    var total := 0;\n"
           "    for var i in 0..<200 do\n"
           "      using var s: MySeq := new MySeq();\n"
           "      total := total + First(s);\n"
           "      total := total + Sum(s);\n"
           "    end for;\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

// THE CIRCULAR-INHERITANCE SHAPE (§12): a generic declaration whose base
// RE-ENTERS the same declaration at a GROWING argument.
//
// `interface IA<T>: IA<Array<T>>` has NO finite ancestor closure — every
// level of the chain is a DISTINCT instantiation (`IA<int>`,
// `IA<Array<int>>`, `IA<Array<Array<int>>>`, …), so the walk's structural
// dedup never matches and each dedup comparison costs the type's NESTING
// DEPTH. The chain is ILL-FORMED (§12: "circular inheritance detected at
// `IA` — base-type chain re-enters this type"), and the compiler reports it
// and exits 1.
//
// The call is the ISSUE'S OWN shape — `First(s)` with `T` INFERRED against
// `xs: IEnumerable<T>` — so this program exercises the §14.5 phase-1 walk
// the #8534 fix routes a user class into. Before the fix-forward the walk
// never returned and the compiler HUNG (MEASURED: >900 s, killed); the
// harness's COMPILE deadline (aotCompileTimeoutSec, 120 s by default) turns
// that hang into a TIMEOUT diagnostic — and a timeout is NOT a rejection, so
// the row below FAILS on it instead of hanging the suite.
std::string growingBaseChainRepro() {
    return "module P;\n"
           "public class Program\n"
           "  public interface IA<T>: IA<Array<T>>, IEnumerable<T>\n"
           "  end IA;\n"
           "  public class Impl: IA<int>\n"
           "  end Impl;\n"
           "  private static method First<T>(xs: IEnumerable<T>): T\n"
           "    for var x in xs do\n"
           "      return x;\n"
           "    end;\n"
           "    return default(T);\n"
           "  end First;\n"
           "  public static method Main()\n"
           "    using var s: Impl := new Impl();\n"
           "    Console.WriteLine(First(s));\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// §14.5 phase 1 / §26.5 rule 1 (v0.361): a USER class that DECLARES a
// BUILTIN generic interface binds `T` at an `IEnumerable<T>` parameter.
//
// PRE-FIX the program is REJECTED — §14.5's phase-3 diagnostic ("cannot infer
// the type argument `T`"), so it never runs and prints nothing. POST-FIX it
// compiles, runs, and prints `2000` (the inferred `T` is `int`; the sequence
// yields `7` and is `3` long, over 200 iterations).
BEZEL_TEST(sema_user_class_builtin_generic_interface_inference_8534,
           t1_issue_repro_user_class_declaring_ienumerable_binds_t_spec_14_5) {
    auto r = runAotChecked(issueRepro());
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    if (r.ran) {
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, std::string("2000\n"));
    }
    // The ASan leg: no generated-code memory error (use-after-free /
    // out-of-bounds) may have fired.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// §12 / §14.5 phase 1 (v0.361): the §14.5 phase-1 walk over a user
// ancestor graph TERMINATES on an ill-formed GROWING base chain, and the
// §12 circular-inheritance diagnostic is the verdict.
//
// PRE-FIX (0d57451be) the compiler HUNG on this program (>900 s, killed) —
// the walk followed the growing chain forever. The harness's COMPILE
// deadline (aotCompileTimeoutSec, 120 s by default) turns that hang into a
// TIMEOUT diagnostic, and `failedAtCompileTimeWithRealLocation` excludes a
// timeout (it is not a rejection), so this row is RED on the unfixed tip
// rather than wedging the suite.
BEZEL_TEST(sema_user_class_builtin_generic_interface_inference_8534,
           t2_growing_base_chain_is_refused_not_hung_spec_12) {
    auto r = runAot(growingBaseChainRepro());
    // The compiler REJECTED the program — it did not crash, did not time out,
    // and did not run it.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "did not finish within"));
    // ... and the rejection is §12's circular-inheritance diagnostic.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "circular inheritance"));
}
