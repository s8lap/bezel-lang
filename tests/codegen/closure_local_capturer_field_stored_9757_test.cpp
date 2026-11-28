// Codegen - #9757 (and #9143) / §27.5 + §28.9 (v0.360).
//
// THE ISSUE. A closure local `r` is returned by name (`return r;`) while a
// lambda `w` that captures it is stored into a function-typed class field
// (`h.F := w;`) or an `Array<F>` element. #4198 lets `return r;` hand the
// frame's only reference to the caller and keeps every capturer's env from
// releasing it, which is sound only for an env that dies with the frame. `w`
// outlives it in the field, so calling `h.F()` after the caller released the
// returned closure read freed memory: a heap-use-after-free, freed by
// `bz_closure_release`.
//
// #9143, the same store without a return: a closure local stored into a class
// field was treated as escaping, so the frame never released its own
// reference although the field took one of its own (a leak per call).
//
// THE RULE. §27.5: a closure is a holder of each captured variable, and a
// captured variable lives as long as the closures that capture it. §28.9: a
// runtime-managed value is released once, when its last holder lets go; the
// field is a holder, and so is the caller of `return r;`.
//
// `runAotChecked` runs each program under ASan/LSan and stdout pins the
// values. Some shapes still leak a residue this issue is not about (named
// below), so those rows bound the leak by that residue instead of demanding
// zero. Every row fails on r30-c1 except the two named CONTROL rows.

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

// The residues these rows bound, none of them this issue's.
// CELL: the 8-byte capture cell of `r`, once per call (#9741: the capturer
// reaches a field), 1600 B in 200 allocations.
// NESTED: the same programs with a FRESH lambda stored (`h.F := lambda() =>
// r() + 100;`) in place of the nested local leak 4200 B on r30-c1.
// STRING: the `string` twin's 7164 B, which the same program storing a FRESH
// lambda (`h.S := lambda() => s + "x";`) leaks on r30-c1 too.
// ASYNC: the async frame's own 15200 B, which the same body without the store
// leaks on r30-c1; ASYNC_RETURN: 18400 B, the same for the issue's async
// shape (the early `return lambda() => 9;` adds 3200 B).
constexpr unsigned long long kCell = 1600;
constexpr unsigned long long kNested = 4200;
constexpr unsigned long long kString = 7200;
constexpr unsigned long long kAsync = 15200;
constexpr unsigned long long kAsyncReturn = 18400;

}  // namespace

// The issue's repro: `w` captures `r`, `h.F := w` on one path, `return r;`.
// r30-c1: heap-use-after-free (lam$1 reads `r` after the caller released it).
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           issue_repro_capturer_stored_on_a_branch_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.F := w;\n"
    "    end if;\n"
    "    if n = 3 then\n"
    "      return lambda() => 9;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "21048\n", kCell);
}

// The store on every path, an early return of a fresh lambda.
// r30-c1: 19800 B leaked in 750 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           capturer_stored_on_every_path_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    h.F := w;\n"
    "    if n = 3 then\n"
    "      return lambda() => 9;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "21250\n", kCell);
}

// The store on a branch and a single `return r;`.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           capturer_stored_on_a_branch_no_early_return_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.F := w;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20798\n", kCell);
}

// The capturer stored on one path and returned on another.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           capturer_stored_and_returned_on_another_path_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.F := w;\n"
    "    end if;\n"
    "    if n = 2 then\n"
    "      return w;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "25798\n", 0);
}

// Two lambdas capture `r`; only `w` is stored.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           two_capturers_one_stored_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var v := lambda() => r() + 1000;\n"
    "    if n = 1 then\n"
    "      h.F := w;\n"
    "    end if;\n"
    "    var x := v();\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20798\n", kCell);
}

// Two lambdas capture `r`, each stored into its own field.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           two_capturers_both_stored_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var v := lambda() => r() + 1000;\n"
    "    if n = 1 then\n"
    "      h.F := w;\n"
    "      h.G := v;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F() + h.G();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "220196\n", kCell);
}

// The capturer is added to an `Array<() -> int>` field.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           capturer_added_to_an_array_field_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.A.Add(w);\n"
    "    end if;\n"
    "    if n = 3 then\n"
    "      return lambda() => 9;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f();\n"
    "    end for;\n"
    "    for var g in h.A do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "5850\n", kCell);
}

// The capturer is declared inside the branch that stores it.
// r30-c1: heap-use-after-free.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           capturer_declared_in_a_nested_if_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    if n = 1 then\n"
    "      var w := lambda() => r() + 100;\n"
    "      h.F := w;\n"
    "    end if;\n"
    "    if n = 3 then\n"
    "      return lambda() => 9;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "21048\n", kNested);
}

// The `string` twin: `return s;` while `h.S` holds a capturer of `s`.
// r30-c1: 30164 B leaked in 1398 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           string_local_capturer_stored_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): string\n"
    "    var s := $\"a{n}\";\n"
    "    var w := lambda() => s + \"x\";\n"
    "    if n = 1 then\n"
    "      h.S := w;\n"
    "    end if;\n"
    "    if n = 3 then\n"
    "      return \"z\";\n"
    "    end if;\n"
    "    return s;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f.Length + h.S().Length;\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "947\n", kString);
}

// #9143's repro: a capture-free closure local stored into a class field.
// r30-c1: 12800 B leaked in 200 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           issue_9143_repro_closure_local_stored_into_a_field_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "type Fn := (int, int) -> int;\n"
    "public class Box\n"
    "  public F: Fn := lambda(x: int, y: int) => 0;\n"
    "end Box;\n"
    "public class C\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var box: Box := new Box();\n"
    "      var b: Fn := lambda(x: int, y: int) => x - y;\n"
    "      box.F := b;\n"
    "      t := t + box.F(1, 2);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n",
        "-200\n", 0);
}

// A closure local stored into the field on each pass of a loop.
// r30-c1: 15200 B leaked in 600 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           closure_local_stored_into_a_field_in_a_loop_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var w := lambda() => n + 100;\n"
    "    for var k in 0 ..< 3 do\n"
    "      h.F := w;\n"
    "    end for;\n"
    "    return lambda() => 1;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20500\n", 0);
}

// A closure local stored into a field and added to an array.
// r30-c1: 15200 B leaked in 600 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           closure_local_stored_into_a_field_and_an_array_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "  public owned L: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var w := lambda() => n + 100;\n"
    "    h.F := w;\n"
    "    if h.L.Count < 3 then\n"
    "      h.L.Add(w);\n"
    "    end if;\n"
    "    return lambda() => 1;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    for var g in h.L do\n"
    "      total := total + g();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20803\n", 0);
}

// A closure local whose captured `k` is written after the store.
// r30-c1: 15200 B leaked in 600 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           capturing_closure_local_stored_into_a_field_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var k := n * 2;\n"
    "    var w := lambda() => k + 100;\n"
    "    h.F := w;\n"
    "    k := k + 1;\n"
    "    return lambda() => 1;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "21000\n", 0);
}

// An iterator stores a closure local into the field before its first yield.
// r30-c1: 15200 B leaked in 600 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           iterator_closure_local_stored_into_a_field_spec_28_9) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Gen(n: int, h: Holder): IEnumerable<int>\n"
    "    var w := lambda() => n + 100;\n"
    "    h.F := w;\n"
    "    yield return w();\n"
    "    yield return 1;\n"
    "  end Gen;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      for var v in Gen(j mod 4, h) do\n"
    "        total := total + v;\n"
    "      end for;\n"
    "      total := total + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "40800\n", 0);
}

// An iterator stores a capturer of `r` on a branch, and yields both.
// r30-c1: 31200 B leaked.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           iterator_capturer_stored_on_a_branch_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Gen(n: int, h: Holder): IEnumerable<int>\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.F := w;\n"
    "    end if;\n"
    "    yield return r();\n"
    "    yield return w();\n"
    "  end Gen;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      for var v in Gen(j mod 4, h) do\n"
    "        total := total + v;\n"
    "      end for;\n"
    "      total := total + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "41298\n", kCell);
}

// The issue's repro in an async body, an await between the store and `return r;`.
// r30-c1: 34400 B leaked in 1250 allocations.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           async_issue_repro_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static async method Tick(): Task<int>\n"
    "    return 1;\n"
    "  end Tick;\n"
    "  public static async method Use(n: int, h: Holder): Task<() -> int>\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      h.F := w;\n"
    "    end if;\n"
    "    var t := await Tick();\n"
    "    if n = 3 then\n"
    "      return lambda() => 9;\n"
    "    end if;\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h).Result;\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "21048\n", kAsyncReturn + kCell);
}

// An async body stores a capturer of `r` before an await.
// r30-c1: 46400 B leaked.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           async_capturer_stored_before_an_await_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static async method Tick(): Task<int>\n"
    "    return 1;\n"
    "  end Tick;\n"
    "  public static async method Use(n: int, h: Holder): Task<() -> int>\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    h.F := w;\n"
    "    var t := await Tick();\n"
    "    return lambda() => t;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h).Result;\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "20700\n", kAsync + kCell);
}

// CONTROL (green on r30-c1): the capturer is returned on another path, never stored.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           control_capturer_returned_not_stored_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    if n = 1 then\n"
    "      return w;\n"
    "    end if;\n"
    "    return r;\n"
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
    "end Program;\n",
        "5500\n", 0);
}

// CONTROL (green on r30-c1): two capturers of `r`, neither stored.
BEZEL_TEST(closure_local_capturer_field_stored_9757,
           control_two_capturers_none_stored_spec_27_5) {
    expectNoUseAfterFree(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public F: () -> int := lambda() => 0;\n"
    "  public G: () -> int := lambda() => 0;\n"
    "  public S: () -> string := lambda() => \"\";\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): () -> int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var v := lambda() => r() + 1000;\n"
    "    if n = 1 then\n"
    "      var y := w();\n"
    "    end if;\n"
    "    var x := v();\n"
    "    return r;\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      var f := Use(j mod 4, h);\n"
    "      total := total + f() + h.F();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "500\n", 0);
}
