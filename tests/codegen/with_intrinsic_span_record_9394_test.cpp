// fix #9394 (§9.5, v0.360) — the `with` copy of a compiler-INTRINSIC span record.
//
// THE DEFECT (#9394). A `with` expression on one of the five compiler-INTRINSIC
// span records silently DROPPED its init-assignment: the new value kept the
// SOURCE's field.  MEASURED on r30-c1 (`6ddec30b2`) with the issue's own
// repro:
//
//     using var b := new OwningBuffer<byte>(4);
//     var s := b.AsSpan();
//     var t := s with(Length := 2);
//     Console.WriteLine(t.Length);
//       -> COMPILES (exit 0, NO diagnostic) and PRINTS 4 — the SOURCE's
//          length, not the 2 the init-assignment asks for.
//
// THE ROOT CAUSE. §9.5's `with` is a RECORD copy, and the compiler models the
// intrinsic span records (stdlib §3.3 / §4.14 / §4.15) WITHOUT a user
// TypeDecl — each resolves to a declaration-less Named TypeRef.  So the two
// places that key on "the source's TypeDecl is a record's":
//
//   * sema (`ExprTypecheck_Exprs.cpp`'s `with` arm) found no record TypeSymbol,
//     so NO `with` target was validated at all — a name the record does not
//     declare and a replacement value of the wrong type were both admitted;
//   * codegen (`Emitter::lowerWith`) found no record TypeSymbol, so it
//     returned the SOURCE value unchanged — the copy was never minted and
//     every init-assignment was dropped.
//
// THE FIX. The intrinsic span's DECLARED components are the three slots of
// the shared `{ptr source, i32 start, i32 length}` value struct, so the copy
// is minted from the source's own slots with the named ones replaced (§9.5:
// "`with` copies field values directly; it does not invoke the record's
// constructor … The result has the same static type as the source"), and §9.5's
// target rule and §5.1's replacement-value rule are checked against the
// stdlib's declaration.
//
// THE ROWS. Every row below is RED on the base (`6ddec30b2`): the value rows
// read the SOURCE's field there, and the rejection rows are SILENTLY ACCEPTED
// there.  The ADMITTING TWIN — a USER's own `record Span<T>`, which the
// ordinary record path has always handled — is green on the base and is NOT a
// gtest row; it is in the lane's `corpus-candidates/` directory with the spec
// sentence that decides it.

#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT harness
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The plain AOT oracle: compile + link + run the program, capturing stdout.
JitResult run(const std::string& src) {
    return runAot(src);
}

// True iff sema rejected `src` with at least one error diagnostic.
bool rejectedAtCompile(const std::string& src) {
    auto r = runAot(src);
    return !r.ran && r.diagnostics.hasErrors();
}

// Every diagnostic of `r`, one per line — the channel the sanitizer's report
// and LSan's SUMMARY line arrive on.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The issue's literal repro, as a program that PRINTS the copy's length.
// The value the fix must produce is 2 — the length the `with` asks for — NOT
// the source's 4.
std::string spanLengthProgram() {
    return
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<byte>(4); "
        "    var s := b.AsSpan(); "
        "    var t := s with(Length := 2); "
        "    Console.WriteLine(t.Length); "
        "    return t.Length; "
        "  end Main; "
        "end Program;";
}

// §9.5: the copy carries the replacement value.  The stdout channel is the
// value assertion (the exit code is the same value, but the exit code is
// 8-bit truncated through the AOT path — lane contract §9).
void expectCopyLength(const std::string& src, const std::string& expectedOut,
                       int expectedExit) {
    auto r = run(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, expectedExit);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedOut);
}

} // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO. §9.5: "`with` copies field values directly … The result
// has the same static type as the source."  `s with(Length := 2)` over a
// `Span<byte>` must produce a `Span<byte>` whose Length is 2.
//
// RED on the base: the base prints 4 (the SOURCE's length).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_intrinsic_span_9394, with_length_replaces_the_source_length_9_5) {
    expectCopyLength(spanLengthProgram(), "2\n", 2);
}

// §9.5: the same copy over the `Start` component — the source's Start is 0,
// the copy's is 1.  The source's LENGTH is unchanged (the copy keeps every
// component the `with` does not name).
BEZEL_TEST(with_intrinsic_span_9394, with_start_replaces_the_source_start_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<byte>(4); "
        "    var s := b.AsSpan(); "
        "    var t := s with(Start := 1); "
        "    Console.WriteLine(t.Start); "
        "    Console.WriteLine(t.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n4\n");
}

// §4.14: the same copy over the OTHER buffer-backed record — `ReadOnlySpan<T>`
// (stdlib §4.14 declares it `public record ReadOnlySpan<T>(Buffer:
// OwningBuffer<T>, Start: int, Length: int)`).
BEZEL_TEST(with_intrinsic_span_9394, with_on_readonly_span_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<byte>(4); "
        "    var s := b.AsReadOnlySpan(); "
        "    var t := s with(Length := 2); "
        "    Console.WriteLine(t.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// §4.15: the array-backed pair — `ArraySpan<T>` (stdlib §4.15 declares it
// `public record ArraySpan<T>(Source: Array<T>, Start: int, Length: int)`).
BEZEL_TEST(with_intrinsic_span_9394, with_on_array_span_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var a := new Array<int>(); "
        "    a.Add(1); a.Add(2); a.Add(3); "
        "    var s := a.AsSpan(); "
        "    var t := s with(Length := 2); "
        "    Console.WriteLine(t.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// §4.15: `ReadOnlyArraySpan<T>` — the read-only twin of the row above.
BEZEL_TEST(with_intrinsic_span_9394, with_on_readonly_array_span_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var a := new Array<int>(); "
        "    a.Add(1); a.Add(2); a.Add(3); "
        "    var s := a.AsReadOnlySpan(); "
        "    var t := s with(Length := 2); "
        "    Console.WriteLine(t.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// §3.3: `ReadOnlyStringSpan` (stdlib §3.3 declares it `public record
// ReadOnlyStringSpan(Source: string, Start: int, Length: int)`) — the
// string-backed member of the family, whose source component is a `string`.
BEZEL_TEST(with_intrinsic_span_9394, with_on_readonly_string_span_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var s := \"hello\".AsSpan(); "
        "    var t := s with(Length := 2); "
        "    Console.WriteLine(t.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// §4.15: the copy's SOURCE component is the replacement's — the copy VIEWS
// the replacement array, so its indexer reads the replacement's elements
// (the length the `with` does not name is the SOURCE's, 3).
BEZEL_TEST(with_intrinsic_span_9394, with_source_component_replaces_the_viewed_source_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var a := new Array<int>(); "
        "    a.Add(1); a.Add(2); a.Add(3); "
        "    using var d := new Array<int>(); "
        "    d.Add(9); "
        "    var s := a.AsSpan(); "
        "    var t := s with(Source := d); "
        "    Console.WriteLine(t.Length); "
        "    Console.WriteLine(t[0]); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "3\n9\n");
}

// §9.5 (#876): "The named fields must be auto-generated positional-field
// properties (regardless of their read-only status), auto-properties declared
// in the record body, or public fields."  A name the record does not declare
// is a compile error.  RED on the base: the base admits it SILENTLY (and
// drops the assignment).
BEZEL_TEST(with_intrinsic_span_9394, with_rejects_an_undeclared_target_9_5) {
    BEZEL_EXPECT_TRUE(rejectedAtCompile(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<byte>(4); "
        "    var s := b.AsSpan(); "
        "    var t := s with(Bogus := 2); "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// §5.1 (#875): the replacement value must be assignable to the component's
// DECLARED type (`Length: int`).  A `string` is not.  RED on the base: the
// base admits it SILENTLY (and drops the assignment).
BEZEL_TEST(with_intrinsic_span_9394, with_rejects_a_wrong_typed_replacement_9_5) {
    BEZEL_EXPECT_TRUE(rejectedAtCompile(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<byte>(4); "
        "    var s := b.AsSpan(); "
        "    var t := s with(Length := \"oops\"); "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// THE LEAK ROW. The `with` copy is a VALUE (a span has no disposer, §9.7 /
// §28), so a copy must not strand an allocation.  The row loops 200× inside
// ONE program — a one-shot leak repro can hide under the sanitizer's noise
// (lane contract §8) — and asserts the ACCUMULATED value on stdout (the
// total is 400, over the 8-bit exit-code channel).
//
// RED on the base: the base's copy carries the SOURCE's length, so the total
// is 800.
BEZEL_TEST(with_intrinsic_span_9394, with_over_200_iterations_is_leak_clean_9_5) {
    const std::string src =
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      using var b := new OwningBuffer<byte>(4); "
        "      var s := b.AsSpan(); "
        "      var t := s with(Length := 2); "
        "      total := total + t.Length; "
        "    end; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    // The skip is LOUD, not absorbed (aot_result_asserts.hpp): a green row
    // that ran no sanitizer proves nothing.
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(!sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
}
