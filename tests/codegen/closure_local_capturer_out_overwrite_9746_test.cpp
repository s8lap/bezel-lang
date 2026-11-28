// Codegen - #9746 / §22.3 + §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A closure local `w` captures another closure (or `string`) local
// `r`. #9736 made the first capture take a reference of its own when `w` can
// be overwritten while the frame still runs, but it recognised only an
// ASSIGNMENT to `w`. Passing `w` as an `out` or `ref` argument overwrites it
// too, so the first capture still handed `r`'s only reference to `w`'s env,
// and the callee's write disposed that env while the frame went on using `r`.
// ASan reported a heap-use-after-free, freed by `bz_closure_release`.
//
// THE RULE. §22.3: an `out` argument is assigned by the callee and copied
// back on normal return, and a `ref` argument is a true alias the callee may
// write. Either write replaces the closure `w` held. §27.5: a closure is a
// holder of each captured variable, and a captured variable lives as long as
// its declaring scope. §28.9: a runtime-managed reference is released once,
// when its last holder lets go.
//
// `runAotChecked` runs the program under ASan/LSan and stdout pins the
// values. Most shapes still leak a residue this issue is not about (named per
// helper below), so those rows bound the leak by the residue instead of
// demanding zero. Every row except the one named control fails on r30-c1.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// A sync `Use(n, h): () -> int`; Main calls it 200 times (n = 0..3 in turn)
// with one shared `Holder` and sums the results. `Mk`/`Mk2`/`MkS` assign
// their `out` formal; `Rf`/`RfS` assign through their `ref` formal; `Rk`
// only reads its `ref` formal.
std::string syncProgram(const std::string& useBody) {
    return
        "module M;\n"
        "import System;\n"
        "public class Holder\n"
        "  public F: () -> int := lambda() => 0;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Mk(out f: () -> int)\n"
        "    f := lambda() => 9;\n"
        "  end Mk;\n"
        "  public static method Mk2(out f: () -> int): int\n"
        "    f := lambda() => 9;\n"
        "    return 1;\n"
        "  end Mk2;\n"
        "  public static method Rf(ref f: () -> int)\n"
        "    f := lambda() => 7;\n"
        "  end Rf;\n"
        "  public static method Rk(ref f: () -> int)\n"
        "    var q := f();\n"
        "  end Rk;\n"
        "  public static method MkS(out f: () -> string)\n"
        "    f := lambda() => \"zz\";\n"
        "  end MkS;\n"
        "  public static method RfS(ref f: () -> string)\n"
        "    f := lambda() => \"q\";\n"
        "  end RfS;\n"
        "  public static method Use(n: int, h: Holder): () -> int\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var h := new Holder();\n"
        "    for var j in 0 ..< 200 do\n"
        "      var f := Use(j mod 4, h);\n"
        "      total := total + f();\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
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

// LeakSanitizer's byte count (0 when it printed no summary).
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

// No use-after-free, no over-release, the right values, and at most
// `maxLeakBytes` leaked. LeakSanitizer stays ON, so a leak above the bound
// fails the row.
void expectNoUseAfterFree(const std::string& src, const std::string& out,
                          unsigned long long maxLeakBytes) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_EQ(leakedBytes(text), 0ull);
}

// The residues these rows bound. CELL: the 8-byte capture cell of `r`, once
// per call (#9741's cell-reclamation family). The assignment twin
// `w := lambda() => 9;` of the issue's repro leaks exactly these 1600 B on
// r30-c1, where it runs clean of any use-after-free. RECIPIENT: the 64-byte
// closure the callee stores, once per call, when the recipient is a `ref`
// argument (#9111) or a local returned by name on another path (#8589). The
// same calls over an uncaptured `w` leak exactly these 12800 B on r30-c1.
constexpr unsigned long long kCell = 1600;
constexpr unsigned long long kRecipient = 12800;

}  // namespace

// The issue's repro: `w` is overwritten by `Mk(out w)` and `r` is called after it. Expected sum 3000.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           issue_repro_out_overwrites_capturer_spec_22_3) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    Program.Mk(out w);\n"
        "    var x := r() + w() + a;\n"
        "    return lambda() => x;\n"), "3000\n", kCell);
}

// The capturer is never called before the `out` call overwrites it. Expected sum 2300.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           out_overwrites_capturer_never_called_spec_22_3) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    Program.Mk(out w);\n"
        "    var x := r() + w();\n"
        "    return lambda() => x;\n"), "2300\n", kCell);
}

// A `ref` callee writes through the alias. Expected sum 2600.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           ref_callee_overwrites_capturer_spec_22_3) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    Program.Rf(ref w);\n"
        "    var x := r() + w() + a;\n"
        "    return lambda() => x;\n"), "2600\n", kCell + kRecipient);
}

// The `out` call is an operand of an initializer expression. Expected sum 3400.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           out_call_inside_an_expression_spec_22_3) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    var z := Program.Mk2(out w) + 1;\n"
        "    var x := r() + w() + a + z;\n"
        "    return lambda() => x;\n"), "3400\n", kCell);
}

// The `out` call is a lambda's expression body, and the lambda runs. Expected sum 3200.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           out_call_in_a_lambda_expression_body_spec_27_5) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    var g := lambda() => Program.Mk2(out w);\n"
        "    var z := g();\n"
        "    var x := r() + w() + a + z;\n"
        "    return lambda() => x;\n"), "3200\n", kCell);
}

// The `ref` call is a statement in a block-bodied lambda, and the lambda runs. Expected sum 2100.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           ref_call_in_a_lambda_statement_body_spec_27_5) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    var g := lambda() => do\n"
        "      Program.Rf(ref w);\n"
        "      return 1;\n"
        "    end;\n"
        "    var z := g();\n"
        "    var x := r() + w() + z;\n"
        "    return lambda() => x;\n"), "2100\n", kCell);
}

// Both locals are declared in a loop body, and every pass overwrites its own capturer. Expected sum 9000.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           out_overwrite_inside_a_loop_spec_28_9) {
    expectNoUseAfterFree(syncProgram(
        "    var x := 0;\n"
        "    for var k in 0 ..< 3 do\n"
        "      var r := lambda() => n + k;\n"
        "      var w := lambda() => r() + 1;\n"
        "      x := x + w();\n"
        "      Program.Mk(out w);\n"
        "      x := x + r() + w();\n"
        "    end for;\n"
        "    return lambda() => x;\n"), "9000\n", 3 * kCell);
}

// The `out` call runs on one branch only (even n). Expected sum 2500.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           out_overwrite_on_one_branch_spec_28_9) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    if n mod 2 = 0 then\n"
        "      Program.Mk(out w);\n"
        "    end if;\n"
        "    var x := r() + w() + a;\n"
        "    return lambda() => x;\n"), "2500\n", kCell);
}

// The capturer is also returned by name on an untaken path, so it counted as a definite escape whose envdtor frees `r`'s cell. Expected sum 3000.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           capturer_returned_on_another_path_spec_27_5) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    if n > 100 then\n"
        "      return w;\n"
        "    end if;\n"
        "    var a := w();\n"
        "    Program.Mk(out w);\n"
        "    var x := r() + w() + a;\n"
        "    return lambda() => x;\n"), "3000\n", kCell + kRecipient);
}

// The local the `out` call overwrote is returned, and `r` is still read first through a field closure. Expected sum 1800.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           overwritten_local_returned_spec_22_3) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    Program.Mk(out w);\n"
        "    h.F := lambda() => r() + a;\n"
        "    return w;\n"), "1800\n", kCell);
}

// The `string` twin: `w` captures a concatenated string and `MkS(out w)` overwrites it. Expected sum 1400.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           string_capturer_out_overwrite_spec_28_9) {
    expectClean(syncProgram(
        "    var s := $\"a{n}\";\n"
        "    var w := lambda() => s + \"x\";\n"
        "    var a := w().Length;\n"
        "    Program.MkS(out w);\n"
        "    var x := s.Length + w().Length + a;\n"
        "    return lambda() => x;\n"), "1400\n");
}

// The `string` twin with no call of `w` before the overwrite. Expected sum 800.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           string_capturer_out_overwrite_never_called_spec_28_9) {
    expectClean(syncProgram(
        "    var s := $\"a{n}\";\n"
        "    var w := lambda() => s + \"x\";\n"
        "    Program.MkS(out w);\n"
        "    var x := s.Length + w().Length;\n"
        "    return lambda() => x;\n"), "800\n");
}

// The overwritten capturer is returned by name on an untaken path after the `out` call. Expected sum 500.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           overwritten_capturer_returned_on_another_path_spec_27_5) {
    expectNoUseAfterFree(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 100;\n"
        "    Program.Mk(out w);\n"
        "    var x := r();\n"
        "    if n > 100 then\n"
        "      return w;\n"
        "    end if;\n"
        "    return lambda() => x;\n"), "500\n", kCell);
}

// The `string` `ref` twin. Expected sum 1200.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           string_capturer_ref_overwrite_spec_22_3) {
    expectNoUseAfterFree(syncProgram(
        "    var s := $\"a{n}\";\n"
        "    var w := lambda() => s + \"x\";\n"
        "    var a := w().Length;\n"
        "    Program.RfS(ref w);\n"
        "    var x := s.Length + w().Length + a;\n"
        "    return lambda() => x;\n"), "1200\n", kRecipient);
}

// An implicit `this` field holds the capturer and is passed `out`: the field store was a definite escape. Expected sum 4800.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           this_field_capturer_out_overwrite_spec_22_3) {
    expectNoUseAfterFree(
        "module M;\n"
        "import System;\n"
        "public class Box\n"
        "  public F: () -> int := lambda() => 0;\n"
        "  public static method Mk(out f: () -> int)\n"
        "    f := lambda() => 9;\n"
        "  end Mk;\n"
        "  public method Set(n: int): int\n"
        "    var r := lambda() => n + 1;\n"
        "    F := lambda() => r() + 10;\n"
        "    var a := F();\n"
        "    Box.Mk(out F);\n"
        "    return a + r() + F();\n"
        "  end Set;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var b := new Box();\n"
        "      total := total + b.Set(j mod 4);\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n", "4800\n", kCell);
}

// CONTROL (green on r30-c1): a `ref` callee that only READS its formal. Expected sum 1900.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           control_ref_callee_only_reads_spec_22_3) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    var a := w();\n"
        "    Program.Rk(ref w);\n"
        "    var x := r() + w() + a;\n"
        "    return lambda() => x;\n"), "1900\n");
}

// fix-forward #9746 (review probe y03). A `ref` callee that only READS its
// formal does not overwrite `w`, so the returned `w` is still its initializer
// lambda and #694's envdtor cell-free of `r`'s capture cell stays armed (§27.5,
// §28.9). Red when every `ref` argument counts as an overwrite (8-byte cell
// leaked per call). Sum: (0+1+2+3)*50 + 2*200 = 700.
BEZEL_TEST(closure_local_capturer_out_overwrite_9746,
           ref_callee_only_reads_returned_capturer_frees_cell_spec_27_5) {
    expectClean(syncProgram(
        "    var r := lambda() => n + 1;\n"
        "    var w := lambda() => r() + 1;\n"
        "    Program.Rk(ref w);\n"
        "    return w;\n"), "700\n");
}
