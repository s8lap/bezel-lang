// Regression test for issue #11381 -- the IMPORTED record's generated
// `ToString` printed an EXPLICIT field, so a record's printed form carried a
// member §9.2 does not list.
//
// THE DEFECT.
//
//   spec §9.2 (v0.377), verbatim: "A body-only record receives auto-generated
//   `=`, `<>`, `Equals(T)`, `GetHashCode`, and `ToString` over its
//   auto-properties (and only its auto-properties)".
//
//   The compiler's component list was the record's whole STORAGE, so an
//   explicit field was printed.
//
//   THE IMPORTED HALF IS ITS OWN SHAPE. §9.2's clause is a claim about the
//   TYPE, not about the module that declares it: a record imported into
//   another module has the same auto-properties, so its generated `ToString`
//   must list the same components. The importer has no AST for the imported
//   record, so the list must be read from the imported symbols -- and the
//   auto-property / explicit-field distinction must survive the wire.
//
//   MEASURED on the base (this test's repro):
//
//       Interval(Lo: 1, Hi: 5, _cachedLen: 4)      (base)
//       Interval(Lo: 1, Hi: 5)                    (expected)
//
// THE ORACLE.
//
//   The row asserts the EXACT stdout of the AOT program -- the imported
//   record's printed form, byte for byte. Exit 0 alone is NOT an oracle: the
//   pre-fix program exits 0 too, with the wrong text.
//
//   The program is built the two-module way (the library compiled to an
//   artifact, then imported), because the IMPORTED record's rendering is the
//   thing under test.
//
// Cite: spec §9.2 (v0.377, ruling at #11381), §8.5 (v0.377), §2.5 / §2.6
// (v0.377), §9.8 (v0.377).

#include <string>

#include "support/aot_support.hpp"  // runAotModules / ModuleSource
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The library declares the record; the app imports it and prints it.
constexpr const char* kLib11381 =
    "module Lib11381; "
    "public record Interval "
    "  public readonly property Lo: int; "
    "  public readonly property Hi: int; "
    "  private equality skip _cachedLen: int; "
    "  public constructor(lo: int, hi: int) "
    "    Lo := lo; "
    "    Hi := hi; "
    "    _cachedLen := hi - lo; "
    "  end constructor; "
    "end Interval;";

std::string app11381(const std::string& body) {
    return "module App11381; import Lib11381; "
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runApp11381(const std::string& body) {
    return runAotModules(
        {ModuleSource{"Lib11381", kLib11381}, ModuleSource{"App11381", app11381(body)}},
        "App11381");
}

}  // namespace

// The imported record's printed form is its AUTO-PROPERTIES and nothing else.
BEZEL_TEST(xmod_record_tostring_components_11381,
           imported_body_record_tostring_omits_the_equality_skipped_field) {
    JitResult r = runApp11381("var r := new Interval(1, 5); "
                               "Console.WriteLine($\"{r}\"); ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("Interval(Lo: 1, Hi: 5)\n"));
}
