// fix #10776 (defect 2) — an inline-array element in a heap `Array<[N]T>`
// takes the array's full size as its stride (§15.1, §15.1.2, v0.362).
//
// THE DEFECT. The element-size ladders of the `Array<T>` machinery — `new
// Array<T>(n, fill)` (lowerNew), the array/stack enumerator frames, the
// foreach-over-IEnumerable builtin, the lazy-pipeline drain/wrap and the
// vtable-IEnumerable materialisation — tested `isIntegerTy` / `isStructTy`
// and then fell through to a hardcoded 8 for everything else. An inline
// array lowers to an llvm::ArrayType, so `[2]long`, `[2]string`,
// `[2](() -> int)` and `[2]C` (16 bytes) were allocated and walked with an
// 8-byte stride: a heap-buffer-overflow under AddressSanitizer, and wrong
// values without it. `[2]int` (exactly 8 bytes) hid the mistake. It is the
// class of #6273, whose fix (`collectionElemSize`, `lazyElemSize`) never
// reached these copies of the ladder.
//
// ORACLE. `runAotChecked` (generated code under AddressSanitizer).
// MEASURED on the base (r30-c1 @ 9684a7004): every row below is a
// heap-buffer-overflow, except the `Add` row, which exits 0 and prints
// garbage (-4702111234474983732 for the expected 16).
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing (it prints a SUMMARY only when it finds a leak).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// §15.1: `Add` after `new Array<[2]long>(1, z)`; both elements read back through foreach.
BEZEL_TEST(inline_array_heap_element_stride_10776, long_add_then_foreach_reads_both_elements_spec_15_1) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    var z: [2]long := [1L, 2L];
    var w: [2]long := [5L, 6L];
    var xs := new Array<[2]long>(1, z);
    xs.Add(w);
    var t := 0L;
    for var e in xs do t := t + e[0] + e[1]; end;
    Console.WriteLine(t + xs.Count);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "16\n");
    assertNoLeak(r);
}

// §15.1: indexed set of `[2]long` elements, then foreach; 9 + 54 = 63.
BEZEL_TEST(inline_array_heap_element_stride_10776, long_set_by_index_and_foreach_spec_15_1) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
public class Program

  public static method Main(): int
    var z: [2]long := [1L, 2L];
    var xs := new Array<[2]long>(3, z);
    var t := 0L;
    for var e in xs do t := t + e[0] + e[1]; end;
    for var i in 0..<3 do xs[i] := [i + 10L, 7L]; end;
    for var e in xs do t := t + e[0] + e[1]; end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "63\n");
    assertNoLeak(r);
}

// §15.1: a lazy Select over `Array<[2]long>` drained to an Array (the drain ladder).
BEZEL_TEST(inline_array_heap_element_stride_10776, long_select_toarray_spec_15_1) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
public class Program

  public static method Main(): int
    var z: [2]long := [1L, 2L];
    var xs := new Array<[2]long>(3, z);
    var ys := xs.Select(lambda(e: [2]long) => e[0] + e[1]).ToArray();
    Console.WriteLine(ys[0] + ys[2]);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "6\n");
    assertNoLeak(r);
}

// §15.1: `new Array<[2]string>(1, z)` then a plain read (the string leak class of a `[2]string` is tracked apart; this row pins the stride, not the leak).
BEZEL_TEST(inline_array_heap_element_stride_10776, string_new_with_fill_read_spec_15_1) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
public class Program

  public static method Main(): int
    var z: [2]string := ["a", "b"];
    var xs := new Array<[2]string>(1, z);
    Console.WriteLine(xs[0][0]);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "a\n");
}

// §15.1: `Array<[2]C>` of borrowed class elements, indexed set + get, 200 iterations, clean under LeakSanitizer.
BEZEL_TEST(inline_array_heap_element_stride_10776, class_set_get_200_iterations_spec_15_1) {
    JitResult r = bezel::test::runAotChecked(R"BZ(module P;
import System;
import System.Collections.Generic;
class C
  public N: int;
  public constructor(n: int) N := n; end constructor;
end C;
public class Program
  static method UseA(x: [2]C): int => x[0].N + x[1].N;
  static method Step(i: int): int
    var c1 := new C(i);
    var c2 := new C(i + 1);
    var a: [2]C := [c1, c2];
    var xs := new Array<[2]C>(1, a);
    xs[0] := a;
    return UseA(xs[0]);
  end Step;
  public static method Main(): int
    var tot := 0;
    for var i in 0..<200 do tot := tot + Step(i); end;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;)BZ");
    ranWith(r, "40000\n");
    assertNoLeak(r);
}
