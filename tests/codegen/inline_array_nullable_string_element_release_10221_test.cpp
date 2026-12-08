// Regression tests for #10221: an inline array with a NULLABLE `string`
// element (`[N]string?`) never released its string elements.
//
// THE DEFECT. `inlineArrayElementCarriesString` answered false for a nullable
// element, and the scope-end walker bailed on `elemTy->nullable`. Their stated
// premise was that a nullable element is a tagged `{i8, T}` wrapper. That is
// false for `string?`: §7.1 makes a nullable reference a plain pointer, and
// `bz_string_release` is null-safe. So every +1 stored into such an array leaked.
//
// THE FIX releases a `string?` element with the same null-safe disposer, but
// ONLY for a `[N]string?` LOCAL's own scope-end release
// (`inlineArrayLocalCarriesString`). `inlineArrayElementCarriesString` is left
// unchanged: it also gates the record / class / choice / box / channel /
// serialization walkers, and widening it (rev-c82) turned five clean
// `record R(Tags: [2]string?)` shapes into over-release aborts (#10238).
// A record field of `[N]string?` therefore keeps the base behaviour (a leak).
// For soundness, a `[N]string?` local is release-eligible only where every
// slot provably holds its own +1:
//   - a call result only from a statically bound factory whose every return
//     is a literal of self-owned elements;
//   - a slot store `v[i] := e` only for `null`, a string literal, an
//     interpolation or a `+` concat (#10189: the +1 is transferred into the
//     slot); any other right-hand side is an escape, because the slot store
//     is bare (#10178).
// Every excluded shape keeps the base behaviour (a leak, never a double free).
//
// Every non-CONTROL row is RED on r30-c1 (measured: LSan reports one
// allocation pair per iteration) and green with the fix. The two CONTROL rows
// are green on the base. Each is red under a plausible wrong fix, named in
// its comment.
//
// Spec: §28.9 (runtime-managed types), §28.3 (ownership and borrowing),
// §15.1 / §15.4 (inline arrays and their literals), §7.1 (nullable references),
// v0.361. Every row is looped 200x (a one-shot leak is invisible to LSan).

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

// 1/8 -- THE ISSUE'S OWN RETURN REPRO: `var v := RF();` where RF returns
// `["ab" + "cd", null, "ef"]`. Base: 7400 B / 400 allocations leaked.
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           the_issues_own_return_repro_releases_each_element_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public class Program
  public static method RF(): [3]string?
    return ["ab" + "cd", null, "ef"];
  end RF;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v := RF();
      n := n + v.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=600\n");
}

// 2/8 -- A literal initializer `[$"a{k}", null, "ef"]`: the +1 interpolation is
// transferred into the slot. Base: leaks one string per iteration.
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           literal_init_with_interpolated_element_spec_15_4) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v: [3]string? := [$"a{k}", null, "ef"];
      n := n + (v[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}

// 3/8 -- A BORROWED local stored twice into a literal (`[s, null, s]`): the
// declaration arm retains each borrowed element, so the array's release
// and `s`'s own release are both needed. Base: leaks (the slot's +1 and
// `s`, whose release was suppressed).
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           literal_init_from_borrowed_local_retains_spec_28_3) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var s := $"a{k}";
      var v: [3]string? := [s, null, s];
      n := n + (v[0]?.Length ?? 0) + s.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 4/8 -- A copy `var w := v;` of a `[3]string?`: the copy retains every non-null
// slot, and each array releases its own. Base: leaks.
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           copy_of_nullable_string_inline_array_spec_15_1) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v: [3]string? := [$"a{k}", null, $"c{k}"];
      var w := v;
      n := n + (w[0]?.Length ?? 0) + (v[2]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 5/8 -- Declare then assign: `var v: [2]string?; v := RF();` where RF returns a
// fresh literal. Base: leaks.
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           declare_then_assign_from_literal_factory_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public class Program
  public static method RF(): [2]string?
    return [$"r", null];
  end RF;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v: [2]string?;
      v := RF();
      n := n + (v[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=200\n");
}

// 6/8 -- CONTROL 1 (green on base): `var v := c.Get();` where Get does
// `return Tags;`. A by-value return of a FIELD is a bit copy with no +1,
// so the caller must NOT release it. A wrong fix that admits every
// `[N]string?` call result (as the non-nullable path does) aborts here with
// `refcount over-release (string)`: measured on the rev-c82 lane's interim tip.
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           CONTROL_getter_returning_a_field_is_not_released_spec_28_3) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
class C(a: string)
  public Tags: [2]string? := [a, null];
  public method Get(): [2]string?
    return Tags;
  end Get;
end C;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.Get();
      n := n + (v[0]?.Length ?? 0) + (v[1]?.Length ?? 0) + (c.Tags[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 7/8 -- CONTROL 2 (green on base): a factory `return [Name, null];` whose
// element is a FIELD read. The return-literal store does not retain that
// element (the non-nullable `[2]string` twin aborts on base), so the caller
// must not release it. A wrong fix that admits any literal-returning factory
// aborts here: measured on the rev-c82 lane's interim tip.
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           CONTROL_literal_factory_with_field_element_is_not_released_spec_28_3) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
class C(a: string)
  public Name: string := a;
  public method Mk(): [2]string?
    return [Name, null];
  end Mk;
end C;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.Mk();
      n := n + (v[0]?.Length ?? 0) + c.Name.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=1380\n");
}

// 8/8 -- #10189's repro: `v[0] := $"z{k}"` into a `[2]string?` local. The +1
// producer is transferred into the slot. Base: leaks.
BEZEL_TEST(inline_array_nullable_string_element_release_10221,
           slot_store_of_interpolation_10189_repro_spec_28_9) {
    expectNoLeak(runAotChecked(R"BZL(
module M;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var v: [2]string? := [null, null];
      v[0] := $"z{k}";
      n := n + (v[0]?.Length ?? 0);
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
)BZL"),
                 "n=690\n");
}
