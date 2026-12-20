// fix #10438 (spec §8.1 / §8.3 / §8.6 / §9.6 / §22.5, v0.363): a `string`
// receiver's `Equals` handed its ARGUMENT to the string comparison
// unconverted, and the compiler ABORTED with malformed IR.
//
// THE DEFECT (issue #10438, residue (1)). §9.6 declares `string`'s `Equals`
// as "the Object slot's own-typed spelling (§8.3): content-based; satisfies
// IEquatable<string>; a `string?` or `Object?` argument reaches it through
// the slot, null and non-strings unequal". The §9.6 member's lowering
// (`Emitter::tryLowerStringMethod`) fetched the argument through a RAW
// `lowerExpr` and handed it to `emitStringEq`, which compares two
// `bz_string*` — without asking whether the argument IS a string. A RECORD
// argument therefore arrived as the `%record.R` STRUCT and a NULLABLE
// argument as the `{ i8 hasValue; T }` CARRIER:
//
//   Both operands to ICmp instruction are not of the same type!
//     %str.sameptr = icmp eq ptr %6, %record.R %7
//   GEP base pointer is not a vector or a vector of pointers
//     %9 = getelementptr inbounds nuw %bz.string, %record.R %7, i32 0, i32 1
//   bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// MEASURED on r30-c1 (40811f90f): `s?.Equals(i)` over an `int?` argument and
// over a RECORD argument, `s.Equals(i)` and `s.Equals(r)` over the same two,
// and the `?.` spellings of both — every one of them ABORTS the compiler.
// The issue's own repro — a `string?` RECEIVER with a nullable `int?`
// argument — is the first row below.
//
// THE RULE. §8.1 declares exactly ONE `Equals`, and its two faces are chosen
// by the ARGUMENT's own type. A `string`/`string?` argument reaches §9.6's
// own-typed spelling (content equality); anything else — an `Object`, an
// interface, a class, a RECORD, a NULLABLE form (the carrier), a primitive
// — reaches §8.1's UNIVERSAL face, `Object.Equals(Object?)`, whose answer for
// a non-string `other` is FALSE. A VALUE-typed argument settles that answer
// statically (§4.6: a value type can never BE a string), so no box is minted
// and none is discharged; a REFERENCE-typed argument is decided by the slot's
// own comparison, which asks the runtime whether it is a string.
//
// This is the SAME rule the #10438 fix landed for a PRIMITIVE receiver
// (`primitiveEqualsArgSameFamily`): "anything else — an `Object`, an
// interface, a class, a `string`, a NULLABLE form (the carrier), or the other
// numeric family — reaches the universal `Object.Equals(Object?)`". §8.1's
// ONE member therefore has ONE route for its argument, whatever the
// receiver's kind, and §7.5's "`x?.M` resolves `M` as `x.M` does" holds for
// the string receiver as well.
//
// THE ROWS.
//   1. the issue's residue (1) VERBATIM — a `string?` receiver with a
//      nullable `int?` argument, both PARAMETERS;
//   2. the same shape with a RECORD argument;
//   3. the two spellings side by side, with a `string` argument, a `string?`
//      argument, an `Object?` argument, a nullable `int` and a record — the
//      `?.` spelling must answer what the `.` spelling answers;
//   4. the loop — 200 iterations of the issue's repro, each reaching the
//      universal member's argument path, so a per-call leak cannot hide
//      under the sanitizer's noise.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and its exit code, so a silent zero-fill cannot
// pass, and the leak row LOOPS so a per-call leak cannot hide under the
// sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (r30-c1 @
// 40811f90f): the compiler ABORTS with "IR verification failed (malformed IR
// emitted)", so the program never runs and never prints its answer. GREEN
// with the fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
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
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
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

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S RESIDUE (1), VERBATIM: a `string?` receiver with a NULLABLE
// `int?` argument, both PARAMETERS. The carrier must not reach the string
// comparison; the argument reaches §8.1's universal face, which answers FALSE
// for a non-string `other` (a nullable value type can never be a string —
// §4.6 — so the answer settles statically and no box is minted).
//
// FAILS-WITHOUT: the compiler aborts with "IR verification failed (malformed
// IR emitted)" — "Both operands to ICmp instruction are not of the same type!
// / %str.sameptr = icmp eq ptr %5, { i8, i32 } %7" — so the program never
// prints its answer.
// PASSES-WITH: "False", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_string_equals_universal_arg_10438,
           string_nullable_receiver_with_nullable_int_argument_answers_false) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Call(s: string?, i: int?): bool\n"
        "    return s?.Equals(i) ?? false;\n"
        "  end Call;\n"
        "  public static method Main(): int\n"
        "    var s: string? := \"x\";\n"
        "    Console.WriteLine(Call(s, 1));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "False\n");
}

// ===========================================================================
// THE RECORD-ARGUMENT VARIANT of the same residue: a `string?` receiver with
// a RECORD argument. The record's STRUCT must not reach the string
// comparison either — a record is a value type and can never be a string
// (§4.6), so the answer settles at FALSE.
//
// FAILS-WITHOUT: the compiler aborts with malformed IR ("Both operands to
// ICmp instruction are not of the same type! / %str.sameptr = icmp eq ptr
// %7, { i8, %record.R } %8").
// PASSES-WITH: "False", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_string_equals_universal_arg_10438,
           string_nullable_receiver_with_nullable_record_argument_answers_false) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "public record R(x: int);\n"
        "public class Program\n"
        "  public static method Call(s: string?, r: R?): bool\n"
        "    return s?.Equals(r) ?? false;\n"
        "  end Call;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Call(\"x\", new R(1)));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "False\n");
}

// ===========================================================================
// THE TWO SPELLINGS SIDE BY SIDE. §7.5: "`x?.M` resolves `M` as `x.M` does",
// so the `?.` spelling of §8.1's one member answers what the `.` spelling
// answers — and §9.6's own rule decides which face the argument reaches: a
// `string`/`string?` argument is the own-typed spelling (content equality),
// and anything else is the universal face (FALSE for a non-string).
//
// The `int?` argument goes through a PARAMETER on purpose: a local
// `var i: int? := 1` is NARROWED to `int` at its use site, and a
// non-nullable `int` argument is REFUSED by sema at this position (a
// pre-existing §5.1 false rejection, reported separately) — so the local
// spelling would not reach codegen at all.
//
// The `Object?` argument holds a CLASS INSTANCE, not a boxed `int`: a boxed
// value handed to `string.Equals` is never released — a PRE-EXISTING
// ownership defect (measured on the base: `var o: Object? := 1;
// s.Equals(o)` leaks 24 bytes under LeakSanitizer on the base compiler too),
// reported separately and deliberately not pinned here.
//
// FAILS-WITHOUT: the compiler aborts with malformed IR on the `?.` rows.
// PASSES-WITH: the eight lines below, exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_string_equals_universal_arg_10438,
           string_equals_argument_faces_match_the_dot_spelling) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "public record R(x: int);\n"
        "public class K\n"
        "  public X: int;\n"
        "  public constructor(x: int) this.X := x; end constructor;\n"
        "end K;\n"
        "public class Program\n"
        "  public static method CallI(s: string?, i: int?): bool\n"
        "    return s?.Equals(i) ?? false;\n"
        "  end CallI;\n"
        "  public static method Main(): int\n"
        "    var s: string? := \"x\";\n"
        "    var t: string := \"x\";\n"
        "    var tn: string? := \"x\";\n"
        "    var o: Object? := new K(1);\n"
        "    var r: R := new R(1);\n"
        "    Console.WriteLine(\"ncstr=\" + (s?.Equals(t) ?? false).ToString());\n"
        "    Console.WriteLine(\"dotstr=\" + s.Equals(t).ToString());\n"
        "    Console.WriteLine(\"ncstrn=\" + (s?.Equals(tn) ?? false).ToString());\n"
        "    Console.WriteLine(\"dotstrn=\" + s.Equals(tn).ToString());\n"
        "    Console.WriteLine(\"ncobj=\" + (s?.Equals(o) ?? false).ToString());\n"
        "    Console.WriteLine(\"dotobj=\" + s.Equals(o).ToString());\n"
        "    Console.WriteLine(\"ncint=\" + CallI(s, 1).ToString());\n"
        "    Console.WriteLine(\"dotrec=\" + s.Equals(r).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0,
                "ncstr=True\n"
                "dotstr=True\n"
                "ncstrn=True\n"
                "dotstrn=True\n"
                "ncobj=False\n"
                "dotobj=False\n"
                "ncint=False\n"
                "dotrec=False\n");
}

// ===========================================================================
// THE LOOP. 200 iterations of the issue's repro: each call reaches §8.1's
// universal member, whose argument path settles the answer statically (a
// nullable value type can never be a string — §4.6 — so no box is minted and
// there is nothing to discharge). A per-call leak would be 200 allocations.
//
// FAILS-WITHOUT: the compiler aborts with malformed IR, so the program never
// runs.
// PASSES-WITH: "calls=200 trues=0", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_string_equals_universal_arg_10438,
           string_equals_universal_argument_loops_200x_without_leak) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Call(s: string?, i: int?): bool\n"
        "    return s?.Equals(i) ?? false;\n"
        "  end Call;\n"
        "  public static method Main(): int\n"
        "    var s: string? := \"x\";\n"
        "    var calls := 0;\n"
        "    var trues := 0;\n"
        "    for var k in 0..<200 do\n"
        "      calls := calls + 1;\n"
        "      if Call(s, 1) then trues := trues + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(\"calls=\" + calls.ToString() +\n"
        "                     \" trues=\" + trues.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "calls=200 trues=0\n");
}
