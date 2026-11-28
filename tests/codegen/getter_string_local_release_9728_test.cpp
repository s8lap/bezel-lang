// Codegen - #9728 / §28.9 + §23.3 (v0.360).
//
// THE ISSUE. A block-bodied property GETTER's `string` local was never
// released: 7000 B / 400 allocations per 200 reads of the issue's repro, even
// though the local was never returned. The output was right; the same body in
// a method was clean.
//
// WHY. Every string-local consumer (the bind-time retain and the scope-end
// release) gates on `currentFn_ == stringReleaseEligibleFn_`. A getter body is
// emitted as its own function by `ensurePropertyAccessorFn` /
// `ensureIndexerBlockGetter`, never through `emitFunctionBody`, and nothing
// pinned the token to it, so no string local in any getter body was analysed.
// §28.9: "every heap object is disposed exactly once".
//
// THE FIX. The two getter emitters run `collectStringReleaseEligible` for their
// own body and pin the token to their function (under a `StringReclaimSetScope`
// so the enclosing body's sets are restored), as the constructor emitter does.
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double release and a use-after-free all flip `r.ran`; stdout pins the values.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}


// Class `Box` carries `getter` as the body of `property Name`; Main reads it
// 200 times and sums the Length.
std::string boxProgram(const std::string& getterBody, const std::string& mods = "") {
    return
        "module M;\n"
        "import System;\n"
        "public class Box\n"
        "  private n: int;\n"
        "  public constructor(x: int) n := x; end constructor;\n"
        "  public " + mods + "property Name: string\n"
        "    get => do\n" + getterBody +
        "    end;\n"
        "  end Name;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var b := new Box(j mod 4);\n"
        "      total := total + b.Name.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// The issue's repro with the by-name `return s;` replaced by a read of `s`
// (the by-name return under a branch is #9712's shape, a separate defect that
// leaks in a METHOD body too). `s` is never returned (n is never 99). Sum 800.
BEZEL_TEST(getter_string_local_release_9728, repro_unreturned_local_spec_28_9) {
    expectClean(boxProgram(
        "      var s := \"k\" + n.ToString();\n"
        "      if n = 99 then return s + \"!\"; end if;\n"
        "      return \"none\";\n"), "800\n");
}

// A getter that only reads its local and returns something else.
BEZEL_TEST(getter_string_local_release_9728, local_read_only_spec_28_9) {
    expectClean(boxProgram(
        "      var s := \"k\" + n.ToString();\n"
        "      var m := s.Length;\n"
        "      return \"none\" + m.ToString();\n"), "1000\n");
}

// The local IS returned on every call: the +1 moves to the caller, so the
// getter must not release it as well (a double release is the wrong fix).
BEZEL_TEST(getter_string_local_release_9728, local_returned_spec_28_9) {
    expectClean(boxProgram(
        "      var s := \"k\" + n.ToString();\n"
        "      return s;\n"), "400\n");
}

// The local is captured by a lambda that is called in the getter.
BEZEL_TEST(getter_string_local_release_9728, local_captured_by_lambda_spec_27_5) {
    expectClean(boxProgram(
        "      var s := \"k\" + n.ToString();\n"
        "      var f := lambda() => s.Length;\n"
        "      return \"none\" + f().ToString();\n"), "1000\n");
}

// A static property's getter.
BEZEL_TEST(getter_string_local_release_9728, static_property_spec_28_9) {
    JitResult r = runAotChecked(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static property Name: string\n"
        "    get => do\n"
        "      var s := \"k\" + (7).ToString();\n"
        "      return \"none\" + s.Length.ToString();\n"
        "    end;\n"
        "  end Name;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Program.Name.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}

// An indexer getter's local (the twin emitter, `ensureIndexerBlockGetter`),
// and an assignment to its string index parameter, which needs the co-gated
// parameter retain so the caller's string is not freed.
BEZEL_TEST(getter_string_local_release_9728, indexer_getter_spec_28_9) {
    JitResult r = runAotChecked(
        "module M;\n"
        "import System;\n"
        "public class Table\n"
        "  public property [key: string]: string\n"
        "    get => do\n"
        "      var s := key + \"!\";\n"
        "      key := key + \"?\";\n"
        "      if s.Length = 0 then return \"x\"; end if;\n"
        "      return \"none\";\n"
        "    end;\n"
        "  end;\n"
        "end Table;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := new Table();\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + t[\"ab\"].Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    didNotCrash(r, 0, "800\n");
    assertNoLeak(r);
}
