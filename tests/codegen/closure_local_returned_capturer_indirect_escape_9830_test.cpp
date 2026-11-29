// Codegen - #9830 / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A closure local `r` is returned by name (`return r;`) while a
// lambda `w` that captures it reaches a holder that outlives the frame - a
// function-typed class field, a `scoped` field, an `Array<F>` element - by a
// route other than a direct store: through another lambda that captures `w`,
// through an alias, through a helper's `scoped` parameter, or as a fresh
// lambda in a value position. #4198 lets `return r;` hand the frame's only
// reference to the caller and keeps the capturer's env from releasing it,
// which is sound only for an env that dies with the frame. #9757 gave a
// capturer stored STRAIGHT into the holder a reference of its own; every
// other route still read freed memory once the caller let go of `r`: a
// heap-use-after-free, freed by `bz_closure_release`.
//
// THE RULE. §27.5: a closure is a holder of each captured variable, and a
// captured variable lives as long as the closures that capture it. §28.9: a
// runtime-managed value is released once, when its last holder lets go.
//
// `runAotChecked` runs each program under ASan/LSan, 200 calls, and stdout
// pins the values. Some shapes still leak a residue this issue is not about,
// so those rows bound the leak by that residue instead of demanding zero.
// Every bound is MEASURED on the same program with `return r;` replaced by
// a fresh lambda (`return lambda() => n + 1;`), which no closure local is
// returned by name in, so neither r30-c1 nor this fix changes it. Every row
// fails on r30-c1 except the two named CONTROL rows.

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

// The residues these rows bound, none of them this issue's (see the header).
// CELL: the 8-byte capture cell of `r`, once per call (#9741), 1600 B.
// OUTER_CELL: the 8-byte cell of `w` in the fresh lambda that captures it,
// once per storing call, 400 B.
// CHAIN: the depth-2 chain's cells, 3600 B.
// LAMBDA_OF_LAMBDA: `h.F := mk();` - the stored call result and its cells,
// 14200 B.
// ALIAS_RETURNED: the `return w2;` path's residue, 5400 B, measured instead
// on the same program WITHOUT the store, identical on r30-c1 and the fix.
// STRING_CLOSURE / RECORD_CLOSURE: the `() -> string` and `() -> Pt`
// closures' string residues, 8764 B and 50788 B.
constexpr unsigned long long kCell = 1600;
constexpr unsigned long long kOuterCell = 400;
constexpr unsigned long long kChain = 3600;
constexpr unsigned long long kLambdaOfLambda = 14200;
constexpr unsigned long long kAliasReturned = 5400;
constexpr unsigned long long kStringClosure = 8764;
constexpr unsigned long long kRecordClosure = 50788;

}  // namespace

// The issue's repro: `h.F := lambda() => w() + 1;` on one path, `return r;`.
// r30-c1: heap-use-after-free (lam$1 reads `r` after the caller released it).
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           issue_repro_capturer_reaches_the_field_through_a_lambda_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.F := lambda() => w() + 1;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20997\n", kCell + kOuterCell);
}

// The issue's alias shape: `var w2 := w; h.F := w2;`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_reaches_the_field_through_an_alias_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      var w2 := w;\n"
    "      h.F := w2;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20798\n", kCell);
}

// An alias chain of two: `var w2 := w; var w3 := w2; h.F := w3;`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_reaches_the_field_through_an_alias_chain_of_two_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      var w2 := w;\n"
    "      var w3 := w2;\n"
    "      h.F := w3;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20798\n", kCell);
}

// Depth 2: `w2` captures `w`, and a fresh lambda capturing `w2` is stored.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_reaches_the_field_through_a_capturer_of_a_capturer_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var w2 := lambda() => w() + 1;\n"
    "    if n = 1 then\n"
    "      h.F := lambda() => w2() + 1;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "21196\n", kChain);
}

// A lambda of a lambda: `var mk := lambda() => lambda() => w() + 1; h.F := mk();`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_reaches_the_field_through_a_lambda_returned_by_a_lambda_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var mk := lambda() => lambda() => w() + 1;\n"
    "    if n = 1 then\n"
    "      h.F := mk();\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20997\n", kLambdaOfLambda);
}

// `Array<F>.Add` of an alias: `var w2 := w; h.A.Add(w2);`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_added_to_an_array_field_through_an_alias_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      var w2 := w;\n"
    "      h.A.Add(w2);\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "5600\n", kCell);
}

// `Array<F>.Add` of a fresh lambda that captures `w`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_reaches_an_array_field_through_a_lambda_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.A.Add(lambda() => w() + 1);\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "5650\n", kCell + kOuterCell);
}

// A field store through a helper's `scoped` parameter: `h.Put(w);`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_stored_through_a_scoped_parameter_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public scoped G: () -> int := lambda() => 0;\n"
    "  public method Put(scoped g: () -> int)\n"
    "    G := g;\n"
    "  end Put;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.Put(w);\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.G();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20798\n", kCell);
}

// A FRESH capturer of `r` passed to the helper: `h.Put(lambda() => r() + 7);`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           fresh_capturer_stored_through_a_scoped_parameter_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public scoped G: () -> int := lambda() => 0;\n"
    "  public method Put(scoped g: () -> int)\n"
    "    G := g;\n"
    "  end Put;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.Put(lambda() => r() + 7);\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.G();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "2291\n", kCell);
}

// The alias is returned on one path (`return w2;`) and stored on another.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           capturer_alias_returned_on_one_path_stored_on_another_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var w2 := w;\n"
    "    if n = 2 then\n"
    "      return w2;\n"
    "    end if;\n"
    "    if n = 1 then\n"
    "      h.F := w2;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "25798\n", kAliasReturned);
}

// The `() -> string` closure-local kind, through an alias.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           string_closure_local_capturer_aliased_then_stored_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> string\n"
    "    var r := lambda() => $\"r{n}\";\n"
    "    var w := lambda() => r() + \"w\";\n"
    "    if n = 1 then\n"
    "      var w2 := w;\n"
    "      h.S := w2;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f().Length + h.S().Length;\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "997\n", kStringClosure);
}

// The record-returning closure-local kind (`() -> Pt`), through an alias.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           record_closure_local_capturer_aliased_then_stored_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public record Pt(X: int, Y: string);\n"
    "public class Holder\n"
    "  public F: () -> Pt := lambda() => new Pt(0, \"\");\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> Pt\n"
    "    var r := lambda() => new Pt(n + 1, $\"p{n}\");\n"
    "    var w := lambda() => new Pt(r().X + 100, r().Y + \"w\");\n"
    "    if n = 1 then\n"
    "      var w2 := w;\n"
    "      h.F := w2;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f().X + h.F().X + h.F().Y.Length;\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "21395\n", kRecordClosure);
}

// CONTROL (green on r30-c1): the alias is only called; nothing outlives the frame.
// Exactly once, no leak.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           control_alias_only_called_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var w2 := w;\n"
    "    var x := w2();\n"
    "    if x = 0 then\n"
    "      h.F := lambda() => 5;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "500\n", 0);
}

// CONTROL (green on r30-c1): the capturer is passed to a call-bounded parameter.
// Exactly once, no leak.
BEZEL_TEST(closure_local_returned_capturer_indirect_escape_9830,
           control_capturer_passed_to_a_call_bounded_parameter_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var x := Program.Call(w);\n"
    "    if x = 0 then\n"
    "      h.F := lambda() => 5;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Call(g: () -> int): int\n"
    "    return g();\n"
    "  end Call;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "500\n", 0);
}
