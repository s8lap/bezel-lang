// fix #9979 (§12.7 / §17.4, §3.6 rule 2, v0.361) — an `as` OPERAND and an
// `as` TARGET reached through a CHAIN of generic declarations.
//
// THE DEFECT (#9979).  The two `as` joins — §17.4's "Degenerate value-type
// targets" (`checkDeferredAsTargetInstantiations`) and §12.7's "Value-typed
// operands" (`checkDeferredAsOperandInstantiations`) — pair a recorded
// obligation with `genericInstantiationSites_` by `(owner, param)`.  The
// obligation's owner is the INNER declaration (G) and the OUTER
// instantiation site's owner is the OUTER declaration (F), so through a
// CHAIN (`F<T>` calling `G<T>(v)` in its body) no pair ever matched; and
// the inner site `G<T>(v)` is skipped by the #3044 guard ("a substitution
// that is itself an unresolved bare type parameter cannot be judged here —
// its own instantiation sites will be"), so NO instantiation was judged.
//
// MEASURED on the R44 base (`r30-c1`):
//
//   * the `as` OPERAND chain (`kAsOperandChain` below) COMPILED CLEAN and
//     ran with a degraded lowering — the cast's local degraded to a
//     zero-initialised value and the program printed `-1`;
//   * the `as` TARGET chain (`kAsTargetChain` below) COMPILED CLEAN and the
//     `x as ()` — the very form §17.4 rejects as uninformative — was lowered
//     to a null.
//
// §3.6 rule 2 (v0.361) decides it: a requirement "carried by a body's use
// of a type parameter … belongs to the declaration that declares the
// parameter and is checked at that declaration's instantiations", and where
// a declaration forms an instantiation at a type argument that is a type
// parameter in scope, the requirement "is decided not at that site but at
// the instantiations the declaration's own instantiations form by
// substitution … through any chain of such declarations, the diagnostic
// landing at the first site whose argument decides the requirement and
// naming the chain."
//
// THE FIX.  The chain walk R43's `a10e34b99` added for the `with` source
// (§9.5) — `propagateTypeParamChains` — now also forwards the two `as`
// obligations, so the SAME joins judge them at the OUTER instantiation.
//
// THE ROWS.  Every row below is RED on the base (with the src files
// reverted and `--no-results-cache`): the chain programs COMPILE CLEAN on
// the base, so `!r.ran` fails and no diagnostic is found.
//
// The ADMITTING TWIN of each shape — the same chain with a substitution the
// rule admits — is NOT a gtest row: it is green on the base AND on the fix,
// so it pins nothing as a regression test (lane contract §7).  It is filed
// as a corpus candidate instead:
//   /var/tmp/bezel-scratch/r44-m15-9979/probes/corpus-candidates/
//     as_operand_chain_admitting_twin.bzl
//     as_target_chain_admitting_twin.bzl

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot — AOT harness
#include "test_harness.hpp"

#include <regex>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The line of the diagnostic whose text contains `needle`.  `runAot` packs a
// genuine rejection's whole captured stderr into ONE Diagnostic at
// SourceLocation{0,0}, so the line is read back out of the message TEXT
// (the `<path>:<line>:<col>:` prefix the driver prints).
int diagnosticLineFor(const JitResult& r, const std::string& needle) {
    static const std::regex kLoc(R"(:(\d+):(\d+):)");
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t start = 0;
        while (start <= d.message.size()) {
            const std::size_t nl = d.message.find('\n', start);
            const std::string text = d.message.substr(
                start, nl == std::string::npos ? std::string::npos : nl - start);
            if (text.find(needle) != std::string::npos) {
                std::smatch m;
                if (std::regex_search(text, m, kLoc))
                    return std::stoi(m[1].str());
                return 0;
            }
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    }
    return 0;
}

// ---------------------------------------------------------------------------
// The issue's literal repro, the `as` OPERAND half: `G<T>` casts its own
// parameter to the reference target `IShape`, and `F<T>` calls `G<T>(v)`.
// §12.7: "where the operand's type at the instantiation is a value type …
// `as` against a reference target is rejected at the instantiation site
// whatever the answer, since a true answer would be the implicit box".
//
//   line  5:  var s := v as IShape;      <- the obligation
//   line 10:  return G<T>(v);            <- the chain's link
//   line 13:  Console.WriteLine(F<int>(7));   <- the OUTER instantiation
// ---------------------------------------------------------------------------
const char* kAsOperandChain =
    "module M;\n"
    "public interface IShape method Area(): int; end IShape;\n"
    "public class Program\n"
    "  public static method G<T>(v: T): int\n"
    "    var s := v as IShape;\n"
    "    if s <> null then return s.Area(); end;\n"
    "    return -1;\n"
    "  end G;\n"
    "  public static method F<T>(v: T): int\n"
    "    return G<T>(v);\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(F<int>(7));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape at TWO links (`F<T>` -> `H<T>` -> `G<T>`): the chain names
// every link, the outer one first.
//
//   line  5:  var s := v as IShape;      <- the obligation
//   line 10:  return G<T>(v);            <- the inner link
//   line 13:  return H<T>(v);            <- the outer link
//   line 16:  Console.WriteLine(F<int>(7));   <- the OUTER instantiation
const char* kAsOperandChainTwoLinks =
    "module M;\n"
    "public interface IShape method Area(): int; end IShape;\n"
    "public class Program\n"
    "  public static method G<T>(v: T): int\n"
    "    var s := v as IShape;\n"
    "    if s <> null then return s.Area(); end;\n"
    "    return -1;\n"
    "  end G;\n"
    "  public static method H<T>(v: T): int\n"
    "    return G<T>(v);\n"
    "  end H;\n"
    "  public static method F<T>(v: T): int\n"
    "    return H<T>(v);\n"
    "  end F;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(F<int>(7));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// ---------------------------------------------------------------------------
// The issue's literal repro, the `as` TARGET half: `TryG<T>` casts an
// `Object` to its own parameter, and `TryF<T>` calls `TryG<T>(o)`.  §17.4:
// "`as` requires its result type `T?` to exist and to be informative … When
// the target is a generic type parameter, the check applies per
// instantiation (§3.6 rule 2): `x as T` at an inline-array or unit
// substitution is rejected at the instantiation site."
//
//   line  6:  var r := o as T;                <- the obligation
//   line 11:  return TryG<T>(o);              <- the chain's link
//   line 15:  var n := p.TryF<()>(new C());   <- the OUTER instantiation
// ---------------------------------------------------------------------------
const char* kAsTargetChain =
    "module M;\n"
    "public class C\n"
    "end C;\n"
    "public class Program\n"
    "  public method TryG<T>(o: Object): int\n"
    "    var r := o as T;\n"
    "    if r = null then return 0; end;\n"
    "    return 1;\n"
    "  end TryG;\n"
    "  public method TryF<T>(o: Object): int\n"
    "    return TryG<T>(o);\n"
    "  end TryF;\n"
    "  public static method Main(): int\n"
    "    var p := new Program();\n"
    "    var n := p.TryF<()>(new C());\n"
    "    Console.WriteLine(n);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

} // namespace

// ---------------------------------------------------------------------------
// (1) The `as` OPERAND through a chain.  §12.7 + §3.6 rule 2: at
// `F<int>(7)` the operand's substituted type is the VALUE type `int`, and a
// value-typed operand cannot be tested with `as` against a reference target
// — so the instantiation is rejected AT ITS SITE (line 13), naming the
// chain (the obligation at line 5, reached through the generic
// instantiation at line 10).
//
// RED on the base: the program COMPILES CLEAN (and runs, printing `-1`).
// ---------------------------------------------------------------------------
BEZEL_TEST(as_type_param_chain_9979,
           an_as_operand_reached_through_a_generic_chain_is_rejected_at_the_chains_instantiation_12_7) {
    auto r = runAot(kAsOperandChain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is used as an `as` OPERAND against the reference target "
           "`IShape` in the generic body (line 5, reached through the "
           "generic instantiation at line 10)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "rejected at the instantiation site (\xC2\xA7""3.6 rule 2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "an operand whose declared type is a value type cannot be tested "
           "with `as` against a reference target"));
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "is used as an `as` OPERAND"), 13);
}

// ---------------------------------------------------------------------------
// (2) The same shape through TWO links (`F<T>` -> `H<T>` -> `G<T>`).  The
// diagnostic still lands at the OUTER instantiation (line 16) and names
// EVERY link of the chain.
//
// RED on the base: the program COMPILES CLEAN.
// ---------------------------------------------------------------------------
BEZEL_TEST(as_type_param_chain_9979,
           an_as_operand_reached_through_a_two_link_generic_chain_names_every_link_12_7) {
    auto r = runAot(kAsOperandChainTwoLinks);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "in the generic body (line 5, reached through the generic "
           "instantiation at line 13, reached through the generic "
           "instantiation at line 10)"));
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "is used as an `as` OPERAND"), 16);
}

// ---------------------------------------------------------------------------
// (3) The `as` TARGET through a chain.  §17.4 + §3.6 rule 2: at
// `p.TryF<()>(new C())` the substituted type is the UNIT type, and `as`
// requires its result type to exist and to be informative — so the
// instantiation is rejected AT ITS SITE (line 15), naming the chain (the
// obligation at line 6, reached through the generic instantiation at
// line 11).
//
// RED on the base: the program COMPILES CLEAN (and the `x as ()` is
// lowered to a null).
// ---------------------------------------------------------------------------
BEZEL_TEST(as_type_param_chain_9979,
           an_as_target_reached_through_a_generic_chain_is_rejected_at_the_chains_instantiation_17_4) {
    auto r = runAot(kAsTargetChain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "is used as an `as` target in the generic body (line 6, reached "
           "through the generic instantiation at line 11)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "rejected at the instantiation site (\xC2\xA7""3.6 rule 2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`as` requires its result type `T?` to exist and to be "
           "informative (\xC2\xA7""17.4), and the unit target `()` has "
           "exactly one value"));
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "is used as an `as` target"), 15);
}
