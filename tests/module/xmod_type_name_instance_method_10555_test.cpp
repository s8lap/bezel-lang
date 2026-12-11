// Spec-derived regression test for issue #10555 — a module-QUALIFIED type
// chain's INSTANCE method (`LibX.Pt.Len()`) compiled with NO diagnostic, and
// the statement then emitted NOTHING.
//
// SPEC §26.5 rule 2 (v0.361): "Through a type name (§2.7 rule 1) the chain
// resolves against the type's nested types, enum constants and static
// members, declared or inherited — and a call or read `T.M` that none of
// them supplies names no member and is the same compile error: an instance
// method of the name does not supply it, there being no receiver, and an
// extension does not, extensions having no static-invocation form (rule 4)."
//
// SPEC §2.7 rule 1 (v0.361): a chain that NAMES A TYPE resolves against the
// type's members — "If it resolves to a *type* (a class, an interface, a
// record, an enum, a choice, a type parameter), the chain is member access on
// that type". §2.2: the module qualification is "an additional *qualifier*,
// not a rename" — so `LibX.Pt` names the imported record's TYPE exactly as
// `Pt` does, and the rule that governs a type name governs it.
//
// SPEC §27.6 *No unbound instance-method reference* (v0.361): "over an
// instance METHOD of `T` it names no member, there being no receiver, and is
// §26.5's compile error at the name — `var f := Array<int>.Sort;` and
// `Array<int>.Sort(a)` alike. Where `T` declares both a static member and an
// instance method named `M`, `T.M` therefore reads the static member."
//
// MEASURED on the base r30-c1 (`57bd9c7d3`) with `bezelc -c`:
// `LibX.Pt.Len()` compiled with exit 0 and only the #3079 "failed to lower"
// warning, so the statement emitted NOTHING — while the UNQUALIFIED twin
// (`Pt.Len()`) was already refused by the #8360 check. The qualification
// changed the verdict, and the admitted side was the wrong one.
//
// The SECOND row is the mixed static+instance overload set reached through
// the same module-qualified chain (`LibY.K.F("abc")`) — the shape reviewer
// rev-m70-ff1 note 2 measured as still admitted ("the receiverIsTypeName
// path is not taken"). §27.6: "Where `T` declares both a static member and
// an instance method named `M`, `T.M` therefore reads the static member" — so
// the call resolves against the STATIC overloads only, and an argument that
// fits the INSTANCE overload selects nothing: the ordinary §22.6 resolution
// reports the static overload that does not fit.
//
// The harness is `bezel::test::runAotModules` — the multi-module AOT oracle
// (#6379): the same run half `runAot` uses and the same forked compile half,
// so a two-module program is judged by exactly the rule a one-module program
// is. `ran == false` on a REJECT, with the driver's own captured stderr in
// `r.diagnostics`.
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The dependency — the issue's repro, VERBATIM (issue #10555's body).
const char* kLibPt =
    "module LibXPt;\n"
    "public record Pt(X: int)\n"
    "  public static method Orig(): Pt => new Pt(0);\n"
    "  public method Len(): int => X;\n"
    "end Pt;\n";

// The importer — the issue's repro, VERBATIM.
const char* kAppPt =
    "module AppPt;\n"
    "import LibXPt;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(LibXPt.Pt.Len());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL — the STATIC member reached through the same module-qualified
// chain. §26.5 rule 2's own list reaches "static members, declared or
// inherited", so this stays admitted, and it PRINTS — which is the positive
// control that shows the chain itself resolves (the defect is the instance
// method, not the qualification).
const char* kAppPtOk =
    "module AppPt;\n"
    "import LibXPt;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(LibXPt.Pt.Orig().X);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The MIXED overload set (an INSTANCE overload and a STATIC overload of the
// SAME name) in an IMPORTED class, read through the module-qualified chain.
//
// The instance overload is declared FIRST: §27.6's sentence carries no
// declaration-order clause, so the verdict must not depend on the order the
// two overloads are written in.
const char* kLibMixed =
    "module LibYMixed;\n"
    "public class K\n"
    "  public method F(s: string): int => s.Length;\n"
    "  public static method F(x: int): int => x + 10;\n"
    "end K;\n";

// The argument fits the INSTANCE overload, not the static one — the shape
// reviewer rev-m70-ff1 note 2 measured as still admitted.
const char* kAppMixed =
    "module AppYMixed;\n"
    "import LibYMixed;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(LibYMixed.K.F(\"abc\"));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The rejection every RAISE row below asserts: the driver rejected the
// program at compile time (a real source location — not a crash, a timeout
// or a signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text.
bool rejectedWith(const std::vector<ModuleSource>& modules,
                  const std::string& entry,
                  const std::vector<std::string>& needles) {
    JitResult r = runAotModules(modules, entry);
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const auto& n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

}  // namespace

// §26.5 rule 2 / §27.6 (v0.361): the issue's repro — the INSTANCE method of
// an IMPORTED record reached through the MODULE-QUALIFIED type chain. The
// base compiled it with no diagnostic, and the statement emitted NOTHING.
//
// The needles: the access as named, the member kind, §26.5 rule 2 and §27.6
// (the formation that does NOT apply to a method).
BEZEL_TEST(xmod_type_name_instance_method_10555,
           module_qualified_type_chain_instance_method_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        {ModuleSource{"LibXPt", kLibPt}, ModuleSource{"AppPt", kAppPt}},
        "AppPt",
        {"cannot access `Pt.Len` through a type name",
         "is an instance method",
         "through a type name only static members are accessed",
         "26.5 rule 2",
         "27.6"}));
}

// §27.6 (v0.361) / §26.5 rule 2: the MIXED static+instance overload set
// reached through the same module-qualified chain, with an argument that
// fits the INSTANCE overload. §27.6: "Where `T` declares both a static member
// and an instance method named `M`, `T.M` therefore reads the static
// member" — so the STATIC overloads are the candidates, and the ordinary
// §22.6 resolution reports the static overload that does not fit.
//
// RED on the compiler this fix repairs: the program COMPILED there, and the
// call lowered to NOTHING (stdlib §2.1's #3079 warning) — a silently wrong
// program, not a diagnostic.
BEZEL_TEST(xmod_type_name_instance_method_10555,
           module_qualified_mixed_overload_instance_argument_is_rejected_spec_27_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        {ModuleSource{"LibYMixed", kLibMixed},
         ModuleSource{"AppYMixed", kAppMixed}},
        "AppYMixed",
        {"not implicitly convertible to the target type", "5.1"}));
}

// BOUNDARY CONTROL (the suite's one): the STATIC member reached through the
// SAME module-qualified chain — §26.5 rule 2's own list reaches "static
// members, declared or inherited", so it stays admitted AND RUNS, and it
// PRINTS (0), which is the positive control that shows the chain itself
// resolves: the defect is the instance method, not the qualification.
//
// RED under a plausible wrong fix: one that refuses every member reached
// through a module-qualified type name.
BEZEL_TEST(xmod_type_name_instance_method_10555,
           module_qualified_type_chain_static_member_stays_admitted_spec_26_5) {
    JitResult r = runAotModules({ModuleSource{"LibXPt", kLibPt},
                                  ModuleSource{"AppPt", kAppPtOk}},
                                 "AppPt");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
}
