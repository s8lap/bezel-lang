// Regression tests for issue #9558 -- `Min`/`Max` with a SELECTOR that READS an
// existing `string` field leaks the field's string.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §5.1 (v0.360): `Min<U>(selector)` / `Max<U>(selector)` return the
//     projection of the extremal element, and §28.3 classifies that result `U`
//     as a RECEIVER-SOURCED BORROW, so the aggregation takes no disposal
//     obligation past the call. A selector that MINTS is refused at compile
//     time (§28.3 *Bare-type-parameter returns*, v0.194); a selector that
//     only READS a field mints nothing and is admitted.
//   * spec §28.9 (v0.360): a `string` is runtime-managed -- every reference
//     the lowering takes on a string must be given back, so the string's
//     owner can reclaim it.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ d8bc52aca, issue repro
// `a.Max(lambda(b) => b.Name)` over an `Array<Box>`): the program printed the
// right value and LeakSanitizer reported "70 byte(s) leaked in 4 allocation(s)"
// -- the two `Box`es' `Name` strings. A `string`-returning closure hands back a
// +1 on every call (it retains a borrowed field read); the pointer-`U` arm of
// the SELECTOR `Min`/`Max` lowering kept that +1 for the seed, the losers and
// the winner alike, so the owning `Box`'s string never reached refcount zero.
//
// THE FIX gives back every reference the arm took: a loser's right after the
// compare, a superseded accumulator's when replaced, and the winner's at the
// loop end when another holder shares the string.
//
// ⇒ EVERY ROW HERE IS RED ON THE BASE (the sanitizer fires, so the program
// exits non-zero) and GREEN after the fix. The rows go through
// `runAotChecked`, which arms LeakSanitizer by construction. The programs loop
// 200 times so a one-shot residue cannot hide.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

// `Box` carries a `string` field, `Name`, minted once in its constructor; the
// §5 selector reads it. `IComparable<Box>` is declared as in the issue repro.
const char* kBox =
    "module M; import System.Collections.Linq;\n"
    "class Box: IComparable<Box>\n"
    "  private _v: int;\n"
    "  public readonly Name: string;\n"
    "  public constructor(v: int) _v := v; Name := \"n\" + v.ToString(); end constructor;\n"
    "  public method V(): int => _v;\n"
    "  public method CompareTo(other: Box): int return _v - other.V(); end CompareTo;\n"
    "end Box;\n";

// One program: `setup` builds the receiver `a` (an `Array<Box>` unless the
// row says otherwise) from the live `b1`/`b2`, `use` is the per-iteration
// statement list (it adds to `total`). `0 .. 199` is INCLUSIVE: 200
// iterations, and the row prints `total` once at the end.
std::string prog(const std::string& setup, const std::string& use) {
    return std::string(kBox) +
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var total := 0;\n"
           "    for var i in 0 .. 199 do\n"
           "      using var b1 := new Box(3); using var b2 := new Box(9);\n" +
           setup + use +
           "    end;\n"
           "    Console.WriteLine(total);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

const char* kArr =
    "      var a := new Array<Box>();\n"
    "      a.Add(b1); a.Add(b2);\n";

}  // namespace

// The issue's own program, looped: `Max` over two boxes, the selector reads
// `Name`. 200 iterations x len("n9") = 400.
//
// MEASURED on the base: 70 B leaked in 4 allocations per run (and one pair per
// iteration here), so LeakSanitizer fired and the program exited non-zero.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           max_with_a_field_reading_string_selector_leaks_nothing) {
    auto r = runAotChecked(prog(kArr,
        "      total := total + a.Max(lambda(b) => b.Name).Length;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// The `Min` twin: the SAME arm, the other direction of the comparison.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           min_with_a_field_reading_string_selector_leaks_nothing) {
    auto r = runAotChecked(prog(kArr,
        "      total := total + a.Min(lambda(b) => b.Name).Length;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// The result stored to a LOCAL and read after the call, while the boxes are
// still alive (§28.3: the result is a borrow of the owner's field). The
// winner's reference is given back at the loop end, so the local must read
// the owner's string, not a freed one -- AddressSanitizer (the AOT oracle's
// native leg) catches a use-after-free here.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           result_stored_to_a_local_is_the_owners_string) {
    auto r = runAotChecked(prog(kArr,
        "      var m := a.Max(lambda(b) => b.Name);\n"
        "      var n := a.Min(lambda(b) => b.Name);\n"
        "      total := total + m.Length + n.Length;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
}

// A BLOCK-body selector reaches the same arm through the `return` path.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           block_body_selector_leaks_nothing) {
    auto r = runAotChecked(prog(kArr,
        "      total := total + a.Max(lambda(b) => do return b.Name; end).Length;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// A LAZY receiver (`Where`) feeds the same selector arm.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           lazy_receiver_leaks_nothing) {
    auto r = runAotChecked(prog(kArr,
        "      total := total + a.Where(lambda(b) => b.V() > 0)"
        ".Max(lambda(b) => b.Name).Length;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// A ONE-element source: the seed IS the winner and the loop body never runs.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           one_element_source_leaks_nothing) {
    auto r = runAotChecked(prog(
        "      var a := new Array<Box>();\n"
        "      a.Add(b1);\n",
        "      total := total + a.Max(lambda(b) => b.Name).Length;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// EQUAL keys (two distinct boxes whose `Name`s compare equal): a tie keeps the
// FIRST element (`Max`/`Min` replace only on a strict inequality), and the
// loser's reference is still given back.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           equal_keys_leak_nothing) {
    auto r = runAotChecked(prog(
        "      using var b3 := new Box(3);\n"
        "      var a := new Array<Box>();\n"
        "      a.Add(b1); a.Add(b3);\n",
        "      total := total + a.Max(lambda(b) => b.Name).Length"
        " + a.Min(lambda(b) => b.Name).Length;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
}

// A GENERIC helper (`U` = `string` at the instantiation) takes the selector as
// a parameter: the probe `o3_string_field.bzl` of the issue.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           generic_helper_forwarding_the_selector_leaks_nothing) {
    std::string src = std::string(kBox) +
        "public class Program\n"
        "  static method H<T,U>(a: Array<T>, f: (T) -> U): U where U: IComparable<U> => a.Max(f);\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0 .. 199 do\n"
        "      var a := new Array<Box>();\n"
        "      using var b1 := new Box(3); using var b2 := new Box(9);\n"
        "      a.Add(b1); a.Add(b2);\n"
        "      total := total + H(a, lambda(b) => b.Name).Length;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
}

// CONTROL (green on the base): an EMPTY source still raises
// `InvalidOperationException` (stdlib §5), and the throw edge does not
// double-release anything the loop now gives back.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           empty_source_still_throws_and_leaks_nothing) {
    auto r = runAotChecked(prog(
        "      var a := new Array<Box>();\n",
        "      try\n"
        "        total := total + a.Max(lambda(b) => b.Name).Length;\n"
        "      catch InvalidOperationException =>\n"
        "        total := total + 1;\n"
        "      end;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// CONTROL (green on the base): a selector the lowering does NOT route through
// the string arm (an `int` projection) is untouched.
BEZEL_TEST(minmax_string_selector_field_leak_9558,
           int_selector_is_untouched) {
    auto r = runAotChecked(prog(kArr,
        "      total := total + a.Max(lambda(b) => b.V());\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1800\n");
}
