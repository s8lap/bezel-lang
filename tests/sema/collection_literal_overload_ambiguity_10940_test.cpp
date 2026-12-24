// fix #10940 round 2 / spec §22.6 *Overload resolution*, §4.2 *Target-typed
// integer constants*, §5.1 *Constant narrowing*, §15.4 *Collection literals*,
// §16.1 *The element type of a range literal* (v0.376).
//
// THE DEFECT (the review's F3 finding, on top of the #10940 fix). §4.2's
// widening gives an unsuffixed integer literal beyond `int`'s range the
// TARGET's type — and at a component-typed site (§15.4's collection-literal
// element, §16.1's range endpoint) the target is the ELEMENT TYPE of the
// formal the call binds to. §22.6 judges a call's arguments PER CANDIDATE
// ("§22.6 … the resolution applies that rule"), so at an OVERLOADED call
// there is no single target yet: the pre-resolution visit typed the literal
// against the FIRST same-name candidate's formal, and the §22.6 resolution
// then ranked the candidates on that one row.
//
// MEASURED on the #10940 tip (the round-1 commits), for
//
//     public static method F(x: Array<long>): string => "Flong";
//     public static method F(x: Array<uint>): string => "Fuint";
//     …
//     F([3000000000]);
//
//   * `F(Array<long>)` declared FIRST: the call was ADMITTED and ran
//     "Flong" — the literal was widened against the first candidate's
//     element type, and the second candidate became inapplicable (the
//     recorded element type `long` does not convert to `uint`), so the
//     resolution had ONE survivor and picked it SILENTLY. §22.6: "If no
//     candidate is unambiguously better, the call is ambiguous and is a
//     compile error. The compiler reports the error and cites the candidate
//     overloads; it never silently selects one." Here BOTH candidates can
//     hold 3 000 000 000 — `long` and `uint` both contain it — so the call
//     is ambiguous, and the compiler silently selected one.
//   * `F(Array<uint>)` declared FIRST: the same call was REFUSED, with the
//     §22.6 ambiguity text — the declaration ORDER decided the answer.
//
// The same shape at a RANGE argument was worse: `F(Range<long>)` beside
// `F(Range<int>)` was admitted and ran "Rint", and the value it printed was
// -1294967296 — the 32-bit truncation of 3 000 000 000 (§5.1: "never a
// silent truncation"). The range literal's `T` came from the LOW endpoint
// (`0`, an `int`) while the HIGH endpoint had been widened to `long`, so
// the range's type claimed a width the value did not have.
//
// THE FIX. The §4.2 target of a component-typed argument is the element
// type of the candidate the call RESOLVES TO — and §22.6 resolves to a
// candidate only when exactly ONE of them can hold the constant:
//
//   * MORE THAN ONE candidate's element type holds it: the call is
//     AMBIGUOUS (§22.6), so the widening — which IS a pick — must not
//     happen. The constant keeps today's typing and the call stays
//     REFUSED (the §4.2 refusal the program had before the widening
//     reached the component-typed sites).
//   * EXACTLY ONE candidate's element type holds it: that candidate is the
//     call's only applicable one, so the §4.2 target is its element type,
//     and the call resolves to it.
//   * NONE holds it: the constant has no §4.2 target, and the call is
//     refused as it was before.
//
// The range literal's `T` follows the same rule: §16.1 reads the literal
// "as a `Range<T>` when every written endpoint converts to `T` under §5.1 —
// a constant by its value" — so the `T` is the widened endpoint's type when
// the §4.2 rule widened one, and the value keeps its width.
//
// The ORACLE is `runAot` (the strict AOT path, the only oracle a new row
// uses). Every accepted program is RUN and its stdout is asserted — the
// rows that pin the VALUE are the rows that catch the truncation.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program's stdout with the trailing whitespace removed — `WriteLine`
// ends the line, and the assertion is about the VALUE, not the terminator.
std::string trimmed(const std::string& s) {
    std::size_t end = s.size();
    while (end > 0 && (s[end - 1] == '\n' || s[end - 1] == '\r' ||
                       s[end - 1] == ' ' || s[end - 1] == '\t'))
        --end;
    return s.substr(0, end);
}

// The shared assertion for an ACCEPTED program: it compiles, it RUNS, it
// exits 0, and its stdout IS `expected` — the value the widened literal
// must have, at the element's declared width.
//
// The stdout assertion is the half that matters for the value: a program
// that compiled but stored the literal at 32 bits would print a truncated
// number, and this row would be RED.
void expectRunsPrinting(const std::string& src, const std::string& expected) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), expected);
}

// The shared assertion for a REFUSED program: the compiler rejected it at
// COMPILE TIME (not a crash, not a hang, not a runtime signal), and the
// diagnostic says what the row is about.
//
// `failedAtCompileTimeWithRealLocation` is the discriminator that keeps a
// crash from passing as a rejection (issue #3892): a genuine rejection
// carries a real `<path>:<line>:<col>:` prefix, and none of the synthetic
// outcomes does.
void expectRefusedWith(const std::string& src, const std::string& needle) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, needle.c_str()));
}

// The §4.2 refusal the constant gets when the call it belongs to is
// ambiguous: the literal has no target, so it keeps its own type and does
// not fit `int`.
const char* kNoTargetText = "integer literal does not fit in `int`";

}  // namespace

// ============================================================================
// The COLLECTION-LITERAL element at an overloaded call — §22.6's ambiguity.
// ============================================================================

// Both candidates hold the constant (`long` and `uint` both contain
// 3 000 000 000), so the call is ambiguous and must be REFUSED.
//
// RED without the fix: the call was ADMITTED and ran "Flong" — the first
// candidate was silently selected.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           array_two_holders_long_first_is_refused) {
    expectRefusedWith(
        "module M; import System; public class Program "
        "public static method F(x: Array<long>): string => \"Flong\"; "
        "public static method F(x: Array<uint>): string => \"Fuint\"; "
        "public static method Main(): int "
        "Console.WriteLine(F([3000000000])); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// The same shape with the DECLARATION ORDER reversed: the answer must not
// depend on which candidate was declared first.
//
// RED without the fix: this order was REFUSED with the §22.6 ambiguity
// text, so the two orders disagreed — one refused, one silently picked.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           array_two_holders_uint_first_is_refused) {
    expectRefusedWith(
        "module M; import System; public class Program "
        "public static method F(x: Array<uint>): string => \"Fuint\"; "
        "public static method F(x: Array<long>): string => \"Flong\"; "
        "public static method Main(): int "
        "Console.WriteLine(F([3000000000])); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// EXACTLY ONE candidate can hold the constant (`Array<int>` cannot, `Array<long>`
// can): that candidate is the call's only applicable one, so the call
// resolves to IT — and the value it receives is the whole 64-bit number.
//
// The label the candidate prints is part of the row: it says WHICH candidate
// ran.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           array_one_holder_selects_that_candidate) {
    expectRunsPrinting(
        "module M; import System; public class Program "
        "public static method F(x: Array<int>): string "
        "  Console.WriteLine(x[0]); return \"Fint\"; end F; "
        "public static method F(x: Array<long>): string "
        "  Console.WriteLine(x[0]); return \"Flong\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(F([3000000000])); "
        "return 0; end Main; end Program;",
        "3000000000\nFlong");
}

// ============================================================================
// The EXTENSION-method candidates — §26.5's block, §22.6's ranking.
// ============================================================================

// The same two holders, declared as EXTENSION methods of `Array<long>`: the
// call consults the extension block's same-name members (§26.5), and the
// ambiguity rule is the same.
//
// RED without the fix: the call was ADMITTED and ran "Fuint" — the first
// declared member of the block was silently selected.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           extension_two_holders_uint_first_is_refused) {
    expectRefusedWith(
        "module M; import System; "
        "extension Array<long> "
        "  public method Take(x: Array<uint>): string => \"Fuint\"; "
        "  public method Take(x: Array<long>): string => \"Flong\"; "
        "end; "
        "public class Program "
        "public static method Main(): int "
        "var a: Array<long> := [1]; "
        "Console.WriteLine(a.Take([3000000000])); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// The reverse declaration order — the same answer.
//
// RED without the fix: the call was ADMITTED and ran "Flong".
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           extension_two_holders_long_first_is_refused) {
    expectRefusedWith(
        "module M; import System; "
        "extension Array<long> "
        "  public method Take(x: Array<long>): string => \"Flong\"; "
        "  public method Take(x: Array<uint>): string => \"Fuint\"; "
        "end; "
        "public class Program "
        "public static method Main(): int "
        "var a: Array<long> := [1]; "
        "Console.WriteLine(a.Take([3000000000])); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// ============================================================================
// The CONSTRUCTOR candidates — §22.6's ranking over a class's constructors.
// ============================================================================

// ONE constructor can hold the constant: the construction resolves to it,
// and the element it stores is the whole 64-bit value.
//
// RED without the fix: the construction was REFUSED — a constructor
// argument carried no §4.2 target for its collection literal's element, so
// the constant had nowhere to widen to.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           constructor_one_holder_widens_the_element) {
    expectRunsPrinting(
        "module M; import System; public class Box "
        "public Tag: string; "
        "public Value: uint; "
        "public constructor(x: Array<uint>) "
        "  Tag := \"Fuint\"; Value := x[0]; "
        "end constructor; "
        "end Box; "
        "public class Program "
        "public static method Main(): int "
        "var b := new Box([3000000000]); "
        "Console.WriteLine(b.Tag); "
        "Console.WriteLine(b.Value); "
        "return 0; end Main; end Program;",
        "Fuint\n3000000000");
}

// ============================================================================
// The GENERIC candidate — §14.5's inference, §22.6's ranking.
// ============================================================================

// A GENERIC candidate beside a concrete one: the generic candidate's
// element type is the type PARAMETER, and §14.5 phase 1 does not bind a
// type parameter from a collection-literal argument ("neither is a
// collection-literal argument, which has no standalone type"), so the
// generic candidate is inapplicable and the concrete one is the call's only
// applicable candidate — the §4.2 target is ITS element type.
//
// RED without the fix: the call was REFUSED — the pre-resolution visit
// typed the literal against the GENERIC candidate's formal (the first
// same-name member), whose element type is the type parameter, and a type
// parameter holds no constant.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           generic_candidate_beside_a_concrete_one_selects_the_concrete_one) {
    expectRunsPrinting(
        "module M; import System; public class Program "
        "public static method F<T>(x: Array<T>): string => \"Fgeneric\"; "
        "public static method F(x: Array<uint>): string => \"Fuint\"; "
        "public static method Main(): int "
        "Console.WriteLine(F([3000000000])); "
        "return 0; end Main; end Program;",
        "Fuint");
}

// ============================================================================
// The RANGE-literal endpoint at an overloaded call — §16.1's `T`.
// ============================================================================

// `F(Range<long>)` beside `F(Range<int>)`: only the `long` candidate can
// hold the constant, so the call resolves to it — and the value it carries
// keeps its 64-bit width.
//
// RED without the fix: the call was ADMITTED and ran "Rint", and the value
// it printed was -1294967296 — the 32-bit truncation of 3 000 000 000
// (§5.1: "never a silent truncation"). The range literal's `T` came from
// the LOW endpoint (`0`, an `int`) while the HIGH endpoint had been widened
// to `long`, so the range's type claimed a width the value did not have.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           range_one_holder_keeps_the_full_value) {
    expectRunsPrinting(
        "module M; import System; public class Program "
        "public static method F(x: Range<long>): string "
        "  Console.WriteLine(x.End ?? 0); return \"Rlong\"; end F; "
        "public static method F(x: Range<int>): string "
        "  Console.WriteLine(x.End ?? 0); return \"Rint\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(F(0..3000000000)); "
        "return 0; end Main; end Program;",
        "3000000000\nRlong");
}

// The reverse declaration order — the same answer, and the same value.
//
// RED without the fix: the call was REFUSED.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           range_one_holder_int_first_keeps_the_full_value) {
    expectRunsPrinting(
        "module M; import System; public class Program "
        "public static method F(x: Range<int>): string "
        "  Console.WriteLine(x.End ?? 0); return \"Rint\"; end F; "
        "public static method F(x: Range<long>): string "
        "  Console.WriteLine(x.End ?? 0); return \"Rlong\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(F(0..3000000000)); "
        "return 0; end Main; end Program;",
        "3000000000\nRlong");
}

// Two candidates whose `T`s BOTH hold the constant: the call is ambiguous
// and must be REFUSED.
//
// RED without the fix: this order was REFUSED, but with the ranking's
// "no overload of `F` is applicable to these arguments" text — a refusal
// that said nothing about the constant.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           range_two_holders_are_refused) {
    expectRefusedWith(
        "module M; import System; public class Program "
        "public static method F(x: Range<long>): string => \"Rlong\"; "
        "public static method F(x: Range<uint>): string => \"Ruint\"; "
        "public static method Main(): int "
        "Console.WriteLine(F(0..3000000000)); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// ============================================================================
// The DICTIONARY literal's KEY — §22.6's "a key and a value each at its own".
// ============================================================================

// A dictionary literal's KEY carries the over-`int` constant. §22.6 judges
// "every element expression … at the target's element type, A KEY AND A
// VALUE EACH AT ITS OWN" — so the KEY is judged at the dictionary's KEY type
// (`genericArgs[0]`), not at its VALUE type.
//
// Both candidates' key types hold 3 000 000 000 (`long` and `uint` both
// contain it), so every candidate is applicable, every candidate converts (a
// target-typed constant is never an exact match, §22.6), they are co-equal,
// and the call is AMBIGUOUS — in EVERY declaration order.
//
// RED without the round-3 fix: the call was ADMITTED and ran "Flong" — the
// key was judged at the VALUE type (`string`), which holds no constant, so
// no candidate counted as a holder and the widening fell back to the FIRST
// candidate's formal: the silent pick the round-2 rule was written to
// remove, surviving one shape down.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           dictionary_key_two_holders_long_first_is_refused) {
    expectRefusedWith(
        "module M; import System; public class Program "
        "public static method F(x: Dictionary<long, string>): string "
        "  Console.WriteLine(x.Keys.First()); return \"Flong\"; end F; "
        "public static method F(x: Dictionary<uint, string>): string "
        "  Console.WriteLine(x.Keys.First()); return \"Fuint\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(F([3000000000: \"v\"])); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// The SAME two candidates, the other declaration order — the same answer.
//
// RED without the round-3 fix: this order was REFUSED, but with the
// ranking's §22.6 ambiguity text — so the compiler's own verdict FLIPPED with
// the declaration order (one order refused, the other silently ran one of the
// two candidates). The row pins that both orders now refuse, and that the
// refusal is the constant's.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           dictionary_key_two_holders_uint_first_is_refused) {
    expectRefusedWith(
        "module M; import System; public class Program "
        "public static method F(x: Dictionary<uint, string>): string "
        "  Console.WriteLine(x.Keys.First()); return \"Fuint\"; end F; "
        "public static method F(x: Dictionary<long, string>): string "
        "  Console.WriteLine(x.Keys.First()); return \"Flong\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(F([3000000000: \"v\"])); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}

// EXACTLY ONE candidate's key type holds the constant (`Dictionary<int, …>`
// cannot, `Dictionary<uint, …>` can): that candidate is the call's only
// applicable one, so the §4.2 target is ITS key type — and the key widens to
// `uint`, keeping the whole 64-bit value.
//
// The label the candidate prints is part of the row: it says WHICH candidate
// ran.
//
// RED without the round-3 fix: the call was REFUSED — the key was judged at
// the VALUE type (`string`), which holds no constant, so no candidate held
// it and the constant had no §4.2 target at all.
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           dictionary_key_one_holder_selects_that_candidate) {
    expectRunsPrinting(
        "module M; import System; public class Program "
        "public static method F(x: Dictionary<int, string>): string "
        "  return \"Fint\"; end F; "
        "public static method F(x: Dictionary<uint, string>): string "
        "  Console.WriteLine(x.Keys.First()); return \"Fuint\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(F([3000000000: \"v\"])); "
        "return 0; end Main; end Program;",
        "3000000000\nFuint");
}

// The same rule at a NESTED position: §22.6 grades "a nested literal by this
// paragraph", so the nested dictionary literal's KEY is judged at the NESTED
// key type (`Dictionary<uint, string>`'s key type), not at the outer
// literal's.
//
// RED without the round-3 fix: the call was REFUSED, but with the ranking's
// §22.6 ambiguity text alone — the nested key was never judged at its own
// type at all (the round-2 rule read no nested position).
BEZEL_TEST(collection_literal_overload_ambiguity_10940,
           dictionary_key_nested_two_holders_are_refused) {
    expectRefusedWith(
        "module M; import System; public class Program "
        "public static method F(x: Array<Dictionary<uint, string>>): string "
        "  Console.WriteLine(x[0].Keys.First()); return \"Fuint\"; end F; "
        "public static method F(x: Array<Dictionary<long, string>>): string "
        "  Console.WriteLine(x[0].Keys.First()); return \"Flong\"; end F; "
        "public static method Main(): int "
        "Console.WriteLine(F([[3000000000: \"v\"]])); "
        "return 0; end Main; end Program;",
        kNoTargetText);
}
