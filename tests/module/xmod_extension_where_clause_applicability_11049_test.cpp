// fix #11049 (§26.4 / §26.5.1 / §12.9 / §14.2 / §2.8.2, v0.376) — an
// IMPORTED extension block whose `where` clause the receiver does NOT satisfy
// must not block the call.
//
// THE DEFECT. A library module declares
//
//     public interface IG<T>  { method G(): T; end IG; }
//     public class Bx<T>      { ... }
//     public extension Bx<T> where T: IG<string>
//       public method Ext(a: T): string => "generic";
//     end;
//     public extension Object
//       public method Ext(a: Object): string => "object";
//     end;
//
// and an importer calls `b.Ext(z)` on a `Bx<Z>` whose `Z` implements
// `IG<int>`. §26.4: "A `where` clause on the block constrains which
// instantiations of the extended type the extension applies to." §26.5.1:
// specificity ranks "the APPLICABLE candidates: ... from blocks whose head
// matches R ..., with block-level `where` clauses satisfied by the arguments
// inferred from the receiver." `Z` does not satisfy `IG<string>` (§12.9: the
// interface's type argument is invariant, so `IG<int>` is not `IG<string>`), so
// the `Bx<T>` block is NOT a candidate at all — the `Object` block answers.
//
// The importer REFUSED instead: "no member `Ext` on type `Bx`: ... §26.5.1
// selects that block for this receiver — but the artifact interface cannot
// carry that block's shape: its `where` clause is an applicability filter
// (§26.5.1) that the exported symbol cannot express". The refusal is right
// for a receiver the clause DOES admit — the importer cannot dispatch a
// resolution-only block (§2.8.2) — but for a receiver the clause EXCLUDES the
// block is not a candidate, and the refusal is an over-rejection: a valid
// program is refused.
//
// WHY THE IMPORT SIDE COULD NOT DECIDE IT. The artifact interface carries a
// block's `where` clause as TEXT (the §26.5 rule 4 diagnostic needs the
// source-like spelling), and the importer re-parses that text. The importer
// resolved the bound's HEAD only, so it compared `IG` with `IG` and read every
// `IG<...>` as satisfying the clause — the block was kept, and the call was
// refused. The importer now resolves the bound with its type arguments and
// decides the clause with the §14.2 conformance walk an instantiation site
// uses, so the importer's verdict and the defining module's verdict are the
// same verdict.
//
// THE ORACLE is `runAotModules` / `runAotModulesChecked` — the strict AOT path
// (fork-isolated Driver::compileFile + clang link + native exec), never the
// deprecated in-process JIT harness.
//
// The rows below are the three groups the fix must separate:
//   * the clause is VIOLATED at the receiver — the block does not apply and
//     the call goes on to the next candidate (the RED rows);
//   * the clause HOLDS — the block applies, the importer cannot dispatch it,
//     and §2.8.2 requires the refusal (a control);
//   * the clause cannot be DECIDED in the importer — the sound direction keeps
//     the candidate, so the refusal stands (a control).

#include <string>
#include <utility>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::diagnosticMessageContains;

namespace {

// The library: a generic interface, a generic receiver, a `where` clause over
// the generic interface, and a less specific `extension Object` block that
// answers when the constrained block does not apply.
const char* kLib =
    "public interface IG<T>\n"
    "  method G(): T;\n"
    "end IG;\n"
    "public class Bx<T>\n"
    "  public constructor() end constructor;\n"
    "end Bx;\n"
    "public extension Bx<T> where T: IG<string>\n"
    "  public method Ext(a: T): string => \"generic\";\n"
    "end;\n"
    "public extension Object\n"
    "  public method Ext(a: Object): string => \"object\";\n"
    "end;\n";

// The receiver's type: it implements `IG<int>`, so the clause `where T:
// IG<string>` is VIOLATED at it (§12.9).
const char* kMid =
    "public class Z: IG<int>\n"
    "  public method G(): int => 5;\n"
    "end Z;\n";

// The SAME-MODULE control: one module holding the library's declarations and
// the call. It is the answer the importer must agree with (§2.8.2 clause 2:
// an external instantiation "behaves identically to a same-module
// instantiation").
JitResult same(const std::string& lib, const std::string& app) {
    return bezel::test::runAotModules(
        {ModuleSource{"A", "module A;\nimport System;\n" + lib + "\n" + app}},
        "A");
}

// The importer: the library in its own module, the call in the importer.
JitResult xmod(const std::string& lib, const std::string& app) {
    return bezel::test::runAotModules(
        {ModuleSource{"L", "module L;\nimport System;\n" + lib},
         ModuleSource{"A", "module A;\nimport System;\nimport L;\n" + app}},
        "A");
}

// The three-module form: the library, the receiver's type, and the call in
// three modules.
JitResult xmod3(const std::string& lib, const std::string& mid,
                const std::string& app) {
    return bezel::test::runAotModules(
        {ModuleSource{"L", "module L;\nimport System;\n" + lib},
         ModuleSource{"M", "module M;\nimport System;\nimport L;\n" + mid},
         ModuleSource{"A",
                      "module A;\nimport System;\nimport L;\nimport M;\n" +
                          app}},
        "A");
}

// The importer's program text.
const char* kAppText =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var z := new Z();\n"
    "    using var b := new Bx<Z>();\n"
    "    Console.WriteLine(b.Ext(z));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same call, 200 times: the binding must be the SAME on every iteration
// (the extension member is resolved once), and nothing may leak.
const char* kAppLoopText =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var z := new Z();\n"
    "    using var b := new Bx<Z>();\n"
    "    for var i in 0..<200 do\n"
    "      Console.WriteLine(b.Ext(z));\n"
    "    end;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// The RED rows — the defect itself.
// ---------------------------------------------------------------------------

// The imported block whose `where` clause the receiver VIOLATES is not a
// candidate (§26.4 / §26.5.1): the `Object` block answers.
//
// FAILS WITHOUT THE FIX: the importer REFUSES with the §2.8.2 shape-naming
// diagnostic ("the artifact interface cannot carry that block's shape"), so
// the program does not run at all.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           the_imported_block_whose_clause_the_receiver_violates_is_not_a_candidate) {
    JitResult r = xmod(kLib, std::string(kMid) + kAppText);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "object\n");
}

// The three-module form: the receiver's type lives in a module of its own,
// and the verdict must not depend on where it lives.
//
// FAILS WITHOUT THE FIX: the importer REFUSES, as above.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           the_three_module_form_agrees_with_the_two_module_form) {
    JitResult r = xmod3(kLib, kMid, kAppText);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "object\n");
}

// §2.8.2 clause 2: an external instantiation "behaves identically to a
// same-module instantiation". The importer's answer must be the one-module
// answer.
//
// FAILS WITHOUT THE FIX: the importer REFUSES while the same-module program
// runs, so the two do not agree.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           the_imported_call_answers_what_the_same_module_call_answers) {
    JitResult s = same(kLib, std::string(kMid) + kAppText);
    BEZEL_EXPECT_TRUE(s.ran);
    BEZEL_EXPECT_EQ(s.exitCode, 0);

    JitResult r = xmod(kLib, std::string(kMid) + kAppText);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, s.stdoutText);
}

// The same crossing 200 times under the CHECKED oracle (AddressSanitizer +
// LeakSanitizer): the answer is the same on every iteration and nothing
// leaks. The receiver's type is a CLASS and the answer a string, so a wrong
// binding would show in the output as well as in the sanitizer's report.
//
// FAILS WITHOUT THE FIX: the importer REFUSES, so the program never runs.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           the_violated_clause_bound_in_a_loop_of_200_leaks_nothing) {
    JitResult r = bezel::test::runAotModulesChecked(
        {ModuleSource{"L", std::string("module L;\nimport System;\n") + kLib},
         ModuleSource{"A", "module A;\nimport System;\nimport L;\n" +
                                 std::string(kMid) + kAppLoopText}},
        "A");
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "object\n";
    ranWith(r, expected);
    assertNoLeak(r);
}

// A clause that names another parameter of the block is read at the receiver's
// arguments, "as at an instantiation site" (§26.4): `where K: IG<V>` holds at
// `R2<Zi, int>` and not at `R2<Zi, string>`.
//
// RED also under a fix that compares the bound as it is WRITTEN: `IG<V>` is
// then no interface of `Zi`, and the first call silently binds the `Object`
// block, or is refused where there is none.
namespace {

const char* kLib2 =
    "public interface IG<T> end IG;\n"
    "public class R2<A, B> public constructor() end constructor; end R2;\n"
    "public extension R2<K, V> where K: IG<V>\n"
    "  public method Ext(): string => \"generic\";\n"
    "end;\n";
const char* kObjectBlock =
    "public extension Object\n"
    "  public method Ext(): string => \"object\";\n"
    "end;\n";

std::string callExtOn(const std::string& type) {
    return "public class Zi: IG<int> public constructor() end constructor; "
           "end Zi;\n"
           "public class Program public static method Main(): int "
           "using var r := new " + type + "(); Console.WriteLine(r.Ext()); "
           "return 0; end Main; end Program;\n";
}

}  // namespace

BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           a_clause_over_another_parameter_is_read_at_the_receiver_spec_26_4) {
    const std::string lib = std::string(kLib2) + kObjectBlock;
    JitResult holds = same(lib, callExtOn("R2<Zi, int>"));
    BEZEL_EXPECT_TRUE(holds.ran);
    BEZEL_EXPECT_EQ(holds.stdoutText, "generic\n");
    JitResult fails = same(lib, callExtOn("R2<Zi, string>"));
    BEZEL_EXPECT_TRUE(fails.ran);
    BEZEL_EXPECT_EQ(fails.stdoutText, "object\n");

    // The importer cannot dispatch the block that holds (§2.8.2), and it must
    // not take the other one instead.
    JitResult xholds = xmod(lib, callExtOn("R2<Zi, int>"));
    BEZEL_EXPECT_FALSE(xholds.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(xholds, "§2.8.2"));
    JitResult xfails = xmod(lib, callExtOn("R2<Zi, string>"));
    BEZEL_EXPECT_TRUE(xfails.ran);
    BEZEL_EXPECT_EQ(xfails.stdoutText, "object\n");
}

// The same clause with no other block: the call runs where the clause holds
// and is refused where it does not.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           a_clause_over_another_parameter_without_a_fallback_spec_26_5_1) {
    JitResult holds = same(kLib2, callExtOn("R2<Zi, int>"));
    BEZEL_EXPECT_TRUE(holds.ran);
    BEZEL_EXPECT_EQ(holds.stdoutText, "generic\n");
    JitResult fails = same(kLib2, callExtOn("R2<Zi, string>"));
    BEZEL_EXPECT_FALSE(fails.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        fails, "no extension method `Ext` on type `R2`"));
}

// ---------------------------------------------------------------------------
// The CONTROLS — the loud refusal must stay where it is right.
// ---------------------------------------------------------------------------

// The receiver SATISFIES the clause (`Z` implements `IG<string>`), so the
// `Bx<T>` block IS the applicable candidate and out-ranks the `Object` block
// (§26.5.1). The importer cannot dispatch a resolution-only block, so §2.8.2
// requires the refusal — and the refusal must NAME THE SHAPE.
//
// RED under a plausible wrong fix: one that drops the block whenever the
// clause is not OBVIOUSLY satisfied (e.g. one that treats an undecidable
// clause as a violated one) would bind the `Object` block here and print
// "object" — a program that prints the wrong thing.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           the_clause_the_receiver_satisfies_still_refuses_naming_the_shape) {
    const char* lib =
        "public interface IG<T>\n"
        "  method G(): T;\n"
        "end IG;\n"
        "public class Bx<T>\n"
        "  public constructor() end constructor;\n"
        "end Bx;\n"
        "public extension Bx<T> where T: IG<string>\n"
        "  public method Ext(a: T): string => \"generic\";\n"
        "end;\n"
        "public extension Object\n"
        "  public method Ext(a: Object): string => \"object\";\n"
        "end;\n";
    const char* app =
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var z := new Z();\n"
        "    using var b := new Bx<Z>();\n"
        "    Console.WriteLine(b.Ext(z));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    // The same-module program binds the `Bx<T>` block and prints "generic".
    JitResult s = same(
        std::string(lib) +
            "public class Z: IG<string>\n"
            "  public method G(): string => \"w\";\n"
            "end Z;\n",
        app);
    BEZEL_EXPECT_TRUE(s.ran);
    BEZEL_EXPECT_EQ(s.exitCode, 0);
    BEZEL_EXPECT_EQ(s.stdoutText, "generic\n");

    JitResult r = xmod(
        std::string(lib) +
            "public class Z: IG<string>\n"
            "  public method G(): string => \"w\";\n"
            "end Z;\n",
        app);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "extension Bx<T>"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§2.8.2"));
}

// The clause names an ALIAS, which the importer cannot expand (a module-level
// alias is not part of the module's public surface, §27.8), so the importer
// cannot decide the clause. §26.5.1's filter keeps a candidate it cannot
// decide (the sound direction), and §2.8.2 requires the refusal.
//
// RED under a plausible wrong fix: one that GUESSES the clause (e.g. one that
// treats an unresolved bound as a violated one) would drop the block and bind
// the `Object` block — a program that prints the wrong thing.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           the_clause_the_importer_cannot_decide_still_refuses_naming_the_shape) {
    const char* lib =
        "public interface IG<T>\n"
        "  method G(): T;\n"
        "end IG;\n"
        "type Alias := IG<string>;\n"
        "public class Bx<T>\n"
        "  public constructor() end constructor;\n"
        "end Bx;\n"
        "public extension Bx<T> where T: Alias\n"
        "  public method Ext(a: T): string => \"generic\";\n"
        "end;\n"
        "public extension Object\n"
        "  public method Ext(a: Object): string => \"object\";\n"
        "end;\n";
    const char* app =
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var b := new Bx<int>();\n"
        "    Console.WriteLine(b.Ext(5));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = xmod(lib, app);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "extension Bx<T>"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§2.8.2"));
}

// A clause type written behind ANOTHER module's name is that module's type. The
// library's own type of the same simple name does not stand for it: the block
// would be dropped although the receiver satisfies its clause, and the
// `Object` block would answer.
BEZEL_TEST(xmod_extension_where_clause_applicability_11049,
           a_clause_type_of_a_third_module_is_not_read_as_the_library_s_own_spec_26_5_1) {
    const std::string color =
        "public class Color\n"
        "  public constructor() end constructor;\n"
        "end Color;\n";
    auto run = [&](const std::string& clause, const std::string& implements) {
        return bezel::test::runAotModules(
            {ModuleSource{"M", "module M;\nimport System;\n" + color +
                                   "public interface IM\nend IM;\n"},
             ModuleSource{"L",
                          "module L;\nimport System;\nimport M;\n" + color +
                              "public interface IM\nend IM;\n"
                              "public interface IG<T>\nend IG;\n"
                              "public class Bx<T>\n"
                              "  public constructor() end constructor;\n"
                              "end Bx;\n"
                              "public extension Bx<T> where T: " + clause + "\n"
                              "  public method Ext(): string => \"generic\";\n"
                              "end;\n" + kObjectBlock},
             ModuleSource{"A",
                          "module A;\nimport System;\nimport M as Mm;\n"
                          "import L as Lb;\n"
                          "public class Z: " + implements + "\n"
                          "  public constructor() end constructor;\n"
                          "end Z;\n"
                          "public class Program\n"
                          "  public static method Main(): int\n"
                          "    using var b := new Lb.Bx<Z>();\n"
                          "    Console.WriteLine(b.Ext());\n"
                          "    return 0;\n"
                          "  end Main;\n"
                          "end Program;\n"}},
            "A");
    };
    // The clause holds, so the block is a candidate the importer cannot
    // dispatch (§2.8.2). The bound itself may be the qualified name too.
    for (const auto& [clause, implements] :
         {std::pair<const char*, const char*>{"IG<M.Color>", "Lb.IG<Mm.Color>"},
          {"M.IM", "Mm.IM"}}) {
        JitResult holds = run(clause, implements);
        BEZEL_EXPECT_FALSE(holds.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(holds, "§2.8.2"));
    }
    // The library's own name is a qualifier of its own types.
    JitResult own = run("IG<L.Color>", "Lb.IG<Mm.Color>");
    BEZEL_EXPECT_TRUE(own.ran);
    BEZEL_EXPECT_EQ(own.stdoutText, "object\n");
}
