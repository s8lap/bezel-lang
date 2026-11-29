// Spec-derived regression test for issue #9541.
//
// SPEC §26.5 rule 2 (v0.360): "Through a type name (§2.7 rule 1) the chain
// resolves against the type's nested types, enum constants and static
// members, declared or inherited ... and a call or read `T.M` that none of
// them supplies names no member and is the same compile error: an instance
// method of the name does not supply it, there being no receiver". A TYPE
// PATH naming a built-in head's INSTANCE property -- stdlib §2.5 `DateTime`
// (`public readonly property Year: int;`), §3.1 `StringBuilder`
// (`public readonly property Length: int;`), §8.1 `Stopwatch`
// (`public readonly property Elapsed: TimeSpan;`) -- names no static member.
//
// THE DEFECT: the READ compiled with the #2434 degrade warning and the WRITE
// with the #4045 dropped-store warning, both exit 0. The compiler already
// refuses `Array.Count` with "'Array' has no static method or property
// 'Count' (§3.4)"; these heads escaped it. The WRITE rows assert that exact
// diagnostic at a real source location.
//
// The READ rows were flipped by #9811: the same rule 2 closes with "The
// type-qualified references §27.6 forms over an instance property or an
// extension method (`string.Length`, `IEnumerable<int>.Count`) are
// formations, not such accesses, and are unaffected", and §27.6 (v0.360)
// gives the formation its type: "A property reference produces the getter;
// its type is `(Receiver) -> PropertyType` for instance properties". So
// `var y := DateTime.Year;` forms the getter `(DateTime) -> int`, and the
// rows now assert that the formed getter runs. A WRITE names no getter
// ("setter references are not supported") and keeps the §3.4 refusal.
//
// CONTROLS: a head's STATIC members (`DateTime.Now`, `TimeSpan.Zero`,
// `Encoding.UTF8`, `Environment.NewLine`) must keep compiling and running,
// and the INSTANCE spelling on a value (`d.Year`) is unaffected.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string prog(const std::string& body) {
    return "module M;\n"
           "import System.Diagnostics;\n"
           "class C\n"
           "  public static method Main(): int\n"
           "    " + body + "\n"
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

bool hasError(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

void expectRejected(const std::string& body, const std::string& head,
                    const std::string& member) {
    auto r = runAot(prog(body));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(hasError(
        r, "'" + head + "' has no static method or property '" + member +
               "' (\xC2\xA7""3.4)"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// fix #9811 (§27.6, v0.360): the read forms the getter; calling it reads
// the property on the argument.
void expectFormsGetter(const std::string& body, const std::string& out) {
    auto r = runAot(prog(body));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// §26.5 rule 2 (v0.360), stdlib §2.5: `Year` is an instance property; its
// type-qualified read is the §27.6 getter reference (#9811).
BEZEL_TEST(sema_builtin_type_path_instance_property_9541,
           datetime_year_read_forms_getter_reference) {
    expectFormsGetter("var y := DateTime.Year;\n"
                      "    Console.WriteLine(y(new DateTime(2024, 3, 5)));",
                      "2024\n");
}

BEZEL_TEST(sema_builtin_type_path_instance_property_9541,
           datetime_year_write_refused) {
    expectRejected("DateTime.Year := 2000;", "DateTime", "Year");
}

// §26.5 rule 2 (v0.360), stdlib §3.1: `Length` is an instance property; its
// type-qualified read is the §27.6 getter reference (#9811).
BEZEL_TEST(sema_builtin_type_path_instance_property_9541,
           stringbuilder_length_read_forms_getter_reference) {
    expectFormsGetter("var n := StringBuilder.Length;\n"
                      "    var sb := new StringBuilder();\n"
                      "    sb.Append(\"abcd\");\n"
                      "    Console.WriteLine(n(sb));",
                      "4\n");
}

BEZEL_TEST(sema_builtin_type_path_instance_property_9541,
           stringbuilder_length_write_refused) {
    expectRejected("StringBuilder.Length := 3;", "StringBuilder", "Length");
}

// §26.5 rule 2 (v0.360), stdlib §8.1: `Elapsed` is an instance property;
// its type-qualified read is the §27.6 getter reference (#9811). The fresh
// stopwatch has measured well under a day, so `.Days` reads 0.
BEZEL_TEST(sema_builtin_type_path_instance_property_9541,
           stopwatch_elapsed_read_forms_getter_reference) {
    expectFormsGetter("var e := Stopwatch.Elapsed;\n"
                      "    var sw := new Stopwatch();\n"
                      "    Console.WriteLine(e(sw).Days);",
                      "0\n");
}

BEZEL_TEST(sema_builtin_type_path_instance_property_9541,
           stopwatch_elapsed_write_refused) {
    expectRejected("Stopwatch.Elapsed := new TimeSpan(0, 0, 1);", "Stopwatch",
                   "Elapsed");
}

// CONTROL (base-green by design): the heads' STATIC members and the instance
// spelling on a value stay admitted (stdlib §2.5 `DateTime.Now`,
// `TimeSpan.Zero`; §3.2 `Encoding.UTF8`; §2.4 `Environment.NewLine`).
BEZEL_TEST(sema_builtin_type_path_instance_property_9541,
           static_members_and_value_receivers_stay_admitted) {
    auto r = runAot(prog(
        "var now := DateTime.Now;\n"
        "    var z := TimeSpan.Zero;\n"
        "    var enc := Encoding.UTF8;\n"
        "    var nl := Environment.NewLine;\n"
        "    var d := new DateTime(2024, 3, 5);\n"
        "    var sb := new StringBuilder();\n"
        "    sb.Append(\"abc\");\n"
        "    Console.WriteLine(d.Year);\n"
        "    Console.WriteLine(sb.Length);\n"
        "    Console.WriteLine(z.Ticks);"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "2024\n3\n0\n");
}
