// fix #10629 (§15.4 *Collection literals* / §22.6 *Implicit conversions and
// tie-breaking*, v0.362): a METHOD overload set called with a COLLECTION
// LITERAL picked a candidate whose parameter cannot admit the literal, and
// the call was then REJECTED by §15.4's own "cannot target" diagnostic —
// although §15.4 says the literal is well-typed at the OTHER candidate's
// parameter, and §22.6's applicability step should rule the non-admitting
// candidate OUT.
//
// THE DEFECT (MEASURED on r30-c1 @ 0170a3717, `build/bezelc`):
//
//   public class C
//     public method F(xs: Array<int>, k: int := 10): int
//       return xs.Count + k;
//     end F;
//     public method F(name: string): int
//       return name.Length;
//     end F;
//   end C;
//
//   c.F([5, 6])
//
//   base: "a collection literal `[...]` cannot target the type `string` —
//          §15.4 admits only a concrete collection target ..." (exit 1, no
//          program);
//   fix:  the program prints `12` (`xs.Count + k` = 2 + 10).
//
// THE SPEC. §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type: a type
// annotation, or the parameter type of a method call" — and at a method call
// the CANDIDATE SET is that context: each candidate's formal type is a
// candidate target type for the literal. §22.6's applicability step
// ("Applicability over the (substituted) signatures") therefore rules OUT the
// candidate whose formal is not a §15.4 target, and the candidate whose
// formal IS one is the call's method. §22.6's ranking then reports the
// ambiguity when TWO candidates admit the literal — it "never silently
// selects one" — the reading fix #10611 recorded for the CONSTRUCTOR path
// (whose ranking column is the same `gradeCollectionLiteralCell`).
//
// THE ROOT CAUSE. `ExprTC::resolveOverload` graded every argument from its
// RECORDED type, and a collection literal has none (§15.4), so the whole grid
// was `Undecidable` and no candidate was selected. The method path's
// `Undecidable` arm then ran its arity-based fallback, which adopts the
// EXACT-ARY candidate — here the `string` one, whose parameter cannot admit
// the literal at all — so the per-argument §15.4 check rejected the call.
//
// THE FIX. The method overload path passes `gradeCollectionArgs` to
// `resolveOverload`, exactly as the constructor overload path does (fix
// #10611): the collection-literal column is graded PER CANDIDATE by the
// existing `gradeCollectionLiteralCell` (the §15.4 target list, the literal's
// form against the target, and the §5.1 conversion of the literal's elements
// to the target's element type). A candidate whose formal cannot be the
// literal's target is INAPPLICABLE (§22.6 step 3) and drops out.
//
// The two narrowings of #10611 are kept verbatim, and both leave the call
// EXACTLY as it was before the column was graded: a candidate whose cell the
// rule cannot judge leaves the whole call `Undecidable`; and when NO
// candidate's parameter can be the literal's target the column decides
// NOTHING and the call stays `Undecidable` (so a program that BUILT on the
// base still builds — it is still refused, by the same §15.4 diagnostic).
//
// ORACLE. `runAot` / `runAotChecked` (the real AOT path). The leak row runs
// 200 iterations under generated-code AddressSanitizer with LeakSanitizer ON
// and asserts no leak.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's class: an overloaded METHOD set whose collection-taking
// candidate carries a §22.5 DEFAULTED parameter (so its arity is 2 and the
// exact-arity tier picks the string candidate) and whose string candidate
// cannot admit a collection literal at all.
std::string issueClass() {
    return "public class C "
           "  public method F(xs: Array<int>, k: int := 10): int "
           "    return xs.Count + k; "
           "  end F; "
           "  public method F(name: string): int "
           "    return name.Length; "
           "  end F; "
           "end C; ";
}

// The same class with the two candidates DECLARED IN THE OPPOSITE ORDER —
// §22.6's ranking must not depend on the declaration order.
std::string issueClassReversed() {
    return "public class C "
           "  public method F(name: string): int "
           "    return name.Length; "
           "  end F; "
           "  public method F(xs: Array<int>, k: int := 10): int "
           "    return xs.Count + k; "
           "  end F; "
           "end C; ";
}

std::string program(const std::string& cls, const std::string& body) {
    return "module App; import System; " + cls +
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and it printed EXACTLY the expected output.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The text of every diagnostic the run produced.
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
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                    leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// §15.4 / §22.6 (v0.362), #10629's own repro: the overloaded method set,
// called with a collection literal. The candidate whose parameter admits the
// literal is the call's method, so the collection is materialized at
// `Array<int>` and the call observes `xs.Count + k` = 12.
//
// RED on the base: the call was rejected with §15.4's "a collection literal
// `[...]` cannot target the type `string`" and the program never ran.
BEZEL_TEST(method_overload_collection_literal_target_10629,
           method_overload_collection_literal_binds_the_admitting_candidate) {
    const JitResult r = runAot(program(
        issueClass(), "var c := new C(); Console.WriteLine(c.F([5, 6]).ToString()); "));
    expectRan(r, 0, "12\n");
}

// The same, with the two candidates declared in the OPPOSITE order: §22.6's
// ranking must not depend on the declaration order.
//
// RED on the base: the same §15.4 rejection.
BEZEL_TEST(method_overload_collection_literal_target_10629,
           method_overload_collection_literal_reversed_declaration_order) {
    const JitResult r = runAot(program(
        issueClassReversed(),
        "var c := new C(); Console.WriteLine(c.F([5, 6]).ToString()); "));
    expectRan(r, 0, "12\n");
}

// The same shape with NO defaulted parameter, so BOTH candidates have the
// same arity: the collection-taking candidate is declared SECOND, and the
// base's arity fallback adopted the first-declared `string` one. §22.6's
// ranking must pick the candidate that admits the literal.
//
// RED on the base: the same §15.4 rejection.
BEZEL_TEST(method_overload_collection_literal_target_10629,
           method_overload_collection_literal_same_arity_candidate_second) {
    const std::string cls =
        "public class C "
        "  public method F(name: string): int "
        "    return name.Length; "
        "  end F; "
        "  public method F(xs: Array<int>): int "
        "    return xs.Count; "
        "  end F; "
        "end C; ";
    const JitResult r = runAot(program(
        cls, "var c := new C(); Console.WriteLine(c.F([5, 6]).ToString()); "));
    expectRan(r, 0, "2\n");
}

// Every §15.4 TARGET KIND admits the literal at the overload set: the
// borrowing sequence collections (`LinkedList<int>`, `Set<int>`), the
// dictionary family (`Dictionary<string, int>`), and a USER class that opted
// in through `ICollectionLiteralTarget` (§15.4.1). Each overload set declares
// the `string` candidate FIRST, so the base's arity fallback adopted it and
// rejected the call.
//
// RED on the base: the first call was rejected with §15.4's "cannot target
// the type `string`" and the program never ran.
BEZEL_TEST(method_overload_collection_literal_target_10629,
           method_overload_collection_literal_admits_every_target_kind) {
    const std::string src =
        "module App; import System; "
        "public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T> "
        "  private owned _items: Array<T>; "
        "  public constructor(capacity: int) "
        "    _items := new Array<T>(capacity); "
        "  end constructor; "
        "  public method Push(item: T) => _items.Add(item); "
        "  public property Count: int => _items.Count; "
        "  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Bag<T> "
        "    var b := new Bag<T>(elements.Length); "
        "    for var i in 0..<elements.Length do "
        "      b.Push(elements[i]); "
        "    end; "
        "    return b; "
        "  end FromCollectionLiteral; "
        "end Bag; "
        "public class C "
        "  public method F(name: string): int "
        "    return name.Length; "
        "  end F; "
        "  public method F(xs: LinkedList<int>): int "
        "    return xs.Count; "
        "  end F; "
        "  public method G(name: string): int "
        "    return name.Length; "
        "  end G; "
        "  public method G(xs: Set<int>): int "
        "    return xs.Count; "
        "  end G; "
        "  public method H(name: string): int "
        "    return name.Length; "
        "  end H; "
        "  public method H(d: Dictionary<string, int>): int "
        "    return d.Count; "
        "  end H; "
        "  public method I(name: string): int "
        "    return name.Length; "
        "  end I; "
        "  public method I(bag: Bag<int>): int "
        "    return bag.Count; "
        "  end I; "
        "end C; "
        "public class Program "
        "  public static method Main(): int "
        "    var c := new C(); "
        "    Console.WriteLine(c.F([1, 2, 3]).ToString()); "
        "    Console.WriteLine(c.G([1, 2, 3]).ToString()); "
        "    Console.WriteLine(c.H([\"a\": 1, \"b\": 2]).ToString()); "
        "    Console.WriteLine(c.I([1, 2, 3]).ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    const JitResult r = runAot(src);
    expectRan(r, 0, "3\n3\n2\n3\n");
}

// Two candidates that BOTH admit the literal (`Array<int>` and `Set<int>`)
// are graded EXACT at that position (the literal's type IS the target's
// type — §15.4's context typing), so §22.6's ranking finds no candidate
// unambiguously better and the call is AMBIGUOUS. §22.6 "never silently
// selects one" — the same reading fix #10611 recorded for the constructor
// path.
//
// RED on the base: the base's arity fallback silently adopted the
// first-declared candidate and the program printed `2`.
BEZEL_TEST(method_overload_collection_literal_target_10629,
           method_overload_collection_literal_ambiguous_when_two_admit) {
    const std::string cls =
        "public class C "
        "  public method F(xs: Array<int>): int "
        "    return xs.Count; "
        "  end F; "
        "  public method F(xs: Set<int>): int "
        "    return xs.Count; "
        "  end F; "
        "end C; ";
    const JitResult r = runAot(program(
        cls, "var c := new C(); Console.WriteLine(c.F([5, 6]).ToString()); "));
    // The row pins a COMPILE-TIME rejection, so it asserts the DIAGNOSTIC
    // (its text and its real location) and not only `.ran` — `runAot`'s
    // `.ran` is false for a compiler crash, a runtime signal and a timeout
    // as well (issue #3892; the shared idioms are
    // tests/support/aot_result_asserts.hpp).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "ambiguous call to `F`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§22.6"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The leak row: 200 calls of the overloaded method with a collection literal.
// Each call materializes a fresh collection for the borrowing formal
// (§28.3 *Unbound owned temporaries*); the caller owns it and must release
// it exactly once — under LeakSanitizer a missing release is a leak and a
// double release is an AddressSanitizer report.
//
// RED on the base: the call was rejected, so the program never ran.
BEZEL_TEST(method_overload_collection_literal_target_10629,
           method_overload_collection_literal_loop_200_leak_checked) {
    const JitResult r = runAotChecked(program(
        issueClass(),
        "var c := new C(); "
        "var s := 0; "
        "for var i in 0..<200 do s := s + c.F([5, 6]); end; "
        "Console.WriteLine(\"sum=\" + s.ToString()); "));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    expectRan(r, 0, "sum=2400\n");
    assertNoLeak(r);
}
