// Codegen - #9792 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A `string` local WRITTEN (not read) by a lambda formed in the
// local's OWN scope, and returned by name under a branch, leaked the string in
// its capture cell on every call. A lambda that only writes `t` is not an
// escape for the string-release walk, so `t` keeps a scope-end release, which
// the capture rebinds onto the cell holder, where it releases nothing (#9773).
// The env's content release is suppressed because `t` is returned by name
// (#4198), and #9727's owner-scope release declined a local the walk kept
// releasable, so nothing gave the cell's string back. (The same program with
// the lambda in a deeper scope was clean: #3752's deferred release covers it.)
//
// THE FIX. The owner scope's deferred release of the cell's content
// (#9727's `capturedStringReturnedOwned`) covers this local too: it releases
// the cell's current string once, on every exit after the capture site (or the
// pre-boxing slot on a path that never reached it), and every `return t;`
// mints the caller's reference (#9712). §28.9: a runtime-managed value is
// released once, when its last holder lets go; §27.5: the lambda and the frame
// share one variable.
//
// `runAotChecked` runs each program under ASan/LSan, so a leak (the bug), an
// over-release and a use-after-free all flip the row. Main calls Use 200
// times with `n = j mod 8` and prints the summed lengths.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

const char* kHead =
    "module M;\n"
    "import System;\n"
    "public class Program\n"
    "  public static async method Tick(): Task<int>\n"
    "    return 1;\n"
    "  end Tick;\n";

std::string program(const std::string& sig, const std::string& body,
                    const std::string& call) {
    return std::string(kHead) + "  " + sig + "\n" + body +
           "  end Use;\n"
           "  public static method Main(): int\n"
           "    var total := 0;\n"
           "    for var j in 0 ..< 200 do\n"
           "      total := total + " + call + ".Length;\n"
           "    end for;\n"
           "    Console.WriteLine($\"{total}\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string syncProgram(const std::string& body) {
    return program("public static method Use(p: string, n: int): string",
                   body, "Use(\"pp\" + j.ToString(), j mod 8)");
}

std::string asyncProgram(const std::string& body) {
    return program(
        "public static async method Use(p: string, n: int): Task<string>",
        body, "Use(\"pp\" + j.ToString(), j mod 8).Result");
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs)) {
        bytes = 0;
        allocs = 0;
    }
    if (allocs != 0 || bytes != 0)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro: a same-scope lambda that only writes `t`, run once; `t` returned on `n = 3` only. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           issue_repro_write_only_lambda_branch_return_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}

// The lambda writes `t` twice. Expected stdout "336\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           two_writes_in_the_lambda_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    var f := lambda() => do t := p + \"r\"; t := p + \"rr\"; end;\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "336\n");
}

// The frame writes `t` before the lambda is formed. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           frame_write_before_the_lambda_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    t := p + \"w\";\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}

// An exit before the capture site (`n = 5`) as well as the branch return after it. Expected stdout "423\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           return_before_the_capture_site_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    if n = 5 then\n"
            "      return t;\n"
            "    end if;\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "423\n");
}

// The branch return runs before the lambda's write; the write runs on the other calls. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           return_then_write_order_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    f();\n"
            "    return \"e\";\n"),
        "311\n");
}

// The write is in a lambda nested inside the same-scope lambda. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           nested_lambda_is_the_writer_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    var f := lambda() => do var g := lambda() => do t := p + \"r\"; end; g(); end;\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}

// The lambda is formed but never run, so the cell keeps the initial value. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           lambda_formed_but_never_called_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}

// `t` starts as a borrow of the parameter. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           borrowed_initializer_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p;\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}

// The lambda runs twice; each run displaces the previous value. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           lambda_called_twice_spec_27_5) {
    expectClean(
        syncProgram(
            "    var t := p + \"x\";\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    f();\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}

// Async: an await between the lambda's write and the branch return. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           async_await_between_write_and_return_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var t := p + \"x\";\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    f();\n"
            "    var w := await Tick();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}

// Async: the lambda is formed after an await. Expected stdout "311\n".
BEZEL_TEST(string_local_written_capture_returned_9792,
           async_capture_after_an_await_spec_30_1) {
    expectClean(
        asyncProgram(
            "    var t := p + \"x\";\n"
            "    var w := await Tick();\n"
            "    var f := lambda() => do t := p + \"r\"; end;\n"
            "    f();\n"
            "    if n = 3 then\n"
            "      return t;\n"
            "    end if;\n"
            "    return \"e\";\n"),
        "311\n");
}
