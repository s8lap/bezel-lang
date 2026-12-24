// fix #10702 (§11.6 / §14.1, v0.376): a nested type's `where` clause that
// names the ENCLOSING type's type parameter is refused with the §11.6
// diagnostic — the same one the FIELD site already used.
//
// §11.6 *Nested types of a generic type* (v0.376): "The enclosing type's type
// parameters are therefore not in scope in a nested type's declaration — its
// base list, `where` clauses, fields, member signatures and bodies, and those
// of the types nested in it. A reference to one is a compile error NAMING THIS
// RULE, whatever else holds the name: the parameter is found at its type's
// link of §2.7's *Through nesting* chain (rule 1), where it ends the lookup
// for its name although it cannot be used there, so a same-named module
// declaration or import is not reached by the bare name …; the remedy is a
// type parameter of the nested type's own."
//
// THE DEFECT. The `where` clause is one of the sites the rule names, and the
// rule says the error must NAME IT. The clause site said "unresolved type
// name `E`" — wrong twice over: the name IS resolved (to the enclosing
// type's parameter, which is then out of scope there), and the message named
// no rule and no remedy. The field site of the very same rule already said
// §11.6.
//
// The corpus case `s11_6_9703` (the where-clause site) states the §11.6
// wording, and the compiler's wording did not match it.
//
// Round 2 (the review's finding C): the message named the IMMEDIATE
// enclosing type, which is not always the type that DECLARES the parameter
// — §11.6 finds the parameter "at its type's link of §2.7's *Through
// nesting* chain (rule 1)". The two rows below are red on the round-1 tip.
//
// Every row below is red on the base.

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

// A nested type whose `where` clause names the enclosing type's parameter.
const char* const kWhereClause =
    "module Conf;\n"
    "public class Outer<E>\n"
    "  public class Inner where E: class\n"
    "    public constructor() end constructor;\n"
    "  end Inner;\n"
    "end Outer;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same rule at the FIELD site — the site that already named it.
const char* const kFieldSite =
    "module Conf;\n"
    "public class Outer<E>\n"
    "  public class Inner\n"
    "    private _x: E? := null;\n"
    "    public constructor() end constructor;\n"
    "  end Inner;\n"
    "end Outer;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The DEEPER nesting: the parameter named is `Outer`'s, and `Inner` (the
// immediate enclosing type) declares none — so the message must name the
// type that DECLARES the parameter, not the immediate enclosing type.
// §11.6: the parameter "is found at its type's link of §2.7's *Through
// nesting* chain (rule 1)".
const char* const kDeepWhereClause =
    "module Conf;\n"
    "public class Outer<T>\n"
    "  public class Inner<U>\n"
    "    public class Deep where T: class\n"
    "      public constructor() end constructor;\n"
    "    end Deep;\n"
    "  end Inner;\n"
    "end Outer;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same deeper nesting at the FIELD site — the same rule, the same owner.
const char* const kDeepFieldSite =
    "module Conf;\n"
    "public class Outer<T>\n"
    "  public class Inner<U>\n"
    "    public class Deep\n"
    "      private _x: T? := null;\n"
    "      public constructor() end constructor;\n"
    "    end Deep;\n"
    "  end Inner;\n"
    "end Outer;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The first ERROR diagnostic's message, or "" when there is none.
std::string firstError(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) return d.message;
    return std::string();
}

// The rule's OWN sentence — everything up to and including the revision
// stamp, i.e. the part that comes BEFORE the remedy (a field's remedy is
// not a `where` clause's, so the two sites' remedies differ).
//
// The AOT oracle carries the whole driver stderr line in the diagnostic's
// message, so the line's location prefix ("<path>:<line>:<col>: ") comes
// first; the rule's sentence starts at the message's own first word.
std::string ruleSentence(const std::string& raw) {
    std::string m = raw;
    auto b = m.find("nested type `");
    if (b != std::string::npos) m = m.substr(b);
    const std::string kEnd = " (§11.6 / §14.1, v0.376).";
    auto p = m.find(kEnd);
    if (p == std::string::npos) return m;
    return m.substr(0, p + kEnd.size());
}

}  // namespace

// The `where` clause site names §11.6, and says what to do about it.
BEZEL_TEST(diagnostic_nested_where_clause_10702,
           a_nested_where_clause_naming_the_enclosing_parameter_names_the_rule_spec_11_6) {
    expectRefused(runAot(kWhereClause),
                  {"nested type `Inner` references type parameter `E`",
                   "may not use the enclosing type's type parameters", "11.6"});
}

// ONE rule, ONE sentence: the two sites of §11.6 say the SAME thing. The
// clause site and the field site differ only in the REMEDY that follows
// (a field's remedy is not a `where` clause's), so the rule's own sentence
// must be the same text at both sites.
//
// RED on the base: the clause site said "unresolved type name `E`" and the
// field site said "nested type `Inner` references type parameter `E` of its
// enclosing type `Outer.1` — a nested type may not use the enclosing type's
// type parameters (§11.6 / §14.1, v0.314)." — two different sentences, and
// the same rule, refused two different ways.
BEZEL_TEST(diagnostic_nested_where_clause_10702,
           the_where_clause_site_and_the_field_site_agree_spec_11_6) {
    auto w = runAot(kWhereClause);
    auto f = runAot(kFieldSite);
    BEZEL_EXPECT_FALSE(w.ran);
    BEZEL_EXPECT_FALSE(f.ran);
    // The STRONG claim, not the bare `.ran`: the driver REJECTED both
    // programs (a real `<path>:<line>:<col>: ` location in the message),
    // and neither of them crashed, hung or tripped the sanitizer
    // (tests/support/aot_result_asserts.hpp).
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(w));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(f));
    const std::string ws = ruleSentence(firstError(w));
    const std::string fs = ruleSentence(firstError(f));
    if (ws != fs)
        std::cout << "clause site: " << ws << "\nfield site:  " << fs << "\n";
    BEZEL_EXPECT_FALSE(ws.empty());
    BEZEL_EXPECT_TRUE(ws == fs);
}

// The OWNER named is the type that DECLARES the parameter — not the
// immediate enclosing type. `Deep`'s clause names `Outer`'s `T`, and
// `Inner` (the immediate enclosing type) declares `U`.
//
// RED on the base (and on the tip without this fix): the message named the
// immediate enclosing type (`Outer.1.Inner.1`), which declares no `T` at
// all — a false sentence.
BEZEL_TEST(diagnostic_nested_where_clause_10702,
           the_clause_site_names_the_type_that_declares_the_parameter_spec_11_6) {
    expectRefused(runAot(kDeepWhereClause),
                  {"nested type `Deep` references type parameter `T` of its "
                   "enclosing type `Outer.1`"});
}

// The SAME rule at the FIELD site: the same owner, the same sentence.
BEZEL_TEST(diagnostic_nested_where_clause_10702,
           the_field_site_names_the_type_that_declares_the_parameter_spec_11_6) {
    expectRefused(runAot(kDeepFieldSite),
                  {"nested type `Deep` references type parameter `T` of its "
                   "enclosing type `Outer.1`"});
}

// THE BOUNDARY, as a conformance-corpus candidate rather than a gtest row:
// a `where` clause naming an identifier that binds NOTHING is still an
// unresolved name — §11.6's rule is about the ENCLOSING type's parameters,
// and a name that reaches no parameter at all is §26.4's ordinary
// unresolved-name error. The candidate is left in the lane's probe directory
// under `corpus-candidates/` for the harvest lane (CLAUDE.md: a control a
// spec sentence decides goes to the corpus, not to the gtest suite).
//
//   module Conf;
//   public class Outer<E>
//     public class Inner where T: class
//       public constructor() end constructor;
//     end Inner;
//   end Outer;
//
// RED under a plausible wrong fix: one that reports §11.6 for EVERY clause
// that names no own parameter (here it would name the enclosing type, which
// has no such parameter).
