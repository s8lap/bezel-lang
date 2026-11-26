// F5 #4694 fix-forward: a STORED `GroupBy` binding that leaves its scope.
// The first F5 commit gave every stored node a scope-end owner that freed it
// whatever the binding's ownership analysis said, so a transfer (a `return`,
// a field store) or an escaping capture kept a pointer to a freed node, and
// the `return` drain freed the groupings its snapshot still named. Each run
// row below is one of the review's probes (r43-rev-c97-f5-impl), looped 200x
// under the AOT + ASan oracle, and is RED on that commit (use-after-free or
// SEGV). Each reject row is a shape whose shared lowering is unsound for a
// stored `Where` too: F5 keeps it rejected with a diagnostic that cites
// §29.11 and the follow-up #9477.
//
// Spec (v0.360): §29.11 (a bound query's container obligation "is discharged
// by the standard rules — `using var`, a transfer, ..."); §27.5 (a captured
// variable outlives its frame); stdlib §5 "`GroupBy` semantics" (first-
// occurrence key order, source order inside a group).
//
// Oracle. `runAotChecked` (ASan + LSan) where the shape is leak-free.
// `runAotCheckedLenient` (generated-code ASan on, LSan off) where the node's
// consumer is a snapshot drain or a chained operator: that consumer BORROWS
// the groupings rather than freeing groupings a copy may still name. That is
// the safe direction, the same leak the unstored chain has (#6759). A memory
// error or a crash still fails those rows.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

std::string stripTrailingNewline(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

void check(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    const std::string got = stripTrailingNewline(r.stdoutText);
    if (got != expected) {
        bezel::test::currentTestFailed() = true;
        std::cout << "    stdout mismatch\n    expected: " << expected
                  << "\n    actual: " << got << "\n";
        for (const auto& d : r.diagnostics.diagnostics())
            std::cout << "    diagnostic: " << d.message << "\n";
    }
}

// Leak-free shape: the full ASan + LSan oracle.
void expectChecked(const std::string& program, const std::string& expected) {
    check(runAotChecked(program), expected);
}

// The consumer borrows the groupings (#6759's leak); memory errors still fail.
void expectAsanClean(const std::string& program, const std::string& expected) {
    check(runAotCheckedLenient(program), expected);
}

// Rejected by the front end with the decline that names §29.11 and #9477.
void expectDeclined(const std::string& program, const std::string& what) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    for (const std::string& n : {what, std::string("§29.11"),
                                 std::string("#9477")}) {
        if (!bezel::test::diagnosticMessageContains(r, n.c_str())) {
            bezel::test::currentTestFailed() = true;
            std::cout << "    missing diagnostic needle: " << n << "\n";
            for (const auto& d : r.diagnostics.diagnostics())
                std::cout << "    diagnostic: " << d.message << "\n";
        }
    }
}

}  // namespace

// §29.11: the binding's container obligation "is discharged by the standard
// rules — `using var`, a transfer, ..."; `return g` is that transfer. stdlib
// §5 group order: keys 1, 2, 0 of [1..7] mod 3 with counts 3, 2, 2, so each
// call adds 10+3 + 20+2 + 0+2 = 37; 200 calls = 7400. RED on the first F5
// commit: heap-use-after-free (the scope-end owner and the return drain freed
// the groupings the caller's snapshot names).
BEZEL_TEST(codegen_f5_stored_groupby_transfer, return_g_caller_iterates_spec_29_11_transfer) {
    expectAsanClean(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): IEnumerable<IGrouping<int, int>>
    var g := xs.GroupBy(lambda(x) => x mod 3);
    return g;
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      for var gr in Mk(xs) do
        t := t + gr.Key * 10 + gr.Count();
      end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "7400");
}

// §29.11 transfer by `return`; the caller spends one returned query with
// `.Count()` (3 groups) and copies another with `.ToArray()` (arr[0] is key 1
// with 3 elements; arr.Count = 3): 9 per iteration, 1800. RED on the first F5
// commit: SEGV in bz_array_len.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, return_g_caller_counts_then_copies_spec_29_11_transfer) {
    expectAsanClean(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): IEnumerable<IGrouping<int, int>>
    var g := xs.GroupBy(lambda(x) => x mod 3);
    return g;
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      t := t + Mk(xs).Count();
      using var arr := Mk(xs).ToArray();
      t := t + arr[0].Count() + arr.Count;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "1800");
}

// §27.5: a captured variable outlives the frame that declared it, so the
// returned lambda's `g.Count()` (3 groups) runs after Mk returned; 600. RED on
// the first F5 commit: SEGV in bz_groupby_to_array (the node was freed at Mk's
// scope end).
BEZEL_TEST(codegen_f5_stored_groupby_transfer, escaping_lambda_counts_captured_g_spec_27_5) {
    expectChecked(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): () -> int
    var g := xs.GroupBy(lambda(x) => x mod 3);
    return lambda(): int => g.Count();
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      var f := Mk(xs);
      t := t + f();
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "600");
}

// §27.5 capture; inside the lambda `g.Where(gr => gr.Count() > 2).Count()`:
// only key 1 (1, 4, 7) has more than 2 elements, so 1 per call, 200. RED on
// the first F5 commit: ASan crash in bz_lazy_up_next.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, escaping_lambda_chains_captured_g_spec_27_5) {
    expectAsanClean(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): () -> int
    var g := xs.GroupBy(lambda(x) => x mod 3);
    return lambda(): int => g.Where(lambda(gr) => gr.Count() > 2).Count();
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      var f := Mk(xs);
      t := t + f();
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "200");
}

// §27.5 capture; the lambda's `for` sums the group sizes 3 + 2 + 2 = 7, 1400.
// RED on the first F5 commit: heap-use-after-free.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, escaping_lambda_iterates_captured_g_spec_27_5) {
    expectChecked(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): () -> int
    var g := xs.GroupBy(lambda(x) => x mod 3);
    return lambda(): int => do
      var n := 0;
      for var gr in g do n := n + gr.Count(); end;
      return n;
    end;
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      var f := Mk(xs);
      t := t + f();
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "1400");
}

// §27.5 capture of a `using var` binding (§28.10) by a returned lambda: 3
// groups per call, 600.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, using_var_g_captured_by_returned_lambda_spec_27_5) {
    expectChecked(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): () -> int
    using var g := xs.GroupBy(lambda(x) => x mod 3);
    return lambda(): int => g.Count();
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      var f := Mk(xs);
      t := t + f();
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "600");
}

// §29.11 transfer into a field; the caller's `for` over the field sums 3 + 2 +
// 2 = 7 per iteration, 1400. RED on the first F5 commit: SEGV in bz_array_len.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, field_store_then_caller_iterates_spec_29_11_transfer) {
    expectAsanClean(R"BZL(
module Rows;
public class Holder
  public src: IEnumerable<IGrouping<int, int>>?;
  public constructor() this.src := null; end constructor;
end Holder;
public class Program
  public static method Fill(h: Holder, xs: Array<int>)
    var g := xs.GroupBy(lambda(x) => x mod 3);
    h.src := g;
  end Fill;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      using var h := new Holder();
      Fill(h, xs);
      if h.src <> null then
        for var gr in h.src! do t := t + gr.Count(); end;
      end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "1400");
}

// An annotated binding (`IEnumerable<IGrouping<int, int>>`, the stdlib §5
// signature) returned, a §29.11 transfer; same sum as the unannotated row,
// 7400.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, annotated_g_returned_spec_29_11_transfer) {
    expectChecked(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): IEnumerable<IGrouping<int, int>>
    var g: IEnumerable<IGrouping<int, int>> := xs.GroupBy(lambda(x) => x mod 3);
    return g;
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      for var gr in Mk(xs) do t := t + gr.Key * 10 + gr.Count(); end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "7400");
}

// `h.Keep(move g)` into an `owned IEnumerable<IGrouping<int, int>>` parameter.
// The shared lazy-argument wrapper treats every argument as a borrow and frees
// it after the call; the `Where` twin is a heap-use-after-free too (#9477). So
// F5 keeps this shape rejected, citing §29.11 and #9477. RED on the first F5
// commit, which admitted it: heap-use-after-free.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, move_g_into_owned_parameter_declined_9477) {
    expectDeclined(R"BZL(
module Rows;
public class Holder
  public owned src: IEnumerable<IGrouping<int, int>>?;
  public constructor() this.src := null; end constructor;
  public method Keep(owned gs: IEnumerable<IGrouping<int, int>>)
    this.src := gs;
  end Keep;
end Holder;
public class Program
  public static method Fill(h: Holder, xs: Array<int>)
    var g := xs.GroupBy(lambda(x) => x mod 3);
    h.Keep(move g);
  end Fill;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      using var h := new Holder();
      Fill(h, xs);
      if h.src <> null then
        for var gr in h.src! do t := t + gr.Count(); end;
      end;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "`move` of a stored GroupBy(...) binding");
}

// an `await` inside a `for` over a stored GroupBy binding. The lazy enumerator
// does not survive the suspension, and the `Where` twin crashes too (#9477).
// Rejected, citing §29.11 and #9477. RED on the first F5 commit, which
// admitted it: SEGV in Mk$Resume.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, await_inside_for_over_g_declined_9477) {
    expectDeclined(R"BZL(
module Rows;
public class Program
  public static async method Mk(xs: Array<int>): Task<int>
    var g := xs.GroupBy(lambda(x) => x mod 3);
    await Task.Delay(0);
    var n := 0;
    for var gr in g do n := n + gr.Count(); await Task.Delay(0); end;
    return n;
  end Mk;
  public static async method Main(): Task<int>
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<5 do t := t + await Mk(xs); end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "an `await` inside a `for` over a stored GroupBy(...) binding");
}

// an ANNOTATED stored GroupBy binding captured by an escaping lambda. The
// binding holds the single-use argument wrapper, which the closure reads as
// null; the `Where` twin SEGVs too (#9477). Rejected, citing §29.11 and #9477.
// RED on the first F5 commit, which admitted it: SEGV in lam$1.
BEZEL_TEST(codegen_f5_stored_groupby_transfer, annotated_g_captured_by_lambda_declined_9477) {
    expectDeclined(R"BZL(
module Rows;
public class Program
  public static method Mk(xs: Array<int>): () -> int
    var g: IEnumerable<IGrouping<int, int>> := xs.GroupBy(lambda(x) => x mod 3);
    return lambda(): int => g.Count();
  end Mk;
  public static method Main(): int
    var xs: Array<int> := [1, 2, 3, 4, 5, 6, 7];
    var t := 0;
    for var i in 0..<200 do
      var f := Mk(xs);
      t := t + f();
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL",
        "capturing an annotated stored GroupBy(...) binding in a lambda");
}
