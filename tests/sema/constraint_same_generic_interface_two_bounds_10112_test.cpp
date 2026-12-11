// Sema — #10112 / §14.2 *Type-parameter bounds* + §22.6 *Overloading* (v0.361).
// Follow-up of #10039 / #10064.
//
// THE DEFECT. A type parameter bounded by the SAME generic interface at TWO
// arguments (`where E: IA<int>, IA<string>`) resolves the members of that
// interface against the FIRST bound only:
//
//     public interface IA<T>  method Get(v: T): int;  end IA;
//     public class Impl: IA<int>, IA<string>
//       public constructor() end constructor;
//       public method Get(v: int): int return v + 100; end Get;
//       public method Get(v: string): int return v.Length; end Get;
//     end Impl;
//     static method D<E>(e: E): string where E: IA<int>, IA<string>
//       return e.Get(5).ToString() + "," + e.Get("abcd").ToString();
//     end D;
//
// `e.Get("abcd")` was refused ("the argument `v` to call to `Get` has a type
// that is not implicitly convertible to the target type (§5.1)"), and
// `D<Impl>` was refused with "type argument `Impl` does not satisfy the
// constraint `where E: IA` (§14.2)".
//
// THREE INDEPENDENT CAUSES.
//
// (A) The §22.6 CANDIDATE SET collapsed the two bounds onto ONE member.
//     #10039 made the candidate set the union of every bound's same-name
//     members, but the union was keyed by the member POINTER: two bounds that
//     name the SAME generic interface contribute the SAME `MethodSymbol`, so
//     the second was dropped. The §14.2 BOUND now travels with each member
//     through the candidate set, and every filter in between keeps a
//     candidate and its bound in step.
//
// (B) #10064's fix substitutes a member at the bound it came from, but the
//     substitution was keyed by the member's PARENT INTERFACE DECLARATION. Two
//     bounds with the same declaration therefore collapse onto the first:
//     `IA<int>.Get` and `IA<string>.Get` are the same `MethodSymbol`, so the
//     §22.6 candidate set held ONE member, read at `IA<int>`, and the string
//     call had no applicable candidate. The bound — not the declaration — is
//     what says at WHICH INSTANTIATION a member is read.
//
// (C) The conformance walk that decides whether a TYPE ARGUMENT satisfies a
//     bound (`argSatisfiesTypeBound`) visited each bound's base chain with a
//     `seen` set keyed by the interface's DECLARATION, so the second
//     instantiation of one interface was dropped and `Impl` was never seen to
//     conform to `IA<string>`.
//
// THE RULE. §14.2 (v0.361): "Inside the generic body, T's surface includes
// IFoo's members, regardless of which conformance category T belongs to" —
// for EVERY bound, at THAT bound's own type arguments. §22.6 then runs
// ordinary resolution over the substituted signatures ("Applicability over the
// (substituted) signatures", then "Exact-match ranking"): `e.Get(5)` picks
// `IA<int>.Get` and `e.Get("abcd")` picks `IA<string>.Get`.
//
// The result type of the rows below does not mention the interface's
// parameter (`IA<T>.Get(v: T): int`), so those rows pin the applicability /
// identity half this issue names. The RESULT half — the member's return type
// read at the bound the member came from, which for a member that RETURNS
// its interface's parameter (`IGet<T>.Get(x: T): T`) is the parameter itself
// — is pinned by the rows at the end of this file, whose interface returns
// its own parameter.
//
// ORACLE. `runAot`. Every row asserts EXACT stdout, the exit code and no
// leak.
//
// THE ROWS. Five are RED on r30-c1 — the issue's repro, the reversed bound
// order, the `?.` spelling, the two-overload shape, and the inherited
// conformance — and pin the bug. Two are BOUNDARY CONTROLS: they are green
// on r30-c1 (the base refuses them too), and each is red under the plausible
// wrong fix the commit body names — the open-bound row under "admit an OPEN
// bound at a later instantiation" (which runs the FIRST instantiation's
// witness with a mistyped argument), the `ref`-overload row under "the §22.3
// filter drops the candidate without dropping its bound". The rows at the end
// pin the RESULT half, for the `.` and the `?.` spelling (the `?.` rows are
// red on the first fix-forward, 30405b77d, which read the `?.` result at the
// FIRST bound). The conformance walk's TERMINATION on a growing base chain
// (`interface IA<T>: IA<Array<T>>`) is green on r30-c1 and is a corpus
// candidate, not a row; every other
// spec-decided shape is a CORPUS CANDIDATE in the lane's probe directory,
// headed with the sentence that decides it.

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

// True when a diagnostic mentions the given text.
//
// The message text is read HERE, and not through the `diagnosticText` helper
// above: the #3892 ratchet (`check_ambiguous_ran_false`) classifies a
// rejection row as PROTECTED only when a helper it can SEE reads `.message`
// itself — a `bool` predicate that forwards to a `std::string` helper is
// invisible to it, and the row would be counted as the unsound shape
// `BEZEL_EXPECT_FALSE(r.ran)` alone is.
bool mentions(const JitResult& r, const std::string& text) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(text) != std::string::npos) return true;
    return false;
}

// The interface, the class that implements it at TWO arguments, and the
// generic whose `where` clause names both. `Impl` declares BOTH `Get`
// overloads, so it conforms to `IA<int>` AND to `IA<string>`.
std::string decls() {
    return "public interface IA<T>  method Get(v: T): int;  end IA; "
           "public class Impl: IA<int>, IA<string> "
           "  public constructor() end constructor; "
           "  public method Get(v: int): int return v + 100; end Get; "
           "  public method Get(v: string): int return v.Length; end Get; "
           "end Impl; ";
}

// The program: `D<E>` over the given `where` clause and body, and a `Main`
// that runs it 200 times and prints the LAST result.
std::string program(const std::string& where, const std::string& body) {
    return "module M10112; " + decls() +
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

// fix-forward #10112 (review R2): TWO DIFFERENT generic interfaces as bounds,
// each declaring a by-value and a `ref` overload of the same name. The
// §22.3 ref/out-modifier filter in `resolveMethodOverload` builds the
// surviving candidate set together with the §14.2 BOUND each candidate was
// read at; when the filter dropped a candidate without dropping its bound,
// the survivor was read at ANOTHER candidate's bound and the `ref` overload
// of `IB<string>` was read at `IA<int>`'s bound — a program r30-c1 admits
// and runs correctly was REFUSED at §22.6.
//
// The two interfaces are distinct on purpose: the bug is not about one
// interface at two arguments but about the bound travelling with the
// candidate through the ref/out filter.
std::string programTwoRefOverloads() {
    return "module M10112FF; "
           "public interface IA<T> "
           "  method Get(v: T, w: int): int; "
           "  method Get(ref v: T, w: string): int; "
           "end IA; "
           "public interface IB<U> "
           "  method Get(v: U, w: bool): int; "
           "  method Get(ref v: U, w: double): int; "
           "end IB; "
           "public class Impl: IA<int>, IB<string> "
           "  public constructor() end constructor; "
           "  public method Get(v: int, w: int): int return 1; end Get; "
           "  public method Get(ref v: int, w: string): int return 2; end Get; "
           "  public method Get(v: string, w: bool): int return 3; end Get; "
           "  public method Get(ref v: string, w: double): int return 4; end Get; "
           "end Impl; "
           "public class Prog "
           "  static method D<E>(e: E): int where E: IA<int>, IB<string> "
           "    var s: string := \"abcd\"; "
           "    return e.Get(ref s, 1.5); "
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl(); "
           "    Console.WriteLine(D<Impl>(a)); "
           "  end Main; "
           "end Prog;";
}

// fix-forward #10112 (review R1): the bound spelled with an ENCLOSING type
// parameter (`where E: IA<T>`) is OPEN — it names no instantiation the
// codegen could dispatch the call at. The class implements `IA` at TWO
// arguments, so the SHARED interface descriptor selects only the FIRST of
// them, and a call that means the second instantiation would run the first
// one's witness with a mistyped argument — a wrong VALUE where the program
// was previously REFUSED.
//
// The class lists `IA<string>` FIRST and the bound wants `IA<int>`: the
// dispatch would reach `IA<string>`'s witness (`Get(v: string)`) with an
// `int`, printing 7 where §11.1 / §11.2 require 42.
//
// The codegen's itable hand-off is what drops the OPEN bound: it can only
// hand over a CONCRETE bound (`descArgsConcrete` in `lowerCallDispatch` /
// `lowerNullCondCall`), and the codegen files are owned by other lanes — so
// the §14.2 conformance admission is narrowed instead, and this program stays
// REJECTED exactly as it was on r30-c1.
//
// `Impl2` lists `IA<string>` FIRST — the first instantiation the SHARED
// descriptor selects — so the open bound's `IA<int>` is NOT that one.
std::string programOpenBoundSingle() {
    return "module M10112FF; "
           "public interface IA<T>  method Get(v: T): int;  end IA; "
           "public class Impl2: IA<string>, IA<int> "
           "  public constructor() end constructor; "
           "  public method Get(v: string): int return 7; end Get; "
           "  public method Get(v: int): int return 42; end Get; "
           "end Impl2; "
           "public class Prog "
           "  static method D<T, E>(e: E, t: T): int where E: IA<T> "
           "    return e.Get(t); "
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl2(); "
           "    Console.WriteLine(D<int, Impl2>(a, 5)); "
           "  end Main; "
           "end Prog;";
}

// fix-forward #10112 (review F2): the conformance walk reaches an INHERITED
// interface through the node's own type parameters — `interface IX<T>: IA<T>`
// — so the base ref it reads is the DECLARED (open) spelling `IA<T>` for
// BOTH instantiations of `IX`. The cycle guard keyed on that spelling
// dropped the second of the two as a cycle, so a candidate conforming to
// `IA<string>` through `IX<string>` was REFUSED at the §14.2 bound check.
// Recording the pair AFTER the §14.1 substitution (`IA<int>`, `IA<string>`)
// keeps both conformances visible.
std::string programInheritedInterface() {
    return "module M10112FF; "
           "public interface IA<T>  method Get(v: T): int;  end IA; "
           "public interface IX<T>: IA<T>  method Tag(): int;  end IX; "
           "public class Impl: IX<int>, IX<string> "
           "  public constructor() end constructor; "
           "  public method Get(v: int): int return 42; end Get; "
           "  public method Get(v: string): int return 7; end Get; "
           "  public method Tag(): int return 0; end Tag; "
           "end Impl; "
           "public class Prog "
           "  static method D<E>(e: E): int where E: IA<string> "
           "    return e.Get(\"abcd\"); "
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl(); "
           "    Console.WriteLine(D<Impl>(a)); "
           "  end Main; "
           "end Prog;";
}

// fix-forward #10112 (review B1): the RESULT of a call through a bare
// type-parameter receiver is read AT THE BOUND the member came from — and
// that includes a member that RETURNS its interface's own parameter.
//
// The interface returns `T`, so the RESULT type says WHICH instantiation the
// call was made at: `IGet<string>.Get(x: string): string` returns a `string`,
// `IGet<int>.Get(x: int): int` returns an `int`. Read at the FIRST bound
// instead, the string call's result is typed `int` and the int call's result
// is typed `string` — a wrong VALUE (a string pointer read as an `int`, or
// an `int` read as a string pointer) where the program was previously
// REFUSED.
//
// The class implements the interface at BOTH arguments and declares BOTH
// witnesses, so the §14.2 constraint check is satisfied on both sides: only
// the RESULT half is under test here.
std::string programResultAtBound(const std::string& where,
                                 const std::string& body) {
    return "module M10112FF; "
           "public interface IGet<T>  method Get(x: T): T;  end IGet; "
           "public class C3: IGet<string>, IGet<int> "
           "  public constructor() end constructor; "
           "  public method Get(x: string): string return x + \"!\"; end Get; "
           "  public method Get(x: int): int return x + 1; end Get; "
           "end C3; "
           "public class Prog "
           "  static method D<E>(e: E): string " + where + " " + body +
           "  end D; "
           "  public static method Main() "
           "    var last: string := \"\"; "
           "    for var i in 0..<200 do "
           "      using var a := new C3(); "
           "      last := D<C3>(a); "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Prog;";
}

// fix-forward 2 #10112 (second review, BLOCKER 1): the `?.` spelling of the
// call whose RESULT is the interface's own parameter, through a NULLABLE bare
// type-parameter receiver (`e: E?`). §7.5 (v0.361): "`x?.M` returns null if
// `x` is null; otherwise it performs the access. The result type is always
// nullable" — the access it performs is `x.M`, so the result is read at the
// SAME bound the `.` spelling's result is read at — the bound overload resolution chose — and then lifted
// to its nullable form. Read at the FIRST bound instead, `e?.Get("ab")`'s
// `string?` result was typed `int?`.
//
// `Main` runs `D` 200 times on a live receiver and once on `null`, and prints
// both results, so the null branch of the `?.` is read too.
std::string programNullCondResultAtBound(const std::string& where,
                                         const std::string& body) {
    return "module M10112FF2; "
           "public interface IGet<T>  method Get(x: T): T;  end IGet; "
           "public class C3: IGet<string>, IGet<int> "
           "  public constructor() end constructor; "
           "  public method Get(x: string): string return x + \"!\"; end Get; "
           "  public method Get(x: int): int return x + 2; end Get; "
           "end C3; "
           "public class Prog "
           "  static method D<E>(e: E?): string " + where + " " + body +
           "  end D; "
           "  public static method Main() "
           "    var last: string := \"\"; "
           "    for var i in 0..<200 do "
           "      using var a := new C3(); "
           "      last := D<C3>(a); "
           "    end for; "
           "    Console.WriteLine(last + \"|\" + D<C3>(null)); "
           "  end Main; "
           "end Prog;";
}

}  // namespace

// THE ISSUE'S OWN REPRO. `IA<string>.Get` is `Get(v: string): int` on E's
// surface, so `e.Get("abcd")` reaches it, and `D<Impl>` is admitted because
// `Impl` conforms to BOTH `IA<int>` and `IA<string>`.
//
// MEASURED pre-fix (r30-c1): REJECTED — a §5.1 argument diagnostic, and
// "type argument `Impl` does not satisfy the constraint `where E: IA`".
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           issue_repro_string_argument_reaches_the_string_bound_spec_14_2) {
    JitResult r = runAot(program(
        "where E: IA<int>, IA<string>",
        "return e.Get(5).ToString() + \",\" + e.Get(\"abcd\").ToString();"));
    didNotCrash(r, 0, "105,4\n");
    assertNoLeak(r);
}

// The REVERSED bound order: the string bound comes first, so the string call
// resolves against the FIRST bound and the int call against the second. The
// verdict must not depend on which bound is written first.
//
// MEASURED pre-fix (r30-c1): REJECTED — a §5.1 argument diagnostic.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           reversed_bound_order_reaches_each_bounds_own_member_spec_14_2) {
    JitResult r = runAot(program(
        "where E: IA<string>, IA<int>",
        "return e.Get(\"abcd\").ToString() + \",\" + e.Get(5).ToString();"));
    didNotCrash(r, 0, "4,105\n");
    assertNoLeak(r);
}

// The `?.` spelling of the same call (§7.5: "`x?.M` returns null if `x` is
// null; otherwise it performs the access") reaches the string bound's member
// as well.
//
// MEASURED pre-fix (r30-c1): REJECTED — a §5.1 argument diagnostic.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           nullcond_spelling_reaches_the_string_bounds_member_spec_14_2) {
    JitResult r = runAot(program(
        "where E: IA<int>, IA<string>",
        "return (e?.Get(\"abcd\") ?? 0).ToString();"));
    didNotCrash(r, 0, "4\n");
    assertNoLeak(r);
}

// The two instantiations are TWO OVERLOADS (§22.6 identity compares the
// SUBSTITUTED parameter lists — `int` against `string`), so both calls in one
// body resolve, each to its own bound's member.
//
// MEASURED pre-fix (r30-c1): REJECTED — the two members compared equal
// unsubstituted, so the second was merged away and the string call refused.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           two_instantiations_of_one_interface_are_two_overloads_spec_22_6) {
    JitResult r = runAot(program(
        "where E: IA<int>, IA<string>",
        "return e.Get(1).ToString() + \",\" + e.Get(\"xy\").ToString();"));
    didNotCrash(r, 0, "101,2\n");
    assertNoLeak(r);
}

// The two CONTROL shapes the second review asked to move to the corpus —
// "an argument that matches NEITHER instantiation is still refused" (§22.6) and
// "a type argument that conforms to only ONE of the two bounds does not
// satisfy the constraint" (§14.2) — are GREEN on r30-c1 (the base refuses
// both), so as gtest rows they would pin nothing. They are corpus
// candidates in the lane's probe directory, each headed with the sentence
// that decides it.

// fix-forward #10112 (review R2) — TWO DIFFERENT generic bounds whose
// members carry `ref` parameters: the §22.3 ref/out filter must drop the
// BOUND it drops with the candidate it drops.
//
// MEASURED on the reviewer's tree (0d696e490, r30-c1 + the rejected commit):
// REJECTED — "no overload of `Get` is applicable to these arguments; every
// candidate would require a conversion that §5.1 does not admit as implicit
// (§22.6)", because `IB<string>`'s `ref` overload was read at `IA<int>`'s
// bound. MEASURED on r30-c1: admitted, printing 4.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           two_generic_bounds_with_ref_overloads_reach_the_ref_bound_spec_22_3) {
    JitResult r = runAot(programTwoRefOverloads());
    didNotCrash(r, 0, "4\n");
    assertNoLeak(r);
}

// fix #10562 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361) — the
// OPEN bound (`where E: IA<T>`, whose argument still names an enclosing type
// parameter as written) is now read AT THE INSTANTIATION SITE: the
// monomorphized body of `D<int, Impl2>` knows `T := int`, so the bound there
// is the CONCRETE `IA<int>`, and the candidate conforms to it (§11.1: it
// lists `IA<int>`; §11.2: `Get(v: int)` is its witness).
//
// The program is therefore ADMITTED, and it prints 42 — `IA<int>`'s witness,
// NOT the class's FIRST instantiation's (`IA<string>`'s, which would read the
// `int` argument as a `string`).
//
// The #10112 narrowing this row used to pin — an OPEN bound may only be
// satisfied at the FIRST instantiation of its declaration — is GONE: it was
// the verdict the codegen could not back (the itable hand-off can name a
// CONCRETE bound, and this site HAS one). A bound the site leaves OPEN keeps
// the narrowing.
//
// MEASURED before the fix: REJECTED — "type argument `Impl2` does not
// satisfy the constraint `where E: IA<int>` (§14.2)". MEASURED after it:
// ADMITTED, printing 42.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           open_bound_is_satisfied_at_the_instantiation_the_site_names_spec_14_2) {
    JitResult r = runAot(programOpenBoundSingle());
    didNotCrash(r, 0, "42\n");
    assertNoLeak(r);
}

// fix-forward #10112 (review R1) — the same OPEN bound beside a CONCRETE
// one: the open bound still cannot be satisfied at a later instantiation, so
// the program stays REJECTED.
//
// MEASURED on the reviewer's tree (0d696e490): ADMITTED, and it printed
// 4242 — `IA<int>`'s witness (`Get(v: int)`) run with a `string` argument,
// where §11.1 / §11.2 require 742. MEASURED on r30-c1: REJECTED.
//
// NOT A gtest ROW: this shape is GREEN on r30-c1 (the base refuses it too),
// so as a row it would pin nothing — it is a corpus candidate in the lane's
// probe directory, headed with the §14.2 / §11.1 sentences that decide it.

// fix-forward #10112 (review F2) — a candidate that conforms to the bound
// through an INHERITED generic interface (`interface IX<T>: IA<T>`) at the
// SECOND instantiation of `IX`.
//
// MEASURED on the reviewer's tree (0d696e490) and on r30-c1: REJECTED —
// "type argument `Impl` does not satisfy the constraint `where E: IA`",
// because the walk's cycle guard recorded the DECLARED base ref `IA<T>` for
// both instantiations of `IX` and dropped the second as a cycle.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           inherited_generic_interface_conformance_at_the_second_instantiation_spec_14_2) {
    JitResult r = runAot(programInheritedInterface());
    didNotCrash(r, 0, "7\n");
    assertNoLeak(r);
}

// fix-forward #10112 (review B1) — the RESULT of a call through a bare
// type-parameter receiver is read AT THE BOUND the member came from.
//
// The interface returns its own parameter (`IGet<T>.Get(x: T): T`), so the
// RESULT type says WHICH instantiation the call was made at: the string
// call reaches `IGet<string>.Get` and its result is a `string`. Read at the
// FIRST bound instead, the result is typed `int` — a string pointer read as
// an `int`, a wrong VALUE where the program was previously REFUSED.
//
// MEASURED on the commit under review: REFUSED — `s` is typed `int` and
// `s.Length` does not exist on an `int`.
// MEASURED with the SEMA half of the fix alone: REFUSED by the BACKEND —
// "GEP base pointer is not a vector or a vector of pointers" / "bezelc:
// codegen error: IR verification failed": the erased template's placeholder
// still carried the FIRST bound's result type (`int`), so `s.Length` was
// lowered on an `int`.
// MEASURED on r30-c1: REFUSED — "the argument `x` to call to `Get` has a
// type that is not implicitly convertible to the target type (§5.1)" and
// "type argument `C3` does not satisfy the constraint `where E: IGet`"
// (§14.2).
//
// The EXPECTED VALUE is the witness's own: `Get(x: string): string` returns
// `x + "!"`, so `s` is `"x!"` and `s.Length` is 2 (MEASURED on the
// single-bound shape `where E: IGet<string>`, which the base also accepts:
// it prints `2`).
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           result_is_read_at_the_chosen_bound_spec_14_2) {
    JitResult r = runAot(programResultAtBound(
        "where E: IGet<int>, IGet<string>",
        "var s := e.Get(\"x\"); "
        "return s.Length.ToString();"));
    didNotCrash(r, 0, "2\n");
    assertNoLeak(r);
}

// fix-forward #10112 (review B1) — the same shape with the bound order
// REVERSED: the int call reaches `IGet<int>.Get` (the SECOND bound's own
// member) and its result is an `int`, so the int's own arithmetic applies.
//
// The verdict must not depend on which bound is written first: read at the
// FIRST bound the result is typed `string`, and `n + 1` does not apply to a
// `string`.
//
// MEASURED on the commit under review: REFUSED — `n` is typed `string`.
// MEASURED with the SEMA half of the fix alone: REFUSED by the BACKEND —
// "Both operands to a binary operator are not of the same type!" / "bezelc:
// codegen error: IR verification failed": the erased template's placeholder
// still carried the FIRST bound's result type (`string`), so `n + 1` was
// lowered on a `string`.
// MEASURED on r30-c1: REFUSED — a §5.1 argument diagnostic.
//
// The EXPECTED VALUE is the witness's own: `Get(x: int): int` returns
// `x + 1`, so `n` is 42 and `n + 1` is 43 (MEASURED on the single-bound
// shape `where E: IGet<int>`, which the base also accepts: it prints `43`).
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           result_is_read_at_the_chosen_bound_reversed_order_spec_14_2) {
    JitResult r = runAot(programResultAtBound(
        "where E: IGet<string>, IGet<int>",
        "var n := e.Get(41); "
        "return (n + 1).ToString();"));
    didNotCrash(r, 0, "43\n");
    assertNoLeak(r);
}

// fix-forward #10112 (review B1) — the RESULT read at the chosen bound also
// makes the ILL-TYPED use of it a REFUSAL: `e.Get("x")` is a `string` (the
// string bound's own member), so `var n: int := e.Get("x")` is a §5.1
// refusal.
//
// The refusal is the INITIALIZER's, not the call's: the string argument
// matches the string bound's own member, so the CALL is well-typed (§14.2)
// and only the assignment of a `string` to an `int` fails. The §14.2
// CONSTRAINT is satisfied too — `C3` conforms to BOTH instantiations — so no
// constraint diagnostic is expected.
//
// MEASURED on the commit under review: the result is typed `int` (the FIRST
// bound), the assignment is ADMITTED, and the program runs and prints a
// garbage value (a string pointer read as an `int`).
// MEASURED on r30-c1: REFUSED — "the argument `x` to call to `Get` has a
// type that is not implicitly convertible to the target type (§5.1)" and
// "type argument `C3` does not satisfy the constraint `where E: IGet`".
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           result_at_the_chosen_bound_rejects_the_wrong_target_type_spec_5_1) {
    JitResult r = runAot(programResultAtBound(
        "where E: IGet<int>, IGet<string>",
        "var n: int := e.Get(\"x\"); "
        "return n.ToString();"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(mentions(r, "the initializer for `n`"));
    BEZEL_EXPECT_TRUE(mentions(r, "not implicitly convertible"));
    // The §14.2 constraint IS satisfied — `C3` conforms to BOTH
    // instantiations — so the refusal is not the constraint check.
    BEZEL_EXPECT_FALSE(mentions(r, "does not satisfy the constraint"));
}

// fix-forward 2 #10112 (second review, BLOCKER 1) — the `?.` spelling reads
// the call's RESULT at the bound overload resolution chose, exactly as the
// `.` spelling does (§7.5, §14.2). `e?.Get("ab")` reaches
// `IGet<string>.Get` and is a `string?`, so assigning it to an `int?` is a
// §5.1 refusal at the INITIALIZER; the call itself and the §14.2 constraint
// are well-formed.
//
// MEASURED on 30405b77d (the first fix-forward): ADMITTED — the result was
// typed `int?` at the FIRST bound (`substituteNullCondMemberType` took the
// first bound with a `Get` member before the chosen bound was consulted), and
// the program ran and printed a string pointer read as an `int`.
// MEASURED on r30-c1: REFUSED, at the ARGUMENT (§5.1) and the constraint
// (§14.2) — hence the `does not satisfy` line below.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           nullcond_result_at_the_chosen_bound_rejects_the_wrong_target_type_spec_7_5) {
    JitResult r = runAot(programNullCondResultAtBound(
        "where E: IGet<int>, IGet<string>",
        "var a: int? := e?.Get(\"ab\"); "
        "return (a ?? 0).ToString();"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(mentions(r, "the initializer for `a`"));
    BEZEL_EXPECT_TRUE(mentions(r, "not implicitly convertible"));
    BEZEL_EXPECT_FALSE(mentions(r, "does not satisfy the constraint"));
}

// fix-forward 2 #10112 — the VALID `?.` spelling at the SECOND bound: the
// result is a `string?`, narrowed by the null test and assigned to a
// `string`. Expected: `ab!` for the live receiver, the empty string for
// `null`.
//
// MEASURED on 30405b77d: REFUSED — `a` was typed `int?`, so `s := a` was a
// §5.1 refusal. MEASURED on r30-c1: REFUSED (§5.1 argument, §14.2).
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           nullcond_string_result_is_read_at_the_second_bound_spec_7_5) {
    JitResult r = runAot(programNullCondResultAtBound(
        "where E: IGet<int>, IGet<string>",
        "var a := e?.Get(\"ab\"); "
        "var s: string := \"\"; "
        "if a <> null then s := a; end if; "
        "return s;"));
    didNotCrash(r, 0, "ab!|\n");
    assertNoLeak(r);
}

// fix-forward 2 #10112 — the REVERSED bound order: `e?.Get(4)` reaches the
// SECOND bound `IGet<int>.Get` and is an `int?`, so the narrowed `a + 1` is
// `int` arithmetic. Expected: 7 for the live receiver (4 + 2 + 1), 0 for
// `null`.
//
// MEASURED on 30405b77d: REFUSED — `a` was typed `string?`, and "`+`
// requires both operands to be `string`". MEASURED on r30-c1: REFUSED.
BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           nullcond_int_result_is_read_at_the_second_bound_reversed_order_spec_7_5) {
    JitResult r = runAot(programNullCondResultAtBound(
        "where E: IGet<string>, IGet<int>",
        "var a := e?.Get(4); "
        "var n: int := 0; "
        "if a <> null then n := a + 1; end if; "
        "return n.ToString();"));
    didNotCrash(r, 0, "7|0\n");
    assertNoLeak(r);
}

// fix-forward 2 #10112 (§14.2 / §11.2 / §7.5, v0.361) — the bounds name an
// interface that only INHERITS the member: `where E: IX<string>, IX<int>`
// with `interface IX<T>: IGet<T>` and `Get` declared in `IGet`. §14.2 puts
// the bound's members on `E`'s surface, and `IX<string>`'s members include
// the inherited `IGet<string>.Get` (§11.2: the mutating surface "are
// inherited from `ICollection<T>`"), so `e.Get("ab")` is `IGet<string>.Get`
// and `e.Get(5)` is `IGet<int>.Get` — in BOTH spellings, since §7.5's `?.`
// "performs the access" the `.` spelling performs.
//
// The backend selected the itab, the slot signature and the result at the
// bound only when the bound named the member's DECLARING interface; a bound
// naming `IX` was skipped, and the call ran the class's FIRST instantiation
// of `IGet` (`IGet<int>`) with a `string` argument.
// MEASURED on a3fc35a3b (30405b77d rebased onto r30-c1) plus this commit's
// sema half alone (the backend half absent): this program SEGVs (AddressSanitizer SEGV on unknown address 0x00000000000d); the
// forward bound order printed a garbage `int` (`105,3914180` for the
// `int`-result shape), and a `string` result failed IR verification
// ("GEP base pointer is not a vector or a vector of pointers").
// MEASURED on r30-c1: REFUSED — "the argument `x` to call to `Get` has a
// type that is not implicitly convertible to the target type (§5.1)".
namespace {
std::string programDerivedBoundBothSpellings() {
    return "module M10112FF3; "
           "public interface IGet<T>  method Get(x: T): T;  end IGet; "
           "public interface IX<T>: IGet<T>  method Tag(): int;  end IX; "
           "public class C3: IX<int>, IX<string> "
           "  public constructor() end constructor; "
           "  public method Get(x: int): int return x + 100; end Get; "
           "  public method Get(x: string): string return x + \"!\"; end Get; "
           "  public method Tag(): int return 0; end Tag; "
           "end C3; "
           "public class Prog "
           "  static method D<E>(e: E): string where E: IX<string>, IX<int> "
           "    return e.Get(\"ab\") + \",\" + e.Get(5).ToString(); "
           "  end D; "
           "  static method N<E>(e: E?): string where E: IX<string>, IX<int> "
           "    return (e?.Get(\"cd\") ?? \"-\") + \",\" + "
           "(e?.Get(7) ?? -1).ToString(); "
           "  end N; "
           "  public static method Main() "
           "    var last := \"\"; "
           "    for var i in 0..<200 do "
           "      using var a := new C3(); "
           "      last := D<C3>(a) + \"|\" + N<C3>(a) + \"|\" + N<C3>(null); "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Prog;";
}
}  // namespace

BEZEL_TEST(constraint_same_generic_interface_two_bounds_10112,
           inherited_member_is_dispatched_at_the_derived_bound_both_spellings_spec_14_2) {
    JitResult r = runAot(programDerivedBoundBothSpellings());
    didNotCrash(r, 0, "ab!,105|cd!,107|-,-1\n");
    assertNoLeak(r);
}
