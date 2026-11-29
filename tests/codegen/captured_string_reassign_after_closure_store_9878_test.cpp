// Codegen - #9878 / §27.5 + §28.9 + §28.3.3 (v0.360).
//
// THE ISSUE. A lambda stored `t` into a captured `string?` local
// (`var f := lambda() => do s := t; end;`), the enclosing body then
// overwrote `s`, and the program aborted with `refcount over-release
// (string)`. The lambda's store kept no reference of its own (a +0 borrow
// of `t`'s), while the body's store released the old value as if it did,
// and `t`'s capture released it again. The same un-owned cell made the
// frame's own values leak whenever nothing in the frame released them.
//
// THE RULE. §27.5: "Modifications to a captured variable inside the lambda
// are visible outside, and vice versa." §28.9: a `string` is
// runtime-managed and released once, when its last holder lets go;
// §28.3.3: a runtime-managed value carries no classification, so storing
// one into a captured local is legal from either side. The capture cell of
// a `string?` local owns its content exactly as a `string` local's does.
//
// `runAotChecked` runs each program under ASan/LSan: no use-after-free, no
// over-release, no leak; stdout pins the values. Every row except the two
// named controls fails on r30-c1. Other base-green controls (the non-null
// `string` twins, the parameter-itself shape, the no-lambda reassign) are
// corpus candidates, per lane contract 7.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

const char* kPrelude =
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public fn: () -> int := lambda() => 0;\n"
    "end Holder;\n";

// `members` declares `Run(i)`; Main calls it 200 times with i = 0..199 and
// prints the sum.
std::string loopProgram(const std::string& members) {
    return std::string(kPrelude) +
        "public class Program\n" + members +
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      sum += Program.Run(i);\n"
        "      i += 1;\n"
        "    end;\n"
        "    Console.WriteLine(sum);\n"
        "    return 0;\n"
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

}  // namespace


// The issue's repro, verbatim: the closure stores `t`, the body overwrites `s`, prints 2.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           issue_repro_closure_stores_then_body_overwrites_spec_27_5) {
    expectClean(
        "module M; import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := \"abc\" + 1.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    s := \"x\" + 2.ToString();          // the enclosing body reassigns the captured string\n"
        "    Console.WriteLine(s!.Length);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "2\n");
}

// The issue's loop variant (`a09b`): the same shape on every pass of a loop in Main. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           issue_loop_variant_in_main_spec_28_9) {
    expectClean(
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "class Holder\n"
        "  public cur: Pt?;\n"
        "  public constructor() this.cur := null; end constructor;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(v: int): owned Pt => new Pt(v);\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var t := \"abc\" + i.ToString();\n"
        "      var s: string? := null;\n"
        "      var f := lambda() => do s := t; end;\n"
        "      f();\n"
        "      s := \"x\" + i.ToString();\n"
        "      sum += s!.Length;\n"
        "      i += 1;\n"
        "    end;\n"
        "    Console.WriteLine(sum);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "690\n");
}

// The closure stores, then the frame stores; 200 calls. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           closure_stores_then_frame_stores_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// The reverse order: the frame stores, then the closure stores `t` (the frame's value leaked on r30-c1). Sum 1090.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           frame_stores_then_closure_stores_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    s := \"x\" + i.ToString();\n"
        "    f();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "1090\n");
}

// The closure stores the same value twice before the frame stores. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           closure_stores_twice_then_frame_stores_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// The closure stores a fresh string on each of two calls (each displaced value leaked on r30-c1). Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           closure_stores_fresh_values_twice_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := \"y\" + i.ToString(); end;\n"
        "    f();\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// A nested lambda stores into the outer frame's `string?`. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           nested_lambda_stores_then_frame_stores_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do\n"
        "      var g := lambda() => do s := t; end;\n"
        "      g();\n"
        "    end;\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// A `string?` local initialised from a parameter, stored by the closure from a captured `string` parameter. Sum 1290.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           captured_parameter_stored_then_frame_stores_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Go(t: string, s0: string?): int\n"
        "    var s: string? := s0;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    s := \"x\" + t;\n"
        "    return s!.Length;\n"
        "  end Go;\n"
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    return Program.Go(t, null);\n"
        "  end Run;\n"),
        "1290\n");
}

// The writing closure escapes into a function-typed field. Sum 890.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           escaping_closure_in_field_stores_then_frame_stores_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var h := new Holder();\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    h.fn := lambda() => do s := t; return 1; end;\n"
        "    var k := h.fn();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length + k;\n"
        "  end Run;\n"),
        "890\n");
}

// A second lambda reads the cell after the frame's store: the cell is shared by two envs. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           second_lambda_reads_after_frame_store_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    var g := lambda() => s!.Length;\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return g();\n"
        "  end Run;\n"),
        "690\n");
}

// The closure stores `null` over the frame's string (which leaked on r30-c1). Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           closure_stores_null_then_frame_stores_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var s: string? := \"w\" + i.ToString();\n"
        "    var f := lambda() => do s := null; end;\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// Two lambdas write the shared cell, the second a fresh string (which leaked on r30-c1). Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           two_lambdas_write_the_shared_cell_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    var g := lambda() => do s := \"z\" + i.ToString(); end;\n"
        "    f();\n"
        "    g();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// A non-null initializer, then the closure stores, then the frame stores. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           non_null_initializer_closure_then_frame_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := \"w\" + i.ToString();\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// A `string?` with no initializer. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           no_initializer_closure_then_frame_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string?;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// The closure stores, and the body returns the local by name (use-after-free on r30-c1). Sum 1090.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           closure_stores_then_local_returned_by_name_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Get(i: int): string?\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    return s;\n"
        "  end Get;\n"
        "  public static method Run(i: int): int\n"
        "    var r := Program.Get(i);\n"
        "    return r!.Length;\n"
        "  end Run;\n"),
        "1090\n");
}

// The capture site sits inside a loop: a fresh env per pass over one cell. Sum 1200.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           capture_inside_a_loop_then_frame_stores_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var k := 0;\n"
        "    var n := 0;\n"
        "    while k < 3 do\n"
        "      var f := lambda() => do s := t; end;\n"
        "      f();\n"
        "      s := \"x\" + k.ToString();\n"
        "      n += s!.Length;\n"
        "      k += 1;\n"
        "    end;\n"
        "    return n;\n"
        "  end Run;\n"),
        "1200\n");
}

// The closure reads the cell (`s ?? t`) and stores it, twice. Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           closure_coalesces_into_the_cell_twice_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := s ?? t; end;\n"
        "    f();\n"
        "    f();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "690\n");
}

// The `string?` local is declared inside a lambda body and written by a nested lambda. Sum 1290.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           local_declared_in_lambda_written_by_nested_lambda_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var f := lambda(): int => do\n"
        "      var s: string? := null;\n"
        "      var g := lambda() => do s := t; end;\n"
        "      g();\n"
        "      s := \"x\" + t;\n"
        "      return s!.Length;\n"
        "    end;\n"
        "    return f();\n"
        "  end Run;\n"),
        "1290\n");
}

// The writing lambda is returned and called twice after its frame ended. Sum 2180.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           returned_lambda_writes_after_frame_ended_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Make(i: int): () -> int\n"
        "    var s: string? := null;\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var f := lambda(): int => do s := t; return s!.Length; end;\n"
        "    s := \"x\" + i.ToString();\n"
        "    return f;\n"
        "  end Make;\n"
        "  public static method Run(i: int): int\n"
        "    var f := Program.Make(i);\n"
        "    return f() + f();\n"
        "  end Run;\n"),
        "2180\n");
}

// Two lambdas share the cell inside a loop, one writing, one reading (use-after-free on r30-c1). Sum 3670.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           two_lambdas_share_the_cell_in_a_loop_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var n := 0;\n"
        "    var k := 0;\n"
        "    while k < 3 do\n"
        "      var f := lambda() => do s := t; end;\n"
        "      var g := lambda(): int => (s ?? \"\").Length;\n"
        "      f();\n"
        "      n += g();\n"
        "      s := \"x\" + k.ToString();\n"
        "      k += 1;\n"
        "    end;\n"
        "    return n + s!.Length;\n"
        "  end Run;\n"),
        "3670\n");
}

// The frame overwrites before the capture; two lambdas then write `t`, `null`, `t`. Sum 1090.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           frame_writes_before_capture_then_two_lambdas_write_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := \"a\" + i.ToString();\n"
        "    s := \"b\" + i.ToString();\n"
        "    var f := lambda() => do s := t; end;\n"
        "    var g := lambda() => do s := null; end;\n"
        "    f();\n"
        "    g();\n"
        "    f();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "1090\n");
}

// Two writing lambdas and an early return on every other call. Sum 1190.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           two_writing_lambdas_with_an_early_return_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    var g := lambda() => do s := \"z\" + t; end;\n"
        "    f();\n"
        "    if (i mod 2) = 0 then\n"
        "      return s!.Length;\n"
        "    end;\n"
        "    g();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "1190\n");
}

// A lambda that only reads the `string?` (the string and its cell leaked on r30-c1). Sum 690.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           lambda_reads_only_spec_28_9) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var s: string? := \"w\" + i.ToString();\n"
        "    var f := lambda() => s!.Length;\n"
        "    return f();\n"
        "  end Run;\n"),
        "690\n");
}

// #9091's repro: an escaping lambda reads a captured interpolated `string?` local. Sum 1090.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           escaping_reader_of_an_interpolated_local_issue_9091_spec_28_9) {
    expectClean(
        "module P;\n"
        "public class Program\n"
        "  public static method Make(k: int): () -> int\n"
        "    var s: string? := $\"he-{k}\";\n"
        "    return lambda(): int => (s ?? \"\").Length;\n"
        "  end Make;\n"
        "  public static method Run(): int\n"
        "    var t := 0;\n"
        "    for var j in 0..<200 do\n"
        "      var f := Program.Make(j);\n"
        "      t := t + f();\n"
        "    end;\n"
        "    return t;\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Program.Run());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "1090\n");
}

// An async frame: the closure stores between two awaits, then the frame stores. Sum 1090.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           async_frame_closure_stores_between_awaits_spec_27_5) {
    expectClean(
        "module M; import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Run(i: int): Task<int>\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    var a := await Program.Tick();\n"
        "    f();\n"
        "    var b := await Program.Tick();\n"
        "    s := \"x\" + i.ToString();\n"
        "    return s!.Length + a + b;\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      sum += Program.Run(i).Result;\n"
        "      i += 1;\n"
        "    end;\n"
        "    Console.WriteLine(sum);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "1090\n");
}

// An iterator consumed to its end: the closure stores between yields, then the body stores. Sum 1980.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           iterator_closure_stores_between_yields_spec_27_5) {
    expectClean(
        "module M; import System;\n"
        "public class Program\n"
        "  public static method Gen(i: int): IEnumerable<int>\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    yield return 1;\n"
        "    f();\n"
        "    yield return s!.Length;\n"
        "    s := \"x\" + i.ToString();\n"
        "    yield return s!.Length;\n"
        "  end Gen;\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      for var v in Program.Gen(i) do\n"
        "        sum += v;\n"
        "        if v = 4 and i < 0 then break; end;\n"
        "      end for;\n"
        "      i += 1;\n"
        "    end;\n"
        "    Console.WriteLine(sum);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "1980\n");
}

// Control (green on r30-c1): two lambdas each store a different frame string, the frame only reads. Sum 1980.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           control_two_lambdas_store_frame_only_reads_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var u := \"de\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    var g := lambda() => do s := u; end;\n"
        "    f();\n"
        "    var a := s!.Length;\n"
        "    g();\n"
        "    return a + s!.Length;\n"
        "  end Run;\n"),
        "1980\n");
}

// Control (green on r30-c1): the issue's `m02` twin, no store by the frame. Sum 1090.
BEZEL_TEST(captured_string_reassign_after_closure_store_9878,
           control_closure_stores_frame_never_stores_spec_27_5) {
    expectClean(
        loopProgram(
        "  public static method Run(i: int): int\n"
        "    var t := \"abc\" + i.ToString();\n"
        "    var s: string? := null;\n"
        "    var f := lambda() => do s := t; end;\n"
        "    f();\n"
        "    return s!.Length;\n"
        "  end Run;\n"),
        "1090\n");
}
