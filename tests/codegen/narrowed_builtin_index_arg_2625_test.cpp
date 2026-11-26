// Spec-derived regression test for issue #2625 — a narrowed NULLABLE value
// read passed to a BUILT-IN member's non-nullable VALUE-type parameter (the
// campaign:nullable-carrier family of #2605 / #2614 / #2618 / #6674 / #7621).
//
// ─── THE NORMATIVE SENTENCES (docs/, v0.359) ────────────────────────────────
//
// spec §22.6 "The argument's static type": "a read of a binding §7.4 has
//   narrowed non-null is of its non-nullable type, as §7.11 reads it" — so a
//   §7.4-NARROWED `int?` is EXACT at an `int` parameter and is admitted.
// spec §5.1 "Nullable conversions": a conversion lifts to the nullable forms
//   only ("`S?` implicitly converts to `T?` whenever `S` implicitly converts
//   to `T`") — so `int?` NEVER converts to `int`, and an UN-narrowed `int?`
//   reaches no non-nullable parameter.
// spec §7.3: assigning `null` to a non-nullable target is a compile error, so
//   the `null` LITERAL is inapplicable at an `int` parameter (§22.6: "A `null`
//   literal … is applicable at every nullable parameter and at no
//   non-nullable one").
// stdlib §4.4 / §4.5 / §5 / §2.7: the positions these programs use declare a
//   NON-nullable `int` — `Array<T>.RemoveAt(index: int)`,
//   `Array<T>.Insert(index: int, item: T)`,
//   `Array<T>.IndexOf(item: T, startIndex: int := 0)`,
//   `Array<T>.AsSpan(start: int[, length: int])`,
//   `Array<T>.AsReadOnlySpan(start: int[, length: int])`,
//   `OwningArray<T>.RemoveAt(index: int)`,
//   `OwningArray<T>.Insert(index: int, owned item: T)`,
//   `OwningArray<T>.PopAt(index: int)`, the §5 lazy tier's
//   `Take(count: int)` / `Skip(count: int)` / `ElementAt(index: int)`, and
//   `Random.Next(maxValue: int)` / `Random.Next(minValue: int, maxValue: int)`.
//
// ─── THE DEFECT (MEASURED on the base r30-c1 @ bc729a887) ──────────────────
//
// The built-in COLLECTION surface's integer index parameters were checked by
// NO gate: `checkBuiltinCollectionCallArgs`'s `isItemPosition` covers the
// ELEMENT / KEY positions only and deliberately excluded the index
// parameters. So BOTH spellings reached codegen with the read's
// `{i8 hasValue; int}` carrier intact:
//
//   * a §7.4-NARROWED read — a LEGAL argument (§22.6) — and the lowering's
//     `CreateSExt` / `CreateTrunc` on that carrier aborted the LLVM
//     verifier ("SExt only operates on integer" / "Trunc only operates on
//     integer"), a compile-time ICE on a legal program. `Array<T>.IndexOf`
//     did not even abort: it lowered NOTHING (the #3079 "failed to lower to
//     a value" warning) — a SILENT no-op;
//   * an UN-NARROWED `int?` — an INADMISSIBLE argument (§5.1) — was accepted
//     at all, and the `null` LITERAL with it.
//
// The same hole in `Random.Next` (§2.7) reached the `absRand` helper's
// `CreateICmpSLT` on the carrier ("Both operands to ICmp instruction are not
// of the same type!").
//
// The oracle is the program's OUTPUT (the accept rows) and a located §7
// diagnostic (the refuse row).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;

namespace {

// The issue's repro shape: a narrowed `int?` local, read at a built-in
// collection's integer index parameter.
std::string prog(const std::string& body) {
    return "module M; "
           "public class Item "
           "  public _v: int; "
           "  public constructor(v: int) _v := v; end constructor; "
           "end Item; "
           "public class P "
           "  private static method N(f: bool, k: int): int? "
           "    if f then return k; end; return null; "
           "  end N; "
           "  public static method Main(): int " +
           body +
           "    return 0; "
           "  end Main; "
           "end P;";
}

// A narrowed `int?` local, declared by the §7.4 "declaration's assignment"
// form, plus the early-exit null test that narrows it.
const char* kNarrowed = "    var n: int? := P.N(true, 1); "
                        "    if n = null then return 0; end;\n";

// An UN-narrowed `int?` local: the declaration's initializer is `null`, so
// no §7.4 fact is established (§7.4 "How narrowing is established").
const char* kUnnarrowed = "    var n: int? := null;\n";

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// with the program's own exit code and the exact expected output, and
// neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// ACCEPT: a §7.4-NARROWED read is the `int` it denotes (§22.6), and the
// built-in's lowering receives that `int` — not the carrier.
// ===========================================================================

// The ISSUE'S OWN REPRO: `Array<T>.RemoveAt(index)` with a narrowed `int?`.
// Pre-fix: "SExt only operates on integer" → IR verification failed.
BEZEL_TEST(codegen_narrowed_builtin_index_arg_2625,
           issue_array_RemoveAt_narrowed_index) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        "    var a := new Array<int>();\n"
        "    a.Add(10); a.Add(20); a.Add(30);\n"
        "    a.RemoveAt(n);\n"
        "    Console.WriteLine(a.Count);\n"
        "    Console.WriteLine(a[0]);\n"
        "    Console.WriteLine(a[1]);\n")),
        "2\n10\n30");
}

// The whole built-in family the audit named: `Array<T>`'s index parameters,
// `OwningArray<T>`'s, the §5 lazy tier's count/index parameters, and
// `Random.Next`'s. Pre-fix: every one of these aborted the verifier (or
// lowered nothing).
BEZEL_TEST(codegen_narrowed_builtin_index_arg_2625,
           collection_index_args_narrowed_family) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        std::string(kNarrowed) +
        // Array<T>.Insert(index: int, item: T)
        "    var a := new Array<int>();\n"
        "    a.Add(10); a.Add(20); a.Add(30);\n"
        "    a.Insert(n, 99);\n"
        "    Console.WriteLine(a[1]);\n"
        // Array<T>.IndexOf(item: T, startIndex: int := 0)
        "    var b := new Array<int>();\n"
        "    b.Add(10); b.Add(20); b.Add(30);\n"
        "    Console.WriteLine(b.IndexOf(30, n));\n"
        // Array<T>.AsSpan(start: int, length: int)
        "    var c := new Array<int>();\n"
        "    c.Add(10); c.Add(20); c.Add(30);\n"
        "    var sp := c.AsSpan(n, 2);\n"
        "    Console.WriteLine(sp.Length);\n"
        "    Console.WriteLine(sp[0]);\n"
        // stdlib §5: Take(count: int) / ElementAt(index: int)
        "    var d := new Array<int>();\n"
        "    d.Add(10); d.Add(20); d.Add(30);\n"
        "    var e := d.Take(n);\n"
        "    Console.WriteLine(e.Count());\n"
        "    Console.WriteLine(d.ElementAt(n));\n"
        // OwningArray<T>.PopAt(index: int)
        "    using var o := new OwningArray<Item>();\n"
        "    o.Add(new Item(1)); o.Add(new Item(2)); o.Add(new Item(3));\n"
        "    using var it := o.PopAt(n);\n"
        "    Console.WriteLine(it._v);\n"
        // stdlib §2.7: Random.Next(maxValue: int)
        "    using var r := new Random();\n"
        "    const v := r.Next(n);\n"
        "    Console.WriteLine(v >= 0 and v < 5);\n")),
        "99\n2\n2\n20\n1\n20\n2\nTrue");
}

// The DISPOSAL path the fix reaches: `OwningArray<T>.PopAt(index)` removes
// AND disposes the element it returns (§28.4). Looped 200x so a one-shot
// leak cannot hide under the sanitizer's noise, on the ASan/LSan oracle.
BEZEL_TEST(codegen_narrowed_builtin_index_arg_2625,
           collection_index_args_owning_popat_leak_200x) {
    expectClean(runAotChecked(prog(
        std::string(kNarrowed) +
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var a := new OwningArray<Item>();\n"
        "      a.Add(new Item(1)); a.Add(new Item(2)); a.Add(new Item(3));\n"
        "      using var it := a.PopAt(n);\n"
        "      total := total + it._v;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n")),
        0, "400\n");
}

// ===========================================================================
// REFUSE: an UN-narrowed `int?` (and the `null` literal) reaches no
// non-nullable parameter (§5.1, §7.3, §22.6). Pre-fix these programs were
// ACCEPTED and then ICEd in codegen.
// ===========================================================================

BEZEL_TEST(codegen_narrowed_builtin_index_arg_2625,
           issue_array_RemoveAt_unnarrowed_refused) {
    auto r = runAot(prog(
        std::string(kUnnarrowed) +
        "    var a := new Array<int>();\n"
        "    a.Add(10);\n"
        "    a.RemoveAt(n);\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    // `!r.ran` alone cannot tell a genuine rejection from a crash: pair it
    // with the real-location discriminator.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument to `Array<T>.RemoveAt` is nullable but the target "
           "type is non-nullable"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}

// The `null` LITERAL is inapplicable at every non-nullable parameter
// (§22.6) — and it is the spelling the §7.3 rule names.
BEZEL_TEST(codegen_narrowed_builtin_index_arg_2625,
           issue_array_RemoveAt_null_literal_refused) {
    auto r = runAot(prog(
        "    var a := new Array<int>();\n"
        "    a.Add(10);\n"
        "    a.RemoveAt(null);\n"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument to `Array<T>.RemoveAt` is nullable but the target "
           "type is non-nullable"));
}
