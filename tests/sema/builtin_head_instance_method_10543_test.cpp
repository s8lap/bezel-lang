// Spec-derived regression test for issue #10543 — a BUILT-IN head's INSTANCE
// method reached through its TYPE NAME (`DateTime.AddDays(1)`,
// `StringBuilder.Append("x")`) compiled with NO diagnostic, and the statement
// then emitted NOTHING.
//
// SPEC §26.5 rule 2 (v0.361): "Through a type name (§2.7 rule 1) the chain
// resolves against the type's nested types, enum constants and static
// members, declared or inherited — and a call or read `T.M` that none of
// them supplies names no member and is the same compile error: an instance
// method of the name does not supply it, there being no receiver, and an
// extension does not, extensions having no static-invocation form (rule 4)."
//
// SPEC §27.6 *No unbound instance-method reference* (v0.361): "over an
// instance METHOD of `T` it names no member, there being no receiver, and is
// §26.5's compile error at the name".
//
// SPEC §3.4 (the built-in heads' surface) and stdlib §2.5 / §3.1: the
// built-in heads declare their members in the standard library's own
// declaration blocks — `DateTime.AddDays` is a `public method` (an INSTANCE
// method) and `DateTime.FromTicks` is a `public static method` — and the
// registry's method declaration table (the property table's twin) carries
// that marking per member.
//
// THE DEFECT (silent acceptance): the built-in heads have NO `MemberSymbol`
// for their members — they are synthetic `TypeSymbol`s with a null
// declaration — so the ordinary member lookup finds NOTHING and the access
// was admitted as an unknown member. MEASURED on the base r30-c1
// (`57bd9c7d3`) with `bezelc -c`, `DateTime.AddDays(1)` and
// `StringBuilder.Append("x")` each compiled with exit 0 and only the #3079
// "failed to lower" warning, so the statement emitted NOTHING.
//
// Every RAISE row below is RED on the pre-fix compiler (the program
// COMPILED) and GREEN with the fix (rejected with the specific diagnostic).
// The two boundary controls are the admitting twins: a STATIC built-in member
// through the built-in head's type name (§26.5 rule 2's own third kind), and
// the same instance method on a VALUE of the type — which must keep
// compiling AND running.
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The rejection every RAISE row below asserts: the driver rejected the
// program at compile time (a real source location — not a crash, a timeout
// or a signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text.
bool rejectedWith(const std::string& program,
                  const std::vector<std::string>& needles) {
    JitResult r = runAot(program);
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

// Every diagnostic's text, one per line — the input the leak census reads.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// CONTROL A: a STATIC built-in member reached through the built-in head's
// TYPE NAME — stdlib §2.5's `public static method FromTicks(ticks: long, …)`.
// §26.5 rule 2's own third kind ("static members, declared or inherited")
// reaches it, so the access stays admitted AND RUNS.
//
// The program calls it 200 times, so the row also carries the loop the leak
// check needs: the value is on stdout (200 > 255 is FALSE here, so the
// count is on stdout rather than the exit code — §33.3's 8-bit truncation
// would fold 200 into the exit code too, and the loop is what the leak
// check wants) and the exit code is 0.
const char* kStaticBuiltinProgram =
    "module M;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    var n := 0;\n"
    "    while i < 200 do\n"
    "      var d := DateTime.FromTicks(0L);\n"
    "      if d.Ticks = 0L then n := n + 1; end;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(n);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// CONTROL B: the same instance method on a VALUE of the type — §26.5 rule 1
// ("Instance members win — by name"), the ordinary member access. The
// program calls it 200 times, so the row carries the loop the leak check
// needs: the value is on stdout and the exit code is 0.
const char* kValueBuiltinProgram =
    "module M;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var d := DateTime.FromTicks(0L);\n"
    "    var i := 0;\n"
    "    var n := 0;\n"
    "    while i < 200 do\n"
    "      if d.AddDays(1.0).Ticks > 0L then n := n + 1; end;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(n);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// §26.5 rule 2 / §27.6 (v0.361) / stdlib §2.5: the issue's repro — the
// INSTANCE method `AddDays` of the built-in head `DateTime`, reached through
// that head's TYPE NAME. The base compiled it with no diagnostic, and the
// statement emitted NOTHING (the #3079 "failed to lower" warning).
BEZEL_TEST(sema_builtin_head_instance_method_10543,
           builtin_head_type_name_instance_method_call_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        "module M;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(DateTime.AddDays(1));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        {"'DateTime' has no static method or property 'AddDays'",
         "3.4",
         "26.5 rule 2"}));
}

// §26.5 rule 2 / §27.6 (v0.361) / stdlib §3.1: the same shape on the other
// built-in head the issue names — the INSTANCE method `Append` of
// `StringBuilder`, reached through that head's TYPE NAME.
BEZEL_TEST(sema_builtin_head_instance_method_10543,
           builtin_head_type_name_instance_method_call_rejected_spec_26_5_string_builder) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        "module M;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(StringBuilder.Append(\"x\"));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        {"'StringBuilder' has no static method or property 'Append'",
         "3.4",
         "26.5 rule 2"}));
}

// BOUNDARY CONTROL (the suite's first): a STATIC built-in member reached
// through the built-in head's TYPE NAME — stdlib §2.5's `public static
// method FromTicks`. §26.5 rule 2's own third kind reaches it, so it stays
// admitted AND RUNS. RED under a plausible wrong fix: one that refuses every
// member of a built-in head reached through its type name.
//
// The program calls it 200 times, so the row also carries the loop the leak
// check needs: the value is on stdout and the exit code is 0.
BEZEL_TEST(sema_builtin_head_instance_method_10543,
           builtin_head_static_method_through_type_name_stays_admitted_spec_26_5) {
    JitResult r = runAotChecked(kStaticBuiltinProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    // LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}

// BOUNDARY CONTROL (the suite's second): the same instance method on a
// VALUE of the type — §26.5 rule 1 ("Instance members win — by name"), the
// ordinary member access, which the fix must not touch. RED under a
// plausible wrong fix: one that refuses the instance method on every
// receiver.
//
// The program calls it 200 times, so the row also carries the loop the leak
// check needs: the value is on stdout and the exit code is 0.
BEZEL_TEST(sema_builtin_head_instance_method_10543,
           builtin_head_instance_method_on_a_value_stays_admitted_spec_26_5_rule_1) {
    JitResult r = runAotChecked(kValueBuiltinProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
