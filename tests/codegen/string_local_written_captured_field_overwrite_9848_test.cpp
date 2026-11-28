// Codegen - #9848 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A `string` local that is WRITTEN (`s := s + "..."`) and captured
// by an ESCAPING lambda stored in a field was freed by the displaced env's
// destructor when the field was overwritten, while the declaring method kept
// using the local: `h.fn := lambda() => s.Length; h.fn := lambda() => 1;
// s := s + "yyyy"; return s.Length;` read freed memory (ASan
// heap-use-after-free on the cell's string, freed by the env's destructor).
//
// THE RULE. §27.5: a closure is a holder of each captured variable, and a
// captured variable lives as long as its declaring scope. §28.9: a
// runtime-managed reference is released once, when its last holder lets go.
// A written captured `string` has one live reference at a time, the one the
// capture cell holds for its current content; the cell, and with it the
// content, goes when its last holder (an env or the declaring frame) lets go.
// A displaced env no longer frees what the frame still reads, and the frame
// no longer leaks what the env left behind.
//
// `runAotChecked` runs the program under ASan/LSan: no use-after-free, no
// over-release, no leak; stdout pins the values. Every row fails on r30-c1.
// Base-green controls (the never-overwritten twin, the write-before-capture
// twin, and the replace-then-break iterator row that #9822 already fixed
// on r30-c1) live in the conformance corpus candidates, per lane contract 7.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

const char* kPrelude =
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public fn: () -> int := lambda() => 0;\n"
    "end Holder;\n";

// `members` declares the helpers and `Run(h, n)`; Main calls `Run` 200 times
// with n = 0..199 on one Holder and prints the sum plus `h.fn()`.
std::string syncProgram(const std::string& members) {
    return std::string(kPrelude) +
        "public class Program\n" + members +
        "  public static method Main()\n"
        "    var h := new Holder();\n"
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      t := t + Program.Run(h, i);\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(t + h.fn());\n"
        "  end Main;\n"
        "end Program;\n";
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

// LeakSanitizer counted nothing: it prints a SUMMARY line only on a leak.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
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

// A capture made on only some calls leaves the capture CELL of the skipped
// calls unreclaimed (the never-overwritten twin leaks the same bytes on
// r30-c1), a separate defect; ASan with LeakSanitizer OFF still pins the
// use-after-free this issue is about.
void expectNoUseAfterFree(const std::string& src, const std::string& out) {
    JitResult r = runAotCheckedLenient(src);
    didNotCrash(r, out);
}

}  // namespace

// The issue's repro: the field's env is displaced, then `s` is written and read. Sum 1490 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           issue_repro_field_overwritten_then_string_written_spec_27_5) {
    expectClean(
        syncProgram(
        "  public static method Run(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    h.fn := lambda() => 1;\n"
        "    s := s + \"yyyy\";\n"
        "    return s.Length;\n"
        "  end Run;\n"),
        "1491\n");
}

// The field is overwritten by a callee, out of the declaring method's sight. Sum 1490 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           field_overwritten_from_a_callback_spec_27_5) {
    expectClean(
        syncProgram(
        "  public static method Reset(h: Holder)\n"
        "    h.fn := lambda() => 1;\n"
        "  end Reset;\n"
        "  public static method Run(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    Program.Reset(h);\n"
        "    s := s + \"yyyy\";\n"
        "    return s.Length;\n"
        "  end Run;\n"),
        "1491\n");
}

// `s` is written after the capture, copied into `u`, then written again after the overwrite. Sum 3180 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           written_after_capture_and_copied_spec_28_9) {
    expectClean(
        syncProgram(
        "  public static method Run(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    s := s + \"yyyy\";\n"
        "    var u := s;\n"
        "    h.fn := lambda() => 1;\n"
        "    s := s + \"w\";\n"
        "    return u.Length + s.Length;\n"
        "  end Run;\n"),
        "3181\n");
}

// The escaping lambda itself writes `s`; it runs once, the field is overwritten, `s` is written again. Sum 1980 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           capturer_itself_writes_the_local_spec_27_5) {
    expectClean(
        syncProgram(
        "  public static method Run(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => do s := s + \"a\"; return s.Length; end;\n"
        "    var a := h.fn();\n"
        "    h.fn := lambda() => 1;\n"
        "    s := s + \"b\";\n"
        "    return a + s.Length;\n"
        "  end Run;\n"),
        "1981\n");
}

// A throw between the capture and the write, caught in the declaring method (every third call). Sum 1289 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           throw_between_capture_and_write_caught_in_method_spec_28_9) {
    expectClean(
        syncProgram(
        "  public static method Boom(n: int): int\n"
        "    if n mod 3 = 0 then throw new InvalidOperationException(\"b\"); end;\n"
        "    return n;\n"
        "  end Boom;\n"
        "  public static method Run(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    try\n"
        "      var q := Program.Boom(n);\n"
        "      s := s + \"yyyy\";\n"
        "    catch\n"
        "      Exception => s := s + \"z\";\n"
        "    end try;\n"
        "    h.fn := lambda() => 1;\n"
        "    return s.Length;\n"
        "  end Run;\n"),
        "1290\n");
}

// The throw leaves the declaring method for its caller (every third call). Sum 1327 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           throw_between_capture_and_write_unwinds_the_method_spec_28_9) {
    expectClean(
        syncProgram(
        "  public static method Boom(n: int): int\n"
        "    if n mod 3 = 0 then throw new InvalidOperationException(\"b\"); end;\n"
        "    return n;\n"
        "  end Boom;\n"
        "  public static method Run2(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    var q := Program.Boom(n);\n"
        "    s := s + \"yyyy\";\n"
        "    h.fn := lambda() => 1;\n"
        "    return s.Length;\n"
        "  end Run2;\n"
        "  public static method Run(h: Holder, n: int): int\n"
        "    try\n"
        "      return Program.Run2(h, n);\n"
        "    catch\n"
        "      Exception => return 5;\n"
        "    end try;\n"
        "  end Run;\n"),
        "1328\n");
}

// The capturer sits in a local `Array`, cleared before `s` is written. Sum 1490.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           capture_in_a_built_in_array_cleared_spec_28_9) {
    expectClean(
        syncProgram(
        "  public static method Run(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    var a := new Array<() -> int>();\n"
        "    a.Add(lambda() => s.Length);\n"
        "    a.Clear();\n"
        "    s := s + \"yyyy\";\n"
        "    return s.Length;\n"
        "  end Run;\n"),
        "1490\n");
}

// The capture and the overwrite run on even `n` only; `s` is written on every call. Sum 1490 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           capture_on_one_branch_only_spec_27_5) {
    expectNoUseAfterFree(
        syncProgram(
        "  public static method Run(h: Holder, n: int): int\n"
        "    var s := \"x\" + n.ToString();\n"
        "    if n mod 2 = 0 then\n"
        "      h.fn := lambda() => s.Length;\n"
        "      h.fn := lambda() => 1;\n"
        "    end if;\n"
        "    s := s + \"yyyy\";\n"
        "    return s.Length;\n"
        "  end Run;\n"),
        "1491\n");
}

// An async frame: the field is overwritten and `s` written across two awaits. Sum 1890 + 1.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           async_frame_field_overwritten_across_await_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public fn: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Run(h: Holder, n: int): Task<int>\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    var a := await Program.Tick();\n"
        "    h.fn := lambda() => 1;\n"
        "    s := s + \"yyyy\";\n"
        "    var b := await Program.Tick();\n"
        "    return s.Length + a + b;\n"
        "  end Run;\n"
        "  public static method Main()\n"
        "    var h := new Holder();\n"
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      t := t + Program.Run(h, i).Result;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(t + h.fn());\n"
        "  end Main;\n"
        "end Program;\n",
        "1891\n");
}

// An iterator consumed to its end: the `for` body overwrites the field between the yields. One call, n = 7: 1 + 6.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           iterator_field_overwritten_in_the_for_body_spec_27_5) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public fn: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Gen(h: Holder, n: int): IEnumerable<int>\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    yield return 1;\n"
        "    s := s + \"yyyy\";\n"
        "    yield return s.Length;\n"
        "  end Gen;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var v in Program.Gen(h, 7) do\n"
        "      total := total + v;\n"
        "      h.fn := lambda() => 1;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "7\n");
}

// An iterator abandoned by `break` on every third call, the field never overwritten by the consumer. Sum 6180.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           iterator_abandoned_by_break_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public fn: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Gen(h: Holder, n: int): IEnumerable<int>\n"
        "    var s := \"x\" + n.ToString();\n"
        "    s := s + \"pp\";\n"
        "    h.fn := lambda() => s.Length;\n"
        "    yield return s.Length;\n"
        "    h.fn := lambda() => 1;\n"
        "    s := s + \"yyyy\";\n"
        "    yield return s.Length;\n"
        "    yield return 9;\n"
        "  end Gen;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    var i := 0;\n"
        "    while i < 300 do\n"
        "      for var v in Program.Gen(h, i) do\n"
        "        total := total + v;\n"
        "        if i mod 3 = 0 then break; end if;\n"
        "      end for;\n"
        "      total := total + h.fn();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "6180\n");
}

// A manual enumerator disposed after one or two `MoveNext`s. Sum 2357.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           iterator_disposed_after_one_move_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public fn: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Gen(h: Holder, n: int): IEnumerable<int>\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    yield return s.Length;\n"
        "    s := s + \"yyyy\";\n"
        "    yield return s.Length;\n"
        "  end Gen;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    var i := 0;\n"
        "    while i < 300 do\n"
        "      var e := Program.Gen(h, i).GetEnumerator();\n"
        "      if e.MoveNext() then total := total + e.Current; end if;\n"
        "      if i mod 2 = 0 then h.fn := lambda() => 1; end if;\n"
        "      if i mod 4 = 0 then if e.MoveNext() then total := total + e.Current; end if; end if;\n"
        "      e.Dispose();\n"
        "      total := total + h.fn();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "2357\n");
}

// The consumer overwrites the field on even calls and breaks once the value exceeds 5. Sum 4825.
BEZEL_TEST(string_local_written_captured_field_overwrite_9848,
           iterator_break_after_the_overwrite_spec_28_9) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public fn: () -> int := lambda() => 0;\n"
        "  public g: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Gen(h: Holder, n: int): IEnumerable<int>\n"
        "    var s := \"x\" + n.ToString();\n"
        "    h.fn := lambda() => s.Length;\n"
        "    yield return s.Length;\n"
        "    s := s + \"yyyy\";\n"
        "    yield return h.fn();\n"
        "    yield return s.Length;\n"
        "  end Gen;\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    var i := 0;\n"
        "    while i < 300 do\n"
        "      for var v in Program.Gen(h, i) do\n"
        "        total := total + v;\n"
        "        if i mod 2 = 0 then h.fn := lambda() => 1; end if;\n"
        "        if v > 5 then break; end if;\n"
        "      end for;\n"
        "      total := total + h.fn();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "4825\n");
}
