// Regression tests for #10255: an inline array of RECORDS (`[N]R`, `record
// R(Tag: string)`) returned BY VALUE out of a class field over-released the
// records' embedded strings.
//
// THE DEFECT. `Get(): [2]R => return Rs;` copies the field's slots, records
// and all, and takes no reference of its own on the strings the records
// embed, so the returned copy holds the FIELD's references. The caller's
// scope-end release of the result (`collectInlineArrayStringCallResultReleaseEligible`
// arms it for every call result whose element carries a string, here through
// `recordHasStringFields`) and the class's own field disposal then both gave
// each reference back: "refcount over-release (string)", exit 134 (§28.9: a
// string's lifetime "is managed by the runtime without user involvement").
//
// THE FIX widens #10660's decline (`inlineArrayCallCopiesOutAField`,
// LlvmBackend_Setup.cpp) from a `[N]string` result to every element kind the
// collector admits: a result whose callee is a statically bound local CLASS
// method EVERY one of whose `return` values is a field copy-out is not
// released by the caller, unless the caller WRITES the result local. Every
// other callee (a record method among them) keeps the base behaviour.
//
// Every non-CONTROL row is RED on the #10660 commit (measured: the
// over-release abort) and green with the fix. The two CONTROL rows are green
// on the base; each is red under a plausible wrong fix named in its comment.
// The holder is built from a FRESH temporary: a caller LOCAL passed to a
// primary constructor leaks on the base (#5051), which is not this issue.
//
// Spec: §28.9 (runtime-managed types), §15.1 (inline arrays), §9.7 (records
// and disposal), v0.361. Every row is looped 200x.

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

// THE ORACLE: the program ran, printed exactly `out`, LSan counted zero leaked
// allocations, and no sanitizer report of any kind (a double free or an
// over-release abort fails the row through `exitCode` / the report text).
void expectNoLeak(const JitResult& r, const char* out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        diagnosticText(r), leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

}  // namespace

// 1/7 -- THE ISSUE'S OWN REPRO: `var r := h.Get();` where `Get` returns the
// class field `Rs: [2]R`. Base (and the #10660 commit): over-release abort.
BEZEL_TEST(inline_array_of_records_field_copy_out_release_10255,
           the_issues_own_array_of_records_getter_repro_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public record R(Tag: string);
public class H(a: string)
  public Rs: [2]R := [new R(a), new R(a)];
  public method Get(): [2]R
    return Rs;
  end Get;
end H;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var h := new H($"x{k}");
      var r := h.Get();
      n := n + (r[0].Tag.Length) + (h.Rs[1].Tag.Length);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 2/7 -- An expression-bodied getter over `this.Rs`, read TWICE into two
// locals. Base: over-release abort.
BEZEL_TEST(inline_array_of_records_field_copy_out_release_10255,
           expression_bodied_this_getter_read_twice_spec_9_7) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public record R(Tag: string);
public class H(a: string)
  public Rs: [2]R := [new R(a), new R(a)];
  public method Get(): [2]R => this.Rs;
end H;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var h := new H($"x{k}");
      var r := h.Get();
      var q := h.Get();
      n := n + r[0].Tag.Length + q[1].Tag.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 3/7 -- The declare-then-assign spelling `var r: [2]R; r := h.Get();`.
// Base: over-release abort.
BEZEL_TEST(inline_array_of_records_field_copy_out_release_10255,
           declare_then_assign_from_getter_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public record R(Tag: string);
public class H(a: string)
  public Rs: [2]R := [new R(a), new R(a)];
  public method Get(): [2]R
    return Rs;
  end Get;
end H;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var h := new H($"x{k}");
      var r: [2]R;
      r := h.Get();
      n := n + r[0].Tag.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}

// 4/7 -- A pass-through: `Pass(h)` returns `h.Get()`. Base: over-release.
BEZEL_TEST(inline_array_of_records_field_copy_out_release_10255,
           getter_result_returned_through_a_second_method_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public record R(Tag: string);
public class H(a: string)
  public Rs: [2]R := [new R(a), new R(a)];
  public method Get(): [2]R
    return Rs;
  end Get;
end H;
public class Program
  public static method Pass(h: H): [2]R
    return h.Get();
  end Pass;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var h := new H($"x{k}");
      var r := Pass(h);
      n := n + r[0].Tag.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}

// 5/7 -- CONTROL (green on the base): COPY THEN MODIFY. The caller writes
// its copy of the records field (`r[0] := new R(Fresh(k))`), so that slot
// holds the caller's own fresh record and the caller's scope-end release must
// stay armed: the base frees exactly the stored record's string. Red under
// the wrong fix that declines a field copy-out result regardless of writes
// (this lane's first cut: LSan 400 leaked allocations over the 200
// iterations) and under one that declines every `[N]R` call result.
BEZEL_TEST(inline_array_of_records_field_copy_out_release_10255,
           control_copy_then_modify_is_still_released_spec_15_1) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public record R(Tag: string);
public class H(a: string)
  public Rs: [2]R := [new R(a), new R("w")];
  public method Get(): [2]R
    return Rs;
  end Get;
end H;
public class Program
  public static method Fresh(k: int): string
    return $"z{k}";
  end Fresh;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var h := new H($"x{k}");
      var r := h.Get();
      r[0] := new R(Fresh(k));
      n := n + r[0].Tag.Length + h.Rs[0].Tag.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 6/7 -- CONTROL (green on the base): a RECORD method returning its own
// `[2]R` component (`q.Get()` over `record Q(Rs: [2]R)`). A record's value
// receiver is not the object that owns the strings, and the base already
// balances this result, so the caller still releases it. Red under a wrong
// fix that declines for any method, not only a CLASS method (measured:
// LSan reports 398-400 leaked allocations over the 200 iterations).
BEZEL_TEST(inline_array_of_records_field_copy_out_release_10255,
           control_record_method_result_is_still_released_spec_9_7) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public record R(Tag: string);
public record Q(Rs: [2]R)
  public method Get(): [2]R
    return Rs;
  end Get;
end Q;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var q := new Q([new R($"x{k}"), new R("w")]);
      var r := q.Get();
      n := n + r[0].Tag.Length + q.Rs[1].Tag.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=890\n");
}

// 7/7 -- A COLLECTION ELEMENT: a static method returning the records field
// of a class-typed element it indexes (`return list[0].Rs;`). The element
// object the collection holds, not the caller, owns the records' strings.
// Base: over-release.
BEZEL_TEST(inline_array_of_records_field_copy_out_release_10255,
           records_field_of_an_indexed_collection_element_returned_spec_28_11) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public record R(Tag: string);
public class H(a: string)
  public Rs: [2]R := [new R(a), new R(a)];
end H;
public class Program
  public static method First(list: OwningArray<H>): [2]R
    return list[0].Rs;
  end First;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var list := new OwningArray<H>();
      list.Add(new H($"x{k}"));
      var r := First(list);
      n := n + r[0].Tag.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}
