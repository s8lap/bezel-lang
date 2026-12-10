// fix #9301 — a `ref` / `out` ARGUMENT naming an element of the standard
// library's `FrozenArray<T>` was ACCEPTED, and the callee's write landed in
// the deeply immutable buffer.
//
// THE DEFECT. stdlib §4.19 (v0.361) declares
//
//     public class FrozenArray<T>: IEnumerable<T>
//       public property [i: int]: T
//         get;                       // bounds-checked; ...
//       end;
//     end FrozenArray;
//
// — a GETTER-ONLY indexer on a type whose contents "can never change after
// construction" ("A deeply immutable, fixed-size array"), so §30.14's
// freezing semantics forbid a programmatic mutation. The two mutating
// SPELLINGS were already refused by `ExprTC::checkPropertyWriteTarget` (the
// `:=` / `++` site, fix #1723):
//
//     f[0] := v;   ->  cannot assign through a `FrozenArray<T>` indexer — it
//                       is deeply immutable and declares no setter
//                       (§4.19 / §30.14)
//     f[0]++;      ->  cannot increment through a `FrozenArray<T>` indexer — …
//
// but a `ref` / `out` ARGUMENT — a write path §22.3 admits through its
// copy-in / copy-out bracket, which calls the setter once on normal return —
// reached NO such rule, because the built-in indexer resolves no
// `PropertySymbol` and `ExprTC::checkRefOutOperandCategory`'s `IndexExpr` arm
// keyed on that symbol.
//
// MEASURED on the base r30-c1 (`db69d8c9d`): the issue's literal repro
// COMPILED and printed `6` — the frozen element was overwritten.
//
// THE RULE. Spec §22.3 (v0.361), *`ref` and `out` argument locations*: "A
// `ref` or `out` argument must be an **assignable storage location** — the
// §17.6 lvalue categories: a mutable local variable, a **parameter**, a
// writable field, an indexer slot, or a property with an accessible setter".
// The categories REUSE §17.6's, whose rule is "Read-only locations cannot be
// incremented" — so a location with no setter is not an assignable location,
// and a `FrozenArray<T>` element (no setter, deeply immutable) is not one
// either. §23.3 / §23.4 make the same point from the property side: an
// indexer is "a property whose name is replaced by `[parameters]`", and a
// `readonly` / get-only property has no setter.
//
// THE FIX. ONE predicate — "is this lvalue writable?" — shared by the two
// sites: `isFrozenArrayTypeRef` / `isFrozenArrayElementTarget` in
// src/sema/ExprTypecheck.cpp answer the question for BOTH the `:=` / `++`
// site and the `ref` / `out` argument site, so the discriminator (the
// RESOLVED DECLARATION, not the name — §2.3 / §2.7 rule 1 for a user's own
// `class FrozenArray<T>` (fix #9251), §3.6 rule 2 for a TYPE PARAMETER named
// `FrozenArray` (fix #9282)) is not maintained twice.
//
// RED WITHOUT THE FIX: on the base the program COMPILES and RUNS (printing
// `6`), so `r.ran` is true and no §22.3 diagnostic is emitted. Each reject
// row asserts the SPECIFIC diagnostic AND the line it is reported at —
// `failedAtCompileTimeWithRealLocation` alone would also pass on a crash's
// own backstop diagnostic, and it says nothing about the location.
//
// Spec: stdlib §4.19 (v0.361), spec §22.3 (v0.361), §17.6 (v0.361), §23.3 /
// §23.4 (v0.361), §30.14 (v0.361).
//
// Model: none — the spec decides the case.

#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The §22.3 diagnostic the fix adds, by its own words: the argument names an
// element of a `FrozenArray<T>`, which is deeply immutable and declares no
// setter.
const char* kFrozenRefArgument = "may not be an element of a `FrozenArray<T>`";

// The rules the diagnostic cites.
const char* kRule223 = "\xC2\xA7""22.3";
const char* kRule419 = "\xC2\xA7""4.19";
const char* kRule3014 = "\xC2\xA7""30.14";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The 1-based SOURCE LINE the diagnostic carrying `needle` was reported at.
//
// `runAot` packs the driver's whole captured stderr into ONE Diagnostic at
// `SourceLocation{}` (see tests/support/aot_support.hpp), so the location is
// read out of the TEXT: the driver's own `<path>:<line>:<col>: ` prefix. The
// scan runs BACKWARD from the needle, so an earlier diagnostic in the same
// stderr does not answer for the error.
//
// Returns 0 when no location could be found — the caller then fails the
// assertion rather than passing vacuously.
unsigned lineOfDiagnosticContaining(const JitResult& r, const char* needle) {
    static const std::regex kLoc(R"(:(\d+):(\d+): )");
    for (const auto& d : r.diagnostics.diagnostics()) {
        const std::size_t at = d.message.find(needle);
        if (at == std::string::npos) continue;
        std::smatch m;
        std::sregex_iterator it(d.message.begin(), d.message.begin() + at, kLoc);
        std::sregex_iterator end;
        if (it == end) continue;
        for (; it != end; ++it) m = *it;  // the LAST prefix before the needle
        return static_cast<unsigned>(std::stoi(m[1].str()));
    }
    return 0u;
}

// The shared expectation of the reject rows: the program is refused AT
// COMPILE TIME, with the §22.3 diagnostic, at `line`.
void expectFrozenElementArgumentRefused(const JitResult& r, unsigned line) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kFrozenRefArgument));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRule223));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRule419));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRule3014));
    // The diagnostic is reported AT the argument — the `f[0]` operand, not at
    // some other position in the program.
    BEZEL_EXPECT_EQ(lineOfDiagnosticContaining(r, kFrozenRefArgument), line);
    // The compiler must not have reached the back end on this shape.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

}  // namespace

// The issue's literal repro, VERBATIM in shape: a `ref` argument naming a
// `FrozenArray<int>` element.
//
// §22.3 (v0.361) + stdlib §4.19 (v0.361): the argument must be an assignable
// storage location, and a `FrozenArray<T>` element is not one (getter-only
// indexer on a deeply immutable type). On the base this compiled and printed
// `6` — the frozen element was overwritten.
BEZEL_TEST(sema_frozen_array_ref_argument_9301,
           ref_argument_over_frozen_array_element_refused_spec_22_3) {
    auto r = runAot(R"bzl(module P9301;
public class Program
  public static method Inc(ref x: int) x := x + 1; end Inc;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(5);
    var f := FrozenArray<int>.From(a);
    Inc(ref f[0]);
    Console.WriteLine(f[0]);
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `f[0]` operand — line 8 of the program
    // above.
    expectFrozenElementArgumentRefused(r, 8u);
}

// The `out` SIBLING. §22.3: "For plain `out`, the same categories apply" —
// an `out` argument's copy-out on normal return is a write to the recipient's
// location, so it is the same write path.
BEZEL_TEST(sema_frozen_array_ref_argument_9301,
           out_argument_over_frozen_array_element_refused_spec_22_3) {
    auto r = runAot(R"bzl(module P9301O;
public class Program
  public static method Set(out x: int) x := 7; end Set;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(5);
    var f := FrozenArray<int>.From(a);
    Set(out f[0]);
    Console.WriteLine(f[0]);
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `f[0]` operand — line 8 of the program
    // above.
    expectFrozenElementArgumentRefused(r, 8u);
}

// The NESTED shape: `a[0][0]`, where the inner index's RECEIVER is itself a
// `FrozenArray<int>` element. The predicate reads the receiver's type, so the
// nested write path is refused by the same rule (and stdlib §4.19's element
// restriction refuses `FrozenArray<FrozenArray<int>>` outright, so the
// nesting is reached through a `FrozenArray<int>` ELEMENT of a plain array).
BEZEL_TEST(sema_frozen_array_ref_argument_9301,
           nested_ref_argument_over_frozen_array_element_refused_spec_4_19) {
    auto r = runAot(R"bzl(module P9301N;
public class Program
  public static method Inc(ref x: int) x := x + 1; end Inc;
  public static method Main(): int
    var b := new Array<int>();
    b.Add(5);
    var inner := FrozenArray<int>.From(b);
    var a := new Array<FrozenArray<int>>();
    a.Add(inner);
    Inc(ref a[0][0]);
    Console.WriteLine(a[0][0]);
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `a[0][0]` operand — line 10 of the
    // program above.
    expectFrozenElementArgumentRefused(r, 10u);
}

// THE ADMITTING TWIN — the suite's boundary control (lane contract §7): the
// SAME shape with a LEGAL value. A `ref` argument naming an element of a
// plain `Array<int>` is an assignable storage location (§22.3: "an indexer
// slot"), and `Array<T>`'s indexer declares a setter, so the rule must not
// reach it.
//
// This row is RED under a plausible wrong fix — a predicate broad enough to
// reject an index-expression ARGUMENT of any collection type (rather than of
// a `FrozenArray<T>` specifically) would reject this program.
//
// It loops 200 times and runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit): the `Array<int>` allocated per
// iteration is a heap block, and a per-iteration leak would show up as 200
// leaked allocations rather than hiding under the sanitizer's noise.
BEZEL_TEST(sema_frozen_array_ref_argument_9301,
           ref_argument_over_plain_array_element_admitted_spec_22_3) {
    auto r = runAotChecked(R"bzl(module P9301C;
public class Program
  public static method Inc(ref x: int) x := x + 1; end Inc;
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var a := new Array<int>();
      a.Add(i);
      Inc(ref a[0]);
      total := total + a[0];
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 1 + 2 + … + 200 = 20100.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20100\n"));
    assertNoLeak(r);
}
