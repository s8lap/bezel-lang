// Spec-derived regression test for issue #10542 — the universal `Object`
// members reached through a TYPE NAME (`K.ToString()`, `K.GetHashCode()`,
// `K.Equals(1)`, `K.Dispose;`) compiled with NO diagnostic, and the
// statement then emitted NOTHING.
//
// SPEC §8.1 (v0.361) declares the root `Object`:
//
//   public class Object
//     public method GetType(): Type;
//     public virtual method Equals(other: Object?): bool;
//     public virtual method GetHashCode(): int;
//     public virtual method ToString(): string;
//     public static method ReferenceEquals(a: Object?, b: Object?): bool;
//   end Object;
//
// — FOUR instance members and ONE static. §8.1: "`Object` is the universal
// root. Every type derives from it", so a VALUE of the type reaches the four
// (`k.ToString()`). The compiler-provided names carry NO `MemberSymbol`,
// which is why the compiler's "no member" gate exempts them by NAME — and
// why the type-name path never saw them.
//
// SPEC §26.5 rule 2 (v0.361): "Through a type name (§2.7 rule 1) the chain
// resolves against the type's nested types, enum constants and static
// members, declared or inherited — and a call or read `T.M` that none of
// them supplies names no member and is the same compile error: an instance
// method of the name does not supply it, there being no receiver, and an
// extension does not, extensions having no static-invocation form (rule 4)."
// The universal members are INHERITED INSTANCE members, so they are none of
// the three kinds the rule reaches.
//
// SPEC §27.6 *No unbound instance-method reference* (v0.361): "over an
// instance METHOD of `T` it names no member, there being no receiver, and is
// §26.5's compile error at the name — `var f := Array<int>.Sort;` and
// `Array<int>.Sort(a)` alike."
//
// SPEC §8.7 (v0.350): "`Dispose()` is a member of a class type, of an
// interface type that is or extends `IDisposable` … and of an interface that
// declares `method Dispose();` itself … and of nothing else" — an INSTANCE
// member, so a type name supplies it to neither the call nor the read
// spelling.
//
// MEASURED on the base r30-c1 (`57bd9c7d3`) with `bezelc -c`: `K.ToString()`,
// `K.GetHashCode()` and `K.Equals(1)` each compiled with exit 0 and only the
// #3079 "failed to lower" warning (so the statement emitted NOTHING), and
// `K.Dispose;` compiled with exit 0 and NO diagnostic at all, while the CALL
// spelling of the same name (`K.Dispose()`) was already refused — the
// asymmetry issue #10542 reports.
//
// Every RAISE row below is RED on the pre-fix compiler (the program
// COMPILED) and GREEN with the fix (rejected with the specific diagnostic).
// The two boundary controls are the admitting twins §26.5 rule 2's own list
// reaches — §8.1's ONE static (`ReferenceEquals`) through a class type name,
// and the universal members on a VALUE — which must keep compiling AND
// running.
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

// One program shape: the declarations under test, then a `Main` whose body is
// the statement under test.
const char* kProgram =
    "module M;\n"
    "%s\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The issue's own class: a plain class with one instance method, so that
// nothing about the DECLARATIONS supplies the universal names.
const char* kClassDecls =
    "public class K\n"
    "  public method Foo(): int => 7;\n"
    "end K;";

// §8.1's ONE static, read through a CLASS type name: §11.7 — "`Object`'s
// static `ReferenceEquals` (§8.1) is inherited by a static class as by every
// class" — so §26.5 rule 2's own third kind reaches it. The control calls it
// 200 times, so the value is on stdout (400 > 255, so it cannot be an exit
// code — §33.3's 8-bit truncation) and the loop carries the leak check.
const char* kReferenceEqualsProgram =
    "module M;\n"
    "public class K\n"
    "  public method Foo(): int => 7;\n"
    "end K;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var k := new K();\n"
    "    var i := 0;\n"
    "    var sum := 0;\n"
    "    while i < 200 do\n"
    "      if K.ReferenceEquals(k, k) then sum := sum + 1; end;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(sum);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The universal members on a VALUE of the type: §8.1's ordinary instance
// surface. The control calls `ToString` 200 times, so the value is on stdout
// (the type's module-qualified name "M.K", three characters, so 600 > 255 and
// it cannot be an exit code — §33.3's 8-bit truncation) and the loop carries
// the leak check.
const char* kValueToStringProgram =
    "module M;\n"
    "public class K\n"
    "  public method Foo(): int => 7;\n"
    "end K;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var k := new K();\n"
    "    var i := 0;\n"
    "    var sum := 0;\n"
    "    while i < 200 do\n"
    "      sum := sum + k.ToString().Length;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(sum);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

std::string program(const char* decls, const char* stmt) {
    std::string out(kProgram);
    const std::string declNeedle = "%s";
    std::size_t at = out.find(declNeedle);
    if (at != std::string::npos)
        out.replace(at, declNeedle.size(), decls);
    const std::string stmtNeedle = "%s";
    at = out.find(stmtNeedle);
    if (at != std::string::npos)
        out.replace(at, stmtNeedle.size(), stmt);
    return out;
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

// The rejection every RAISE row below asserts: the driver rejected the
// program at compile time (a real source location — not a crash, a timeout
// or a signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text.
bool rejectedWith(const char* decls, const char* stmt,
                  const std::vector<std::string>& needles) {
    JitResult r = runAot(program(decls, stmt));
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

// §8.1 / §26.5 rule 2 (v0.361): the issue's repro — `K.ToString()` through a
// CLASS type name. The base compiled it with no diagnostic, and the
// statement emitted NOTHING (the #3079 "failed to lower" warning).
BEZEL_TEST(sema_type_name_universal_member_10542,
           class_type_name_to_string_call_rejected_spec_26_5_8_1) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kClassDecls, "    Console.WriteLine(K.ToString());\n",
        {"no member `ToString` on type `K`",
         "26.5 rule 2",
         "8.1"}));
}

// §8.1 / §26.5 rule 2 (v0.361): the same shape with the second universal
// instance member, `GetHashCode`.
BEZEL_TEST(sema_type_name_universal_member_10542,
           class_type_name_get_hash_code_call_rejected_spec_26_5_8_1) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kClassDecls, "    Console.WriteLine(K.GetHashCode());\n",
        {"no member `GetHashCode` on type `K`",
         "26.5 rule 2",
         "8.1"}));
}

// §8.1 / §26.5 rule 2 (v0.361): the same shape with the third universal
// instance member, `Equals` — the argument is §8.1's `other: Object?`.
BEZEL_TEST(sema_type_name_universal_member_10542,
           class_type_name_equals_call_rejected_spec_26_5_8_1) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kClassDecls, "    Console.WriteLine(K.Equals(1));\n",
        {"no member `Equals` on type `K`",
         "26.5 rule 2",
         "8.1"}));
}

// §8.7 / §26.5 rule 2 (v0.361): the READ spelling of `Dispose` through a
// CLASS type name — `K.Dispose;`. The CALL spelling of the same name was
// already refused (#7934); the read spelling compiled with NO diagnostic at
// all. §26.5 rule 2 covers "a call or read `T.M`", and §8.7 makes
// `Dispose()` an INSTANCE member, so a type name supplies it to neither.
BEZEL_TEST(sema_type_name_universal_member_10542,
           class_type_name_dispose_read_rejected_spec_26_5_8_7) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kClassDecls, "    K.Dispose;\n",
        {"no member `Dispose` on type `K`",
         "26.5 rule 2",
         "8.7"}));
}

// BOUNDARY CONTROL (the suite's first): §8.1's ONE static — `ReferenceEquals`
// — reached through a CLASS type name. §11.7: "`Object`'s static
// `ReferenceEquals` (§8.1) is inherited by a static class as by every
// class", so §26.5 rule 2's own third kind ("static members, declared or
// inherited") reaches it and the access is ADMITTED. RED under a plausible
// wrong fix: one that treats every §8.1 name as an instance member.
//
// The program calls it 200 times, so the row also carries the loop the leak
// check needs: the value is on stdout (400 > 255, so it cannot be an exit
// code — §33.3's 8-bit truncation) and the exit code is 0.
BEZEL_TEST(sema_type_name_universal_member_10542,
           reference_equals_through_a_class_type_name_stays_admitted_spec_8_1) {
    JitResult r = runAotChecked(kReferenceEqualsProgram);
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

// BOUNDARY CONTROL (the suite's second): the universal members on a VALUE
// of the type — §8.1's ordinary instance surface, which the fix must not
// touch. RED under a plausible wrong fix: one that refuses the universal
// names on every receiver.
//
// The program calls `ToString` 200 times, so the row also carries the loop
// the leak check needs: the value is on stdout (600 > 255, so it cannot be an
// exit code — §33.3's 8-bit truncation) and the exit code is 0.
BEZEL_TEST(sema_type_name_universal_member_10542,
           universal_member_on_a_value_stays_admitted_spec_8_1) {
    JitResult r = runAotChecked(kValueToStringProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "600\n");
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
