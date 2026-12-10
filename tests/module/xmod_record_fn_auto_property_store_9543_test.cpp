// #9543 lane G (§28.9, §9.7, §9.2, §2.8.2, v0.361): a store into a
// function-typed AUTO-PROPERTY of an IMPORTED record, written in the
// importing module (`b.P := lambda …;` where `record B … property P: (int) ->
// int := lambda …;` lives in a library).
//
// The importer cannot address an imported property, so the store calls the
// exporter's `$propset` stub, which for a record is a bare store: it takes no
// reference and releases nothing. The same-module store is lowered inline and
// keeps the record's function-typed components +1 (it adopts the value it
// stores and releases the one it displaces). The importer's store did
// neither, in two ways:
//   * on r30-c1 the stored lambda's only reference was its statement temp's,
//     which the end of the statement released (§28.3.11 K8.1), so the
//     property named a freed cell: a call through it afterwards was a
//     heap-use-after-free (row 3);
//   * once a body-only record's components are released at the local's scope
//     end (the #10465 fix), that release dropped the freed cell a second
//     time: `refcount over-release (closure)`, an abort, in a program that
//     only stores (rows 1 and 2; review rev-laneG-own-ff2).
// §9.2: the member's initializer gives it its value; §9.7: a record has copy
// semantics, so a store replaces the component's value; §28.9: how a function
// value is reclaimed is the runtime's business, and a program that only
// stores one and calls it must run. §2.8.2 clause 1: the importer runs every
// well-formed use of the library's public surface.
//
// Rows 1 and 2 are green on r30-c1 (the freed cell was never read there):
// they are this suite's two boundary controls, and the wrong fix each is red
// under is the one that was rejected (90d9c1904: admit the body-only record
// to the closure release without balancing the importer's store). Row 3 is
// red on r30-c1.
//
// Rows 4 and 5 are the GENERIC imported record at an instantiation whose
// layout is not the exporter's type-erased one (`GR4<long>`: the component
// follows a `T?` field, so it sits at another offset than in the stub's
// `{ {i8, i32}, ptr }`; #3350). The importer's balanced store must read the
// displaced value, store and release through ONE address, its own slot: a
// store that reads the displaced value from its slot and lets the stub write
// the erased offset releases the initializer twice (the review's x_a09ln, an
// abort in a store-only program; review rev-laneG-own-ff3). Both rows are red
// on r30-c1 too: there the stub's store lands inside `V` (row 4 prints 0) and
// the property still names the freed statement temp (row 5).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

// Every diagnostic the harness produced, concatenated: the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText9543(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, the sanitizer leg really ran (a toolchain SKIP fails
// the row), it exited 0 with exactly the expected output, and neither
// AddressSanitizer nor LeakSanitizer reported anything (0 leaked
// allocations: LSan prints a SUMMARY line only when it finds one).
void expectClean9543(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText9543(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

const char* kLibX5 =
    "module LibX5;\n"
    "public record BX5\n"
    "  public F: (int) -> int := lambda(x: int) => x + 7;\n"
    "  public property P: (int) -> int := lambda(x: int) => x * 2;\n"
    "end BX5;\n";

const char* kLibX8 =
    "module LibX8;\n"
    "public record BX8(n: int)\n"
    "  public property P: (int) -> int := lambda(x: int) => x * 2;\n"
    "end BX8;\n";

const char* kLibG4 =
    "module LibG4;\n"
    "public record GR4<T>\n"
    "  public V: T?;\n"
    "  public property P: (int) -> int := lambda(x: int) => x + 1;\n"
    "end GR4;\n";

}  // namespace

// Row 1: the review's x5p repro, as written. One store, no call. The
// displaced initializer and the stored lambda are each released once.
BEZEL_TEST(xmod_record_fn_auto_property_store_9543,
           store_into_imported_record_auto_property_releases_each_value_once_spec_28_9) {
    const std::string app =
        "module AppX5;\n"
        "import System;\n"
        "import LibX5;\n"
        "public class ProgramX5\n"
        "  public static method Main(): int\n"
        "    var b := new BX5();\n"
        "    b.P := lambda(x: int) => x * 3;\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end ProgramX5;\n";
    expectClean9543(
        runAotModulesChecked(
            {ModuleSource{"LibX5", kLibX5}, ModuleSource{"AppX5", app}},
            "AppX5"),
        "1\n");
}

// Row 2: the review's x8 repro. A positional record, and the stored value is
// a function-typed LOCAL that keeps its own scope-end release, 200 times:
// the component takes a reference of its own. 200 * 3 = 600.
BEZEL_TEST(xmod_record_fn_auto_property_store_9543,
           local_lambda_stored_into_imported_record_auto_property_is_counted_twice_spec_28_9) {
    const std::string app =
        "module AppX8;\n"
        "import System;\n"
        "import LibX8;\n"
        "public class ProgramX8\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var b := new BX8(i);\n"
        "      var gl := lambda(x: int) => x * 3;\n"
        "      b.P := gl;\n"
        "      acc := acc + gl(1);\n"
        "    end;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end ProgramX8;\n";
    expectClean9543(
        runAotModulesChecked(
            {ModuleSource{"LibX8", kLibX8}, ModuleSource{"AppX8", app}},
            "AppX8"),
        "600\n");
}

// Row 3: the review's x5m. Read the initializer through the property, store a
// lambda, call the stored lambda through the property, 200 times. §9.2: the
// first call runs the initializer (1 * 2); §9.7: the second runs the stored
// value (1 * 3). 200 * (2 + 3) = 1000. Red on r30-c1 (heap-use-after-free).
BEZEL_TEST(xmod_record_fn_auto_property_store_9543,
           stored_lambda_is_called_through_imported_record_auto_property_spec_9_7) {
    const std::string app =
        "module AppX5;\n"
        "import System;\n"
        "import LibX5;\n"
        "public class ProgramX5\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var b := new BX5();\n"
        "      acc := acc + b.P(1);\n"
        "      b.P := lambda(x: int) => x * 3;\n"
        "      acc := acc + b.P(1);\n"
        "    end;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end ProgramX5;\n";
    expectClean9543(
        runAotModulesChecked(
            {ModuleSource{"LibX5", kLibX5}, ModuleSource{"AppX5", app}},
            "AppX5"),
        "1000\n");
}

// Row 4: the review's x_a09ln store (an imported generic record at `long`, a
// lambda stored into its auto-property, 200 times, the property never read),
// with the record's other component written before the store and read after
// it. §9.7: the store replaces `P`'s value and no other component's, so `V`
// is still 5 every time: 200. Red on r30-c1 (prints 0: the stub's store lands
// in `V`) and on the rejected 51b4fea9c (`refcount over-release (closure)`).
BEZEL_TEST(xmod_record_fn_auto_property_store_9543,
           store_into_imported_generic_record_at_long_leaves_the_other_component_spec_9_7) {
    const std::string app =
        "module AppG4;\n"
        "import System;\n"
        "import LibG4;\n"
        "public class ProgramG4\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var a := new GR4<long>();\n"
        "      a.V := 5;\n"
        "      a.P := lambda(x: int) => x * 3;\n"
        "      if a.V = 5 then acc := acc + 1; end;\n"
        "    end;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end ProgramG4;\n";
    expectClean9543(
        runAotModulesChecked(
            {ModuleSource{"LibG4", kLibG4}, ModuleSource{"AppG4", app}},
            "AppG4"),
        "200\n");
}

// Row 5: the same record and store, and the stored lambda called through the
// property. §9.7: the call runs the stored value (1 * 3), not the initializer
// (1 + 1): 200 * 3 = 600. Red on r30-c1 and on 51b4fea9c
// (heap-use-after-free).
BEZEL_TEST(xmod_record_fn_auto_property_store_9543,
           stored_lambda_is_called_through_imported_generic_record_at_long_spec_9_7) {
    const std::string app =
        "module AppG4;\n"
        "import System;\n"
        "import LibG4;\n"
        "public class ProgramG4\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var a := new GR4<long>();\n"
        "      a.P := lambda(x: int) => x * 3;\n"
        "      acc := acc + a.P(1);\n"
        "    end;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end ProgramG4;\n";
    expectClean9543(
        runAotModulesChecked(
            {ModuleSource{"LibG4", kLibG4}, ModuleSource{"AppG4", app}},
            "AppG4"),
        "600\n");
}
