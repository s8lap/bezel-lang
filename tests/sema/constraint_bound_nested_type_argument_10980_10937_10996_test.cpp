// Regression tests for #10980, #10937 and #10996: a §14.2 bound read at the
// instantiation site must have the declaration's TYPE ARGUMENTS substituted
// into it at EVERY depth, ONCE and all at the same time, and only then is the
// ordinary conformance question asked.
//
// Spec §14.2 (v0.376), *Type-parameter bounds* and *Interface conformance*:
// "The check runs at instantiation, after both parameters are substituted";
// §14.1 (v0.376), *Instantiation and its site*: "An instantiation of a
// generic declaration is the constructed type or constructed member obtained
// by substituting type arguments for its type parameters". A parameter is
// compared with the type it names BY IDENTITY, never by the NAME it happens
// to share with a parameter of another declaration.
//
// ── #10980 ───────────────────────────────────────────────────────────────────
//
// `where T: IA<Bo<T>>` — the constraint's own parameter is NESTED inside the
// bound's type argument. The §14.2 walk substituted the candidate only where
// the bound's argument was the BARE parameter (`if (isBoundParamMarker(bArg))
// bArg = arg;`), so the nested occurrence was compared as the still-open
// parameter (`Bo<T>` against `Bo<C>`) and the program was REFUSED — although
// `C` lists `IA<Bo<C>>` (§14.2 rule 1) and therefore conforms.
//
// ── #10937 ───────────────────────────────────────────────────────────────────
//
// `class Node<T, S> where S: Node<T, S>` — the bound names the declaration
// being checked. The bound is read at the INSTANTIATION `Node<int, Leaf>`,
// so it is `Node<int, Leaf>` there, and `Leaf` derives from exactly that
// class. The deferred discharge read the bound UNSUBSTITUTED (`Node<T, S>`)
// and compared `Leaf` against the OPEN declaration, so the program was
// REFUSED.
//
// ── #10996 ───────────────────────────────────────────────────────────────────
//
// `RB<RB<T>>` against `where Q: IComparable<Q>` where the CALLER's type
// parameter has the same NAME as `RB`'s own. The walk's #5086 substitution
// rewrote the candidate's instantiation arguments BY NAME, so it rewrote the
// CALLER's `T` (not `RB`'s) and compared `RB<RB<T>>` with `RB<RB<RB<T>>>>` —
// the program was REFUSED although `RB<RB<T>>` lists
// `IComparable<RB<RB<T>>>` (§14.2 rule 2).
//
// Every row below is RED on the base (the base refuses the program) and GREEN
// with the fix. The programs that must STAY refused — the same shapes with
// one type changed — are in the lane's probe matrix, not here: a row that is
// green on the base pins nothing.
//
// per §14.1, §14.2, §11.2, v0.376, #10980, #10937, #10996

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
// LSan prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer, LeakSanitizer nor the runtime's over-release
// check fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    // The forced-ASan leg counts the leaks too: LeakSanitizer prints a
    // SUMMARY line only when it finds one, so "no summary" is zero leaked
    // allocations and zero leaked bytes.
    assertNoLeak(r);
}

}  // namespace

// ── #10980: THE ISSUE'S OWN REPRO ───────────────────────────────────────────
//
// `where T: IA<Bo<T>>`: the constraint's own parameter is nested inside the
// bound's type argument. At `T := C` the bound is `IA<Bo<C>>`, and `C` lists
// it (§14.2 rule 1). The call through the bound runs `C`'s own method — the
// body calls `x.G(a)`, so the output pins the RIGHT method (3), not merely
// the program's acceptance.
//
// Pre-fix: refused with "type argument `C` does not satisfy the constraint
// `where T: IA<Bo<T>>` (§14.2)".
BEZEL_TEST(constraint_bound_nested_type_argument_10980_10937_10996,
           issue_10980_nested_parameter_in_the_bound_is_admitted) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "interface IA<T>\n"
        "  method G(x: T): int;\n"
        "end IA;\n"
        "class Bo<T>\n"
        "end Bo;\n"
        "class C: IA<Bo<C>>\n"
        "  public method G(x: Bo<C>): int => 3;\n"
        "end C;\n"
        "public class Program\n"
        "  static method H<T>(x: T, a: Bo<T>): int where T: IA<Bo<T>> => x.G(a);\n"
        "  public static method Main(): int\n"
        "    using var c := new C();\n"
        "    using var a := new Bo<C>();\n"
        "    Console.WriteLine(H(c, a));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, "3\n");
}

// ── #10980: THE SAME SHAPE AT THE TYPE-NAMING SITE ──────────────────────────
//
// The other §14.2 site: the bound is checked when the TYPE is named, not
// when a method is called. `class Holder<T> where T: IA<Bo<T>>` named
// `Holder<C>` — the bound at that naming is `IA<Bo<C>>` (§14.1), which `C`
// lists.
//
// Pre-fix: refused at the naming with the same §14.2 message.
BEZEL_TEST(constraint_bound_nested_type_argument_10980_10937_10996,
           issue_10980_nested_parameter_at_the_type_naming_site) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "interface IA<T>\n"
        "  method G(x: T): int;\n"
        "end IA;\n"
        "class Bo<T>\n"
        "end Bo;\n"
        "class C: IA<Bo<C>>\n"
        "  public method G(x: Bo<C>): int => 3;\n"
        "end C;\n"
        "class Holder<T> where T: IA<Bo<T>>\n"
        "  public V: T;\n"
        "  public constructor(v: T) V := v; end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var c := new C();\n"
        "    using var h := new Holder<C>(c);\n"
        "    using var a := new Bo<C>();\n"
        "    Console.WriteLine(h.V.G(a));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, "3\n");
}

// ── #10937: THE ISSUE'S OWN REPRO ───────────────────────────────────────────
//
// `class Node<T, S> where S: Node<T, S>` with `class Leaf: Node<int, Leaf>`.
// At the instantiation `Node<int, Leaf>` the bound is `Node<int, Leaf>`, and
// `Leaf` derives from exactly that class (§14.2 rule 1: a class bound admits
// the class itself and its descendants).
//
// Pre-fix: refused with "type argument `Leaf` does not satisfy the constraint
// `where S: Node<T, S>` (§14.2)" — at the DECLARATION's own `where` clause.
BEZEL_TEST(constraint_bound_nested_type_argument_10980_10937_10996,
           issue_10937_self_referential_class_bound_is_admitted) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "class Node<T, S> where S: Node<T, S>\n"
        "  public N: S?;\n"
        "  public V: T?;\n"
        "end Node;\n"
        "class Leaf: Node<int, Leaf>\n"
        "end Leaf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var a := new Leaf();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, "ok\n");
}

// ── #10937: THE INTERFACE FORM ──────────────────────────────────────────────
//
// The same shape with an INTERFACE bound: `interface INode<T, S> where S:
// INode<T, S>` and `interface ILeaf: INode<int, ILeaf>`. §14.2 rule 3: an
// interface conforms to an interface that has it in its extension chain.
//
// Pre-fix: refused with the same §14.2 message.
BEZEL_TEST(constraint_bound_nested_type_argument_10980_10937_10996,
           issue_10937_self_referential_interface_bound_is_admitted) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "interface INode<T, S> where S: INode<T, S>\n"
        "end INode;\n"
        "interface ILeaf: INode<int, ILeaf>\n"
        "end ILeaf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, "ok\n");
}

// ── #10996: THE ISSUE'S OWN REPRO ───────────────────────────────────────────
//
// `RB<RB<T>>` against `where Q: IComparable<Q>`, with the CALLER's type
// parameter named `T` — the same NAME as `RB`'s own. The two `Bad`/`Good`
// methods differ only in the NAME of their type parameter, so both must be
// admitted and both must run `RB`'s own `CompareTo` (the output pins the
// value: 5 - 4 = 1).
//
// Pre-fix: `Bad<T>` was refused with "type argument `RB<RB<T>>` does not
// satisfy the constraint `where Q: IComparable<Q>` (§14.2)".
BEZEL_TEST(constraint_bound_nested_type_argument_10980_10937_10996,
           issue_10996_callers_parameter_sharing_the_callees_name) {
    auto r = runAot(
        "module P;\n"
        "public record RB<T>(lead: T, v: int): IComparable<RB<T>>\n"
        "  public method CompareTo(other: RB<T>): int => this.v - other.v;\n"
        "end RB;\n"
        "public class F\n"
        "  public static method Use<Q>(a: Q, b: Q): int where Q: IComparable<Q> => a.CompareTo(b);\n"
        "  public static method Bad<T>(p: T): int => Use(new RB<RB<T>>(new RB<T>(p, 0), 5), new RB<RB<T>>(new RB<T>(p, 0), 4));\n"
        "  public static method Good<Z>(p: Z): int => Use(new RB<RB<Z>>(new RB<Z>(p, 0), 5), new RB<RB<Z>>(new RB<Z>(p, 0), 4));\n"
        "end F;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(F.Good<long>(1L).ToString());\n"
        "    Console.WriteLine(F.Bad<long>(1L).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, "1\n1\n");
}

// The admitting twin of the row above — the same shape with the caller's
// parameter spelled `Z`, the spelling that already worked — is GREEN on the
// base, so it is not a gtest row (lane contract §7: "a program that is green
// on both arms is not a gtest row"). It lives in the lane's probe directory
// under `corpus-candidates/`, with the spec sentence that decides it, for the
// harvest lane to turn into a corpus case.
