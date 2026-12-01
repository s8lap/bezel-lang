// fix #9986 — a `DrainedEntry<K, V>` CLASS is implicitly converted to a
// PRIMITIVE at an ordinary assignment (`var n: int := entry`), SILENTLY: the
// `int` slot holds the drain entry's ADDRESS.
//
// §5.1 (v0.361) lists the implicit conversions and its table is CLOSED — the
// numeric widening/narrowing rows, the nullable rows, and the reference
// conversions (identity, class to base class up to `Object`, any type to
// `Object`, a type to an interface it implements, interface to extended
// interface, a type parameter to its bound, and the variance-induced ones) —
// and NO class→primitive row. The element `OwningDictionary<K, V>.Drain()`
// yields is the CLASS `DrainedEntry<K, V>` — stdlib §4.9 (v0.361) declares
// `public class DrainedEntry<K, V>: IDisposable where V: class` — so
// `var n: int := entry` over a drained entry has no row to satisfy and must be
// refused.
//
// MEASURED on the base (r30-c1 @ 58d09440f), before the fix: the program
// compiled CLEAN (exit 0, no diagnostic beyond the §28.3 must-use warning on
// the owned `d`) and the `int` slot took the entry class's ADDRESS. The
// WRITTEN spelling (`var e: DrainedEntry<string, R> := default(…); var n: int
// := e;`) behaved the same.
//
// THE CAUSE. `DrainedEntry<K, V>` has no user TypeSymbol under EITHER carrier
// of the name (`declaration == nullptr`), and every arm of the class→primitive
// family is keyed on something this type does not have: #1178's mixed
// class/primitive gate keys on `from->declaration != nullptr`; #4733's and
// #4760's built-in-class arms key on
// `common::isHeapPointerReferenceBuiltin`; #4767's value-builtin arm keys on
// `common::isReservedBuiltinTypeName`, and `DrainedEntry` is deliberately
// ABSENT from `common::kNonHeapReservedBuiltins` (that table is the #2974
// gate's EXEMPTION list — see src/common/BuiltinRegistry.cpp's own note on
// why `DictionaryEntry` / `DrainedEntry` stay out of it). So the conversion
// fell through every arm to the catch-all accept.
//
// RED WITHOUT THE FIX: on the base the program COMPILES and RUNS (silently),
// so `r.ran` is true and none of the §5.1 diagnostics these rows assert is
// emitted. Both reject rows assert the SPECIFIC diagnostic AND the line it is
// reported at — `failedAtCompileTimeWithRealLocation` alone would also pass on
// a crash's own backstop diagnostic, and it says nothing about the location.

#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;

namespace {

// The §5.1 diagnostic this fix adds: the closed table has no class→primitive
// row, and the source is the drain-entry class.
const char* kNoClassToPrimitive =
    "the source is the class `DrainedEntry<K, V>` (stdlib \xC2\xA7""4.9)";

// The §5.1 sub-rule the diagnostic cites.
const char* kRule51 = "\xC2\xA7""5.1";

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
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The 1-based SOURCE LINE the diagnostic carrying `needle` was reported at.
//
// `runAot` packs the driver's whole captured stderr into ONE Diagnostic at
// `SourceLocation{}` (see tests/support/aot_support.hpp), so the location is
// read out of the TEXT: the driver's own `<path>:<line>:<col>: ` prefix. The
// scan runs BACKWARD from the needle, so an earlier diagnostic in the same
// stderr (the §28.3 must-use warning on the owned dictionary) does not answer
// for the error.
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

// The shared expectation of the two reject rows: the program is refused AT
// COMPILE TIME, with the §5.1 diagnostic, at `line`.
void expectDrainedEntryToPrimitiveRefused(const JitResult& r, unsigned line) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoClassToPrimitive));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kRule51));
    // The diagnostic is reported AT the conversion site — the `entry` read,
    // not at some other position in the program.
    BEZEL_EXPECT_EQ(lineOfDiagnosticContaining(r, kNoClassToPrimitive), line);
    // The compiler must not have reached the back end on this shape.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

}  // namespace

// The issue's literal repro: the drained entry read into an `int`.
//
// §5.1 (v0.361) + stdlib §4.9 (v0.361): the `for` source's element type is
// the class `DrainedEntry<K, V>`, and §5.1 has no implicit conversion from a
// class reference to a primitive type. On the base this compiled and printed
// the entry class's ADDRESS.
BEZEL_TEST(sema_drain_entry_assign_9986,
           drained_entry_to_int_is_refused_spec_5_1) {
    auto r = runAot(R"bzl(module P9986;
public class R
  public constructor(v: int) end constructor;
end R;
public class Program
  public static method Main(): int
    var d := new OwningDictionary<string, R>();
    d.Add("a", new R(1));
    for var entry in d.Drain() do
      var n: int := entry;
      Console.WriteLine(n);
      entry.Dispose();
    end for;
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `entry` read — line 10 of the program
    // above.
    expectDrainedEntryToPrimitiveRefused(r, 10u);
}

// The WRITTEN carrier of the drain entry — `var e: DrainedEntry<string, R> :=
// default(…)` — is the SAME class, so the same §5.1 rule refuses it at the
// same target. The rule is not carrier-specific: `headName()` reads the
// synthetic `importedName` tag and the written annotation's astNode head
// alike, the same pair the §9.4 `DictionaryEntry` guard reads.
//
// On the base this compiled silently too (the `int` slot took the entry's
// address), so the row is RED without the fix.
BEZEL_TEST(sema_drain_entry_assign_9986,
           written_drained_entry_to_int_is_refused_spec_5_1) {
    auto r = runAot(R"bzl(module P9986;
public class R
  public constructor(v: int) end constructor;
end R;
public class Program
  public static method Main(): int
    var e: DrainedEntry<string, R> := default(DrainedEntry<string, R>);
    var n: int := e;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `e` read — line 8 of the program above.
    expectDrainedEntryToPrimitiveRefused(r, 8u);
}

// THE ADMITTING TWIN — every conversion of a drained entry that §5.1 DOES
// admit, still admitted: the entry-to-entry identity, the §8.6 boxing to
// `Object`, the §5.1 "a type to an interface it implements" row for
// `IDisposable`, and the `.Key` member read.
//
// This row is the suite's boundary control (lane contract §7): the corpus
// cannot express the 200-iteration leak check, and the row is RED under a
// plausible wrong fix — a predicate broad enough to reject the entry at ANY
// target (rather than at a CONCRETE PRIMITIVE one) would reject this program
// and this row would fail.
//
// It loops 200 times and runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit): the `OwningDictionary`, its
// value and the drained entry allocated per iteration are 200 heap blocks,
// and a per-iteration leak would show up as 200 leaked allocations rather
// than hiding under the sanitizer's noise.
BEZEL_TEST(sema_drain_entry_assign_9986,
           drained_entry_legal_conversions_are_admitted_spec_5_1) {
    auto r = runAotChecked(R"bzl(module P9986;
public class R
  public constructor(v: int) end constructor;
end R;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var d := new OwningDictionary<string, R>();
      d.Add("a", new R(1));
      for var entry in d.Drain() do
        var e2: DrainedEntry<string, R> := entry;
        var o: Object := entry;
        var id: IDisposable := entry;
        var k: string := entry.Key;
        total := total + k.Length;
        entry.Dispose();
      end for;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
