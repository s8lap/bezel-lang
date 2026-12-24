// fix #10896 (§30.14 / §9.7, v0.376): a nested sendability path is printed
// with a SEPARATOR between its steps.
//
// §30.14 (sendable types) and §3.6 rule 4: "A failed derived-property
// constraint is diagnosed at the instantiation site naming the constraint,
// the offending type argument, and the structural reason as a COMPONENT
// PATH — for `sendable`, the failing §30.14 rule and the field/element chain
// that violates it." A component path is a CHAIN: a record whose field is a
// record whose field is a class is three steps, and the message must read as
// a chain.
//
// THE DEFECT. The two steps of the nested path were appended with no
// separator at all, so the chain ran together into one word: "…field `I` has
// record type `Inner` that is not sendablefield `K` has class type `Klass`
// (§9.7 borrow-bearing record)". The rest of the chain's arms already use
// ": " (the choice payload's arm, the element-record arm, the class arm's own
// prefix), so the nested record arm and the nested owned-class arm were the
// two that did not.
//
// The refusal itself is right; only its TEXT changed. The first row below is
// red on the base; the second is the BOUNDARY the fix must not cross (a
// one-step path), which is green on the base and red under the wrong fix the
// row names.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

void expectRefused(const JitResult& r, const std::vector<const char*>& needles) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) {
            bool all = true;
            for (const char* n : needles)
                if (d.message.find(n) == std::string::npos) all = false;
            if (all) found = true;
        }
    if (!found) std::cout << diagnosticText(r);
    BEZEL_EXPECT_TRUE(found);
}

// The chain: a record whose field is a record whose field is a class.
const char* const kNestedChain =
    "module M;\n"
    "public class Klass\n"
    "end Klass;\n"
    "public record Inner(K: Klass);\n"
    "public record Outer(I: Inner);\n"
    "public class C\n"
    "  public static method Need<X>(x: X): int where X: sendable => 7;\n"
    "  public static method Main(): int\n"
    "    using var k := new Klass();\n"
    "    Console.WriteLine(Need(new Outer(new Inner(k))));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

}  // namespace

// The two steps of the chain are separated, so the message reads as a chain.
BEZEL_TEST(diagnostic_sendable_path_separator_10896,
           a_nested_sendability_path_is_printed_with_a_separator_spec_30_14) {
    expectRefused(runAot(kNestedChain),
                  {"field `I` has record type `Inner` that is not sendable: "
                   "field `K` has class type `Klass`"});
}

// THE BOUNDARY THE FIX MUST NOT CROSS. A ONE-step path is unchanged: the
// separator belongs BETWEEN two steps, so a path with no second step must not
// grow a trailing ": ".
// RED under a plausible wrong fix: one that appends the separator
// unconditionally (the message would end "…that is not sendable: ").
BEZEL_TEST(diagnostic_sendable_path_separator_10896,
           a_one_step_sendability_path_is_unchanged_spec_30_14) {
    expectRefused(
        runAot("module M;\n"
               "public class Klass\n"
               "end Klass;\n"
               "public record Inner(K: Klass);\n"
               "public class C\n"
               "  public static method Need<X>(x: X): int where X: sendable => 7;\n"
               "  public static method Main(): int\n"
               "    using var k := new Klass();\n"
               "    Console.WriteLine(Need(new Inner(k)));\n"
               "    return 0;\n"
               "  end Main;\n"
               "end C;\n"),
        {"field `K` has class type `Klass`"});
}
