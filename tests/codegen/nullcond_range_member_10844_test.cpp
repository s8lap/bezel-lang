// Issue #10844 -- the `?.` MEMBER read over a nullable `Range<T>?`.
//
// spec §7.5 (v0.363): "`x?.M` returns null if `x` is null; otherwise it
// performs the access. The result type is always nullable", and §7.5 rule 2
// (v0.359): "`x?.M` resolves `M` as `x.M` does". stdlib §9.8 (v0.363):
// `Range<T>` is a compiler-intrinsic record declaring `public readonly
// property Start: T?` and `public readonly property End: T?`.
//
// Before the fix `r?.Start` / `r?.End` over a `Range<int>?` were ADMITTED and
// lowered to NOTHING: the `?.` node had no type (sema's `resolveNullCondMember`
// had no `Range` arm at all), so the enclosing statement emitted nothing (the
// #2434 / #3079 backstop: "the argument of this `Console.WriteLine` failed to
// lower to a value, so the whole statement emits nothing -- not even the line
// terminator") and the program printed NOTHING, exit 0 -- where §7.5 requires
// the endpoint.
//
// MEASURED BEFORE THE FIX (base r30-c1): the repro below printed nothing at
// all (not even a newline) and exited 0.
//
// The rows here are the ones that are RED on the base. The shapes that are
// already correct on the base (the `.` spelling over a non-nullable Range, the
// narrowed `.` spelling) are in the lane's `corpus-candidates/` directory, not
// here -- a gtest row that is green on the base pins nothing.
//
// §7 forbids printing a `T?` directly, so each read is consumed with `??`.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

std::string prog(const std::string& body) {
    return "module M; class C public static method Main(): int " + body +
           " return 0; end Main; end C;";
}

}  // namespace

// §7.5 / stdlib §9.8: the issue's own repro -- `r?.Start` / `r?.End` over a
// `Range<int>?`, with a present and an absent receiver.
BEZEL_TEST(nullcond_range_member_10844,
           spec_7_5_range_start_end_present_and_absent) {
    auto r = runAot(prog(
        "var r: Range<int>? := 1..4; "
        "var n: Range<int>? := null; "
        "Console.WriteLine(r?.Start ?? -1); "
        "Console.WriteLine(r?.End ?? -1); "
        "Console.WriteLine(n?.Start ?? -1); "
        "Console.WriteLine(n?.End ?? -1); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n4\n-1\n-1\n");
}

// §7.5: "The result type is always nullable" -- the read binds a `T?`, so it
// can be stored in a nullable slot and tested against `null` (and an absent
// receiver really is null).
BEZEL_TEST(nullcond_range_member_10844, spec_7_5_result_is_nullable) {
    auto r = runAot(prog(
        "var r: Range<int>? := 1..4; "
        "var n: Range<int>? := null; "
        "var x: int? := r?.Start; "
        "var y: int? := n?.Start; "
        "Console.WriteLine(x ?? -1); "
        "if y = null then Console.WriteLine(\"null\"); end if; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\nnull\n");
}

// stdlib §9.8: `Start` / `End` are `T?` -- "null if open-ended on that side".
// The upper side of an open-ended range reads null, the lower side does not.
BEZEL_TEST(nullcond_range_member_10844, stdlib_9_8_open_ended_side_reads_null) {
    auto r = runAot(prog(
        "var r: Range<int>? := 1..; "
        "Console.WriteLine(r?.Start ?? -1); "
        "Console.WriteLine(r?.End ?? -1); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n-1\n");
}

// stdlib §9.8: the element type `T` fixes the endpoint's own type, so the
// `Range<long>` / `Range<char>` siblings read at their own width.
BEZEL_TEST(nullcond_range_member_10844, stdlib_9_8_range_long_and_char_siblings) {
    auto r = runAot(prog(
        "var l: Range<long>? := 1L..4L; "
        "var c: Range<char>? := 'a'..'z'; "
        "Console.WriteLine(l?.Start ?? -1L); "
        "Console.WriteLine(l?.End ?? -1L); "
        "Console.WriteLine(c?.Start ?? '?'); "
        "Console.WriteLine(c?.End ?? '?'); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n4\na\nz\n");
}

// §7.4 + §7.5: the narrowed spelling (`r.Start` after a null test) and the
// `?.` spelling agree, over a loop -- the lowering runs once per iteration
// (200 of them, so a per-iteration regression cannot hide behind one pass).
BEZEL_TEST(nullcond_range_member_10844,
           spec_7_4_narrowed_read_agrees_with_nullcond_in_loop) {
    auto r = runAot(prog(
        "var r: Range<int>? := 1..4; "
        "var n := 0; var i := 0; "
        "while i < 200 do "
        "  if r <> null then "
        "    if (r.Start ?? -1) = (r?.Start ?? -1) and "
        "       (r.End ?? -1) = (r?.End ?? -1) then n := n + 1; end if; "
        "  end if; "
        "  i := i + 1; "
        "end while; "
        "Console.WriteLine(n); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// The receiver's SHAPE does not change the answer: a field, a parameter, a
// call result and an index result all carry the same tagged carrier
// (§7.2), and the `?.` read answers each of them alike.
BEZEL_TEST(nullcond_range_member_10844,
           spec_7_5_receiver_shapes_field_parameter_call_and_index) {
    auto r = runAot(
        "module M; "
        "class G public readonly R: Range<int>?; "
        "  public constructor(r: Range<int>?) R := r; end constructor; "
        "end G; "
        "class C "
        "  public static method Show(r: Range<int>?): int "
        "    Console.WriteLine(r?.Start ?? -1); "
        "    Console.WriteLine(r?.End ?? -1); "
        "    return 0; "
        "  end Show; "
        "  public static method Make(): Range<int>? return 1..4; end Make; "
        "  public static method Main(): int "
        "    var g := new G(1..4); "
        "    Console.WriteLine(g.R?.Start ?? -1); "
        "    Console.WriteLine(g.R?.End ?? -1); "
        "    Show(1..4); "
        "    Console.WriteLine(Make()?.Start ?? -1); "
        "    Console.WriteLine(Make()?.End ?? -1); "
        "    var a: Array<Range<int>?> := [1..4]; "
        "    Console.WriteLine(a[0]?.Start ?? -1); "
        "    Console.WriteLine(a[0]?.End ?? -1); "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "1\n4\n1\n4\n1\n4\n1\n4\n");
}
