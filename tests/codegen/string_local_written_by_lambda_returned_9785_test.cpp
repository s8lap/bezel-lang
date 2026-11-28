// Codegen - #9785 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A `string` local that a non-escaping lambda WRITES and that the
// body also returns by name leaked the string the local held on every path
// that did not take that return (and, for an inline `out var` recipient, on
// the return path too). §27.5: "Captured variables are heap-allocated in a
// closure object ... Modifications to a captured variable inside the lambda
// are visible outside, and vice versa", so the capture cell holds the local's
// one reference; §28.9 releases a runtime-managed reference exactly once,
// when its last holder lets go. Shapes from review r43-rev-c214-9773 §4:
// p01 (a lambda that reads and writes `t := t + "r"`) and p17 (an inline
// `out var` recipient written by a deeper lambda).
//
// WHY. #9727 gave a captured, never-written `string` local returned by name a
// release of its own on every exit (the owner scope's deferred content
// release, `capturedCellContentRelease`) and made each `return` of it mint the
// caller's reference. A WRITTEN local kept the #4198 transfer: the envdtor's
// release suppressed, `return t;` handing over the frame's reference and
// ERASING the scope's deferred release from the dispose stack, so every exit
// lowered after that return released nothing. The `out var` recipient was
// worse: its return already minted the caller's reference, and the erase
// still removed the deferred release, so even the returning path leaked.
//
// THE FIX. (1) `capturedStringReturnedOwned` admits a written local: every
// write to a non-nullable `string` local or capture cell releases the value it
// displaces (lowerStringLocalReassign), so the cell owns exactly one reference
// to whatever it holds, and the deferred release reads the cell's CURRENT
// content. (2) A `string` return that MINTED the caller's reference keeps the
// returned slot's deferred cell-content release: it took nothing from the
// frame.
//
// Each row runs the program on a plain build (`runAot`) and under ASan/LSan
// (`runAotChecked`), 200 calls with n = j mod 8, and the program prints the
// summed length of the returned strings. Every row but the last leaked on
// r30-c1 f1eca3ac0.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// `Use(p, n)` is the method under test; `extra` adds members before it. Main
// sums the lengths of 200 results.
std::string program(const std::string& useBody,
                    const std::string& extra = "") {
    std::string s =
        "module M;\n"
        "import System;\n"
        "public class Program\n";
    s += extra;
    s += "  public static method Use(p: string, n: int): string\n";
    s += useBody;
    s += "  end Use;\n"
         "  public static method Main(): int\n"
         "    var total := 0;\n"
         "    for var j in 0 ..< 200 do\n"
         "      total := total + Use(\"pp\" + j.ToString(), j mod 8).Length;\n"
         "    end for;\n"
         "    Console.WriteLine($\"{total}\");\n"
         "    return 0;\n"
         "  end Main;\n"
         "end Program;\n";
    return s;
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
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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
    JitResult plain = runAot(src);
    didNotCrash(plain, out);
    JitResult checked = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(checked));
    didNotCrash(checked, out);
    assertNoLeak(checked);
}

}  // namespace

// The issue's shape (a), probe p01: the lambda reads and writes the local in
// a deeper scope; `return t;` when n = 3, else `t + "e"`. Leaked 350
// allocations on r30-c1. Expected 1415.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           issue_repro_read_write_deeper_returned_under_branch_spec_27_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"r\"; end;\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return t + \"e\";\n"), "1415\n");
}

// The paths that do not return the local return a literal: the cell's string
// is given back only by the owner scope's release. Expected 336.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           read_write_deeper_other_paths_return_literal_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"r\"; end;\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"e\";\n"), "336\n");
}

// The lambda in the local's OWN scope (no deeper scope): the #4198
// suppressed envdtor release left nothing to give the string back on the
// paths that return the literal. Expected 336.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           read_write_same_scope_returned_under_branch_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    var f := lambda() => do t := t + \"r\"; end;\n"
        "    f();\n"
        "    if n = 3 then\n"
        "      return t;\n"
        "    end if;\n"
        "    return \"e\";\n"), "336\n");
}

// The issue's shape (c), probe p17: an inline `out var` recipient (§22.4)
// written by a deeper lambda and returned under a branch. Its return minted
// the caller's reference AND erased the deferred release, so every path
// leaked (400 allocations on r30-c1). Expected 836.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           issue_repro_inline_out_var_written_deeper_returned_spec_22_4) {
    expectClean(program(
        "    if Get(p, out var t) then\n"
        "      if n > 1 then\n"
        "        var f := lambda() => do t := p + \"L\"; end;\n"
        "        f();\n"
        "        if n = 3 then\n"
        "          return t;\n"
        "        end if;\n"
        "      end if;\n"
        "      var m := t.Length;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "  public static method Get(p: string, out r: string): bool\n"
        "    r := p + \"o\";\n"
        "    return true;\n"
        "  end Get;\n"), "836\n");
}

// A frame write of a BORROWED value before the capture (`t := p;`): the
// reassignment retains `p`, so the cell still owns one reference to what it
// holds. Expected 311.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           frame_write_of_borrow_before_capture_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    t := p;\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"r\"; end;\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"e\";\n"), "311\n");
}

// Two lambdas write the one cell (§27.5: one variable, one cell), called
// f, g, f. Expected 1715.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           two_writing_lambdas_share_the_cell_spec_27_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"r\"; end;\n"
        "      var g := lambda() => do t := t + \"q\"; end;\n"
        "      f(); g(); f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return t + \"e\";\n"), "1715\n");
}

// A `return t;` lowered BEFORE the capture site (n = 2) and one after it
// (n = 5): neither may take the other paths' release with it. Expected 448.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           return_before_and_after_the_capture_site_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n = 2 then\n"
        "      return t;\n"
        "    end if;\n"
        "    if n > 2 then\n"
        "      var f := lambda() => do t := t + \"r\"; end;\n"
        "      f();\n"
        "      if n = 5 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"e\";\n"), "448\n");
}

// The capture site inside a `for` body that returns the local from the loop
// when n = 3. Expected 336.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           capture_inside_loop_returned_from_the_loop_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    for var i in 0 ..< n do\n"
        "      var f := lambda() => do t := t + \"r\"; end;\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end for;\n"
        "    return \"e\";\n"), "336\n");
}

// Control (clean on r30-c1 too): the frame overwrites the local after the
// capture and returns it on every path. Expected 1215.
BEZEL_TEST(string_local_written_by_lambda_returned_9785,
           control_frame_write_after_capture_returned_on_every_path_spec_27_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"r\"; end;\n"
        "      f();\n"
        "      t := p;\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "      t := t + \"z\";\n"
        "    end if;\n"
        "    return t;\n"), "1215\n");
}
