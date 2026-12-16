// Regression tests for #10660: a CLASS field of inline-array `[N]string` type,
// returned BY VALUE from a method, over-released the field's string elements.
//
// THE DEFECT. A by-value return of an inline array is a bit copy of its slots
// (§15.1: for a `string` element "the array stores references inline"), so
// `Get(): [2]string => return Tags;` hands the caller slots that still hold
// the FIELD's references, and the field's owner gives them back when it is
// disposed. `collectInlineArrayStringCallResultReleaseEligible` nevertheless
// armed the caller's scope-end release for every non-nullable `[N]string`
// call result, so each reference was given back twice: "refcount
// over-release (string)", exit 134, on every iteration (§28.9: a string's
// lifetime "is managed by the runtime without user involvement").
//
// THE FIX (`inlineArrayCallCopiesOutAField`, LlvmBackend_Setup.cpp): the
// caller declines that release when the callee is a statically bound local
// CLASS method EVERY one of whose `return` values is a copy-out of a field (an
// implicit field, `this.F`, a field of a class-typed parameter, local or
// indexed collection element, or a call that is itself such a copy-out).
// Every other callee (a record method among them) keeps the base behaviour; a
// declined result is a leak at worst, never a double release. The caller
// also keeps its release when it WRITES the result local (`v[0] := e`,
// `v := e`): the written places then hold values the caller stored.
//
// Every non-CONTROL row is RED on r30-c1 (measured: the over-release abort)
// and green with the fix. The two CONTROL rows are green on the base; each is
// red under a plausible wrong fix named in its comment.
//
// The holder is always built from a FRESH temporary (`new C($"x{k}")`): a
// caller LOCAL passed to a primary constructor leaks on the base (#5051), and
// that independent leak is not this issue's.
//
// Spec: §28.9 (runtime-managed types), §15.1 (inline arrays), §28.11
// (collection element ownership), v0.361. Every row is looped 200x.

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

// 1/8 -- THE ISSUE'S OWN REPRO: `var v := c.Get();` where `Get` returns the
// class field `Tags: [2]string`. Base: over-release abort.
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           the_issues_own_getter_repro_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, a];
  public method Get(): [2]string
    return Tags;
  end Get;
end C;

public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.Get();
      n := n + (v[0].Length) + (c.Tags[0].Length);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 2/8 -- An expression-bodied getter over `this.Tags`, read TWICE into two
// locals (the issue's "twin that reads the field twice"). Base: over-release.
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           expression_bodied_this_getter_read_twice_spec_15_1) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, "w"];
  public method Get(): [2]string => this.Tags;
end C;

public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.Get();
      var w := c.Get();
      n := n + v[0].Length + w[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=890\n");
}

// 3/8 -- The declare-then-assign spelling `var v: [2]string; v := c.Get();`
// (the collector's second admission path). Base: over-release.
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           declare_then_assign_from_getter_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, "w"];
  public method Get(): [2]string
    return Tags;
  end Get;
end C;

public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v: [2]string;
      v := c.Get();
      n := n + v[0].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}

// 4/8 -- A pass-through: `Pass(c)` returns `c.Get()`, so the copy-out reaches
// the caller through a second call. Base: over-release.
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           getter_result_returned_through_a_second_method_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, "w"];
  public method Get(): [2]string
    return Tags;
  end Get;
end C;

public class Program
  public static method Pass(c: C): [2]string
    return c.Get();
  end Pass;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := Pass(c);
      n := n + v[0].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}

// 5/8 -- A static method returning a field of its CLASS-typed parameter
// (`return o.Tags;`): the object, not the caller's local, owns the strings.
// Base: over-release.
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           field_of_a_class_typed_parameter_returned_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, "w"];
end C;

public class Program
  public static method GetO(o: C): [2]string
    return o.Tags;
  end GetO;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := GetO(c);
      n := n + v[0].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}

// 6/8 -- CONTROL (green on the base): COPY THEN MODIFY. The caller writes
// its copy of the field (`v[0] := Fresh(k)`; and, with two heap slots, both
// slots), so the copy holds the caller's own fresh strings and the caller's
// scope-end release must stay armed: the base frees exactly the stored
// strings. Red under the wrong fix that declines a field copy-out result
// regardless of writes (this lane's first cut: LSan 1200 leaked allocations
// over the 200 iterations, allocated in `Program$Fresh`), and under one that
// declines every method-call result.
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           control_copy_then_modify_is_still_released_spec_15_1) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, "w"];
  public method Get(): [2]string
    return Tags;
  end Get;
end C;

public class C2(a: string, b: string)
  public Tags: [2]string := [a, b];
  public method Get(): [2]string
    return Tags;
  end Get;
end C2;

public class Program
  public static method Fresh(k: int): string
    return $"z{k}";
  end Fresh;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.Get();
      v[0] := Fresh(k);
      n := n + v[0].Length + c.Tags[0].Length;
      var c2 := new C2($"x{k}", $"y{k}");
      var w := c2.Get();
      w[0] := Fresh(k);
      w[1] := Fresh(k + 1);
      n := n + w[0].Length + w[1].Length + c2.Tags[0].Length + c2.Tags[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=4142\n");
}

// 7/8 -- CONTROL (green on the base): a method that returns the field on ONE
// path and a fresh literal on another, called so that the FRESH path runs.
// The caller cannot tell which path ran, so the base behaviour is kept.
// Red under a wrong fix that declines when ANY return is a field copy-out
// (measured on this lane's first draft: LSan 400 allocations).
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           control_mixed_returns_fresh_path_is_still_released_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, "w"];
  public method Get(b: bool): [2]string
    if b then
      return Tags;
    end;
    return [$"f{b}", "z"];
  end Get;
end C;

public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.Get(false);
      n := n + v[0].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1200\n");
}

// 8/8 -- A COLLECTION ELEMENT: a static method returning a field of a
// class-typed element it indexes (`return list[0].Tags;`). The element object
// the collection holds, not the caller, owns the strings. Base: over-release.
BEZEL_TEST(inline_array_field_copy_out_release_10660,
           field_of_an_indexed_collection_element_returned_spec_28_11) {
    expectNoLeak(runAotChecked(R"BZL(
module M;

public class C(a: string)
  public Tags: [2]string := [a, "w"];
end C;

public class Program
  public static method First(list: OwningArray<C>): [2]string
    return list[0].Tags;
  end First;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var list := new OwningArray<C>();
      list.Add(new C($"x{k}"));
      var v := First(list);
      n := n + v[0].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}
