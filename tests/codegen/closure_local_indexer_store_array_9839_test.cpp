// Codegen - #9839 / §28.9 + §28.11 + §27.5 (v0.360).
//
// THE ISSUE. A closure LOCAL `w` stored into a built-in `Array<F>` element
// through the INDEXER (`h.A[0] := w;`) leaked once per call. The indexer-set
// "stores the reference" (§28.11: the slot takes a reference of its own, the
// collection's free gives it back), like `Add(w)` (#9104) and the class-field
// store `h.F := w;` (#9143). But the closure escape walk treated the indexer
// store as a plain escape, so the frame never released its own reference to
// `w`. §28.9: a runtime-managed value is released once, when its last holder
// lets go; the frame is a holder.
//
// `runAotChecked` runs each program under ASan/LSan: zero leaked bytes, no
// use-after-free, no over-release, and stdout pins the values. Every row fails
// on r30-c1 (a leak).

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

unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

void expectClean(const std::string& src, const std::string& out,
                 unsigned long long maxLeakBytes = 0) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// The 8-byte capture cell of `r`, once per call (#9741): the residue the two
// capturer row bounds; it is not this issue's.
constexpr unsigned long long kCell = 1600;

}  // namespace

// The issue's repro: an indexer store into a FIELD array, the element read
// after the call. r30-c1: 15200 B leaked in 600 allocations.
BEZEL_TEST(closure_local_indexer_store_array_9839,
           issue_repro_field_array_spec_28_11) {
    expectClean(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): int\n"
    "    var w := lambda() => n + 100;\n"
    "    if h.A.Count = 0 then\n"
    "      h.A.Add(lambda() => 0);\n"
    "    end if;\n"
    "    h.A[0] := w;\n"
    "    return w();\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      total := total + Use(j mod 4, h) + h.A[0]();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "40600\n");
}

// The array is a LOCAL of the storing method.
BEZEL_TEST(closure_local_indexer_store_array_9839,
           local_array_spec_28_11) {
    expectClean(
    "module M;\n"
    "import System;\n"
    "public class Program\n"
    "  public static method Use(n: int): int\n"
    "    var a := new Array<() -> int>();\n"
    "    a.Add(lambda() => 0);\n"
    "    var w := lambda() => n + 100;\n"
    "    a[0] := w;\n"
    "    return w() + a[0]();\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var j in 0 ..< 200 do\n"
    "      total := total + Use(j mod 4);\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "40600\n");
}

// The array is a STATIC field.
BEZEL_TEST(closure_local_indexer_store_array_9839,
           static_array_spec_28_11) {
    expectClean(
    "module M;\n"
    "import System;\n"
    "public class Program\n"
    "  public static readonly A: Array<() -> int> := new Array<() -> int>();\n"
    "  public static method Use(n: int): int\n"
    "    var w := lambda() => n + 100;\n"
    "    if A.Count = 0 then\n"
    "      A.Add(lambda() => 0);\n"
    "    end if;\n"
    "    A[0] := w;\n"
    "    return w();\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var j in 0 ..< 200 do\n"
    "      total := total + Use(j mod 4) + A[0]();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "40600\n");
}

// An existing element is OVERWRITTEN by a local, then by another local; the
// displaced element's reference is given back.
BEZEL_TEST(closure_local_indexer_store_array_9839,
           overwrite_existing_element_spec_28_11) {
    expectClean(
    "module M;\n"
    "import System;\n"
    "public class Program\n"
    "  public static method Use(n: int, a: Array<() -> int>): int\n"
    "    var w := lambda() => n + 100;\n"
    "    var v := lambda() => n + 200;\n"
    "    a[0] := w;\n"
    "    a[0] := v;\n"
    "    return w() + a[0]();\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var a := new Array<() -> int>();\n"
    "    a.Add(lambda() => 0);\n"
    "    for var j in 0 ..< 200 do\n"
    "      total := total + Use(j mod 4, a) + a[0]();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "100900\n");
}

// A local `r` captured by TWO lambdas, one stored by the indexer, the other
// called in the frame; the stored one is called after the frame returned.
BEZEL_TEST(closure_local_indexer_store_array_9839,
           two_capturers_of_one_local_spec_27_5) {
    expectClean(
    "module M;\n"
    "import System;\n"
    "public class Holder\n"
    "  public owned A: Array<() -> int> := new Array<() -> int>();\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Use(n: int, h: Holder): int\n"
    "    var r := lambda() => n + 1;\n"
    "    var w := lambda() => r() + 100;\n"
    "    var v := lambda() => r() + 200;\n"
    "    if h.A.Count = 0 then\n"
    "      h.A.Add(lambda() => 0);\n"
    "    end if;\n"
    "    h.A[0] := w;\n"
    "    return v();\n"
    "  end Use;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var h := new Holder();\n"
    "    for var j in 0 ..< 200 do\n"
    "      total := total + Use(j mod 4, h) + h.A[0]();\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n",
        "61000\n", kCell);
}
