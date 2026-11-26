// fix #8614 (spec §7.5, stdlib §4.1 / §4.2, v0.359): the `?.` spelling of the
// `IsReadOnly` PROPERTY on a COLLECTION INTERFACE must PERFORM the read, like
// the `.` spelling does — never be silently dropped.
//
// THE RULES.
//   §7.5 (docs/Bezel_Language_Spec.md, v0.357) "`x?.M` returns null if `x` is
//   null; otherwise it performs the access. The result type is always
//   nullable." The `?.` spelling resolves the member exactly as the `.`
//   spelling does — so the two spellings of ONE member may not disagree (the
//   rule #8582 and #8583 record, and #7557 applied it to `Count` / `Contains`).
//   stdlib §4.1 (v0.357) `ICollection<T>` declares `readonly property
//   IsReadOnly: bool;`, and `IList<T>` inherits it.
//   stdlib §4.2 (v0.357) `IOwningCollection<T>` declares the same member,
//   and `IOwningList<T>` inherits it.
//   stdlib §4.1 fixes the VALUE: "`IsReadOnly` is `false` for every
//   standard collection implementing `ICollection<T>` … The standard library
//   currently ships no read-only `ICollection<T>` implementation" — so the
//   read answers `false` on every standard collection.
//
// THE DEFECT (issue #8614, MEASURED on r30-c1 @ 44419fd18).
//   `c?.IsReadOnly` on an `ICollection<T>?` receiver was SILENTLY DROPPED: the
//   `?.` spelling reached NO typing arm in `ExprTC::resolveNullCondMember`, so
//   the node stayed UNTYPED, the `??` had nothing to lower, and the whole
//   enclosing statement emitted NOTHING — not even the line terminator. The
//   program exited 0 and printed an empty stdout, signalled only by the
//   `internal:` #3079 "failed to lower to a value" warning.
//
//   The `.` spelling of the SAME member on the SAME receiver is PERFORMED
//   (codegen's #7017 arm lowers it to the constant `false`), so the `?.`
//   spelling may not vanish where the `.` spelling answers.
//
// THE FIX.
//   * sema (`ExprTC::resolveNullCondMember`): the `?.` access is typed `bool?`
//     — §7.5's nullable of the member's type — when the receiver's head
//     DECLARES the property. The predicate is
//     `isDocumentedBuiltinCollectionMember(head, "IsReadOnly")`, the ONE
//     authority for which collection-interface head declares which member
//     (stdlib §4.1 / §4.2); it admits exactly `ICollection` / `IList` /
//     `IOwningCollection` / `IOwningList`.
//   * codegen (`Emitter::lowerExpr`'s NullCondMemberExpr arm): the `?.`
//     spelling is routed through the `.` spelling's OWN #7017 lowering over a
//     synthetic `.` node whose target is a pinned placeholder carrying the
//     already-lowered receiver, with a null-receiver short-circuit first — so
//     the two spellings of ONE member cannot disagree about the VALUE.
//
// Every row below is load-bearing: each one FAILS on the base commit (the
// statement was dropped: the program compiled, printed nothing, and exited 0)
// and PASSES with the fix.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// A program that is REJECTED at compile time with the given diagnostic, and
// that ran nothing. (runAot synthesizes an Error diagnostic for a runtime
// crash too, so this checks the TEXT as well as the absence of a run.)
bool rejectedWith(const std::string& program, const std::string& needle) {
    JitResult r = runAot(program);
    if (r.ran || !r.stdoutText.empty()) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The issue's own repro shape: a collection-interface view over an Array.
std::string prog(const std::string& body) {
    return "module M; import System; import System.Linq; "
           "class P "
           "  public static method Main(): int " +
           body + " return 0; end Main; end P;";
}

// The owning variant (stdlib §4.5): an OwningArray viewed through the owning
// collection interfaces. `R` is a class element, so the owning collection
// disposes it at scope end.
std::string owningProg(const std::string& body) {
    return "module M; import System; import System.Linq; "
           "class R public V: int; "
           "  public constructor(v: int) V := v; end constructor; end R; "
           "class P "
           "  public static method Main(): int "
           "    using var a := new OwningArray<R>(); "
           "    a.Add(move (new R(1))); a.Add(move (new R(2))); " +
           body + " return 0; end Main; end P;";
}

// Every diagnostic's text, joined — the channel the sanitizer's report
// arrives on (the checked oracle reports an abort and any sanitizer report
// as `ran == false`, and puts the report's text in the diagnostics).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The positive oracle: the program RAN, exited 0, printed exactly `expected`,
// and leaked nothing. The ASan/LSan leg is the checked oracle's
// (`runAotChecked` compiles the generated code with the sanitizer on), so a
// leak in the `?.` lowering would be reported here.
void expectStdout(const std::string& program, const char* expected) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(expected));
    const std::string text = diagnosticText(r);
    // No sanitizer report at all: the checked oracle compiles the generated
    // code with ASan/LSan on, so a leak or a bad access in the `?.` lowering
    // would print one.
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    // LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
    // LSan prints a SUMMARY line only when it finds a leak, so "no summary"
    // is 0.
    unsigned long long leakedBytes = 0;
    unsigned long long leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary) {
        BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
        BEZEL_EXPECT_EQ(leakedBytes, 0ull);
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S OWN REPRO — `c?.IsReadOnly` on an `ICollection<T>?`.
// ---------------------------------------------------------------------------

// stdlib §4.1 / §7.5: the receiver is NOT null, so the access is PERFORMED
// and the member's value is `false` (stdlib §4.1: "`IsReadOnly` is `false` for
// every standard collection implementing `ICollection<T>`").
//
// Before the fix this printed NOTHING at all — the whole `Console.WriteLine`
// was dropped behind the internal #3079 warning, and the program exited 0.
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           icol_isread_only_present_receiver_spec_7_5) {
    expectStdout(
        prog("  var a: Array<int> := [7, 8, 9]; "
             "  var c: ICollection<int>? := a; "
             "  Console.WriteLine(c?.IsReadOnly ?? false); "),
        "False\n");
}

// stdlib §4.1 / §7.5: a NULL receiver yields NULL (§7.5: "`x?.M` returns null
// if `x` is null; otherwise it performs the access"), so the `??` default is
// taken — `true` here, where the present-receiver row answers `false`. The two
// rows together are what distinguishes "the read happened" from "the `??` fell
// back to its default".
//
// Before the fix this printed NOTHING (the statement was dropped).
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           icol_isread_only_null_receiver_spec_7_5) {
    expectStdout(
        prog("  var c: ICollection<int>? := null; "
             "  Console.WriteLine(c?.IsReadOnly ?? true); "),
        "True\n");
}

// ---------------------------------------------------------------------------
// THE OTHER HEADS THAT DECLARE THE MEMBER — stdlib §4.1 / §4.2.
// ---------------------------------------------------------------------------

// stdlib §4.1: `IList<T>` inherits `IsReadOnly` from `ICollection<T>`, so the
// `?.` spelling performs the read there too.
//
// Before the fix this printed NOTHING (the statement was dropped).
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           ilist_isread_only_present_receiver_spec_7_5) {
    expectStdout(
        prog("  var a: Array<int> := [7, 8, 9]; "
             "  var c: IList<int>? := a; "
             "  Console.WriteLine(c?.IsReadOnly ?? false); "),
        "False\n");
}

// stdlib §4.1 / §7.5: the null-receiver arm of the same head.
//
// Before the fix this printed NOTHING (the statement was dropped).
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           ilist_isread_only_null_receiver_spec_7_5) {
    expectStdout(
        prog("  var c: IList<int>? := null; "
             "  Console.WriteLine(c?.IsReadOnly ?? true); "),
        "True\n");
}

// stdlib §4.2: `IOwningCollection<T>` declares `IsReadOnly` itself, and the
// owning standard collections answer `false` (stdlib §4.1's sentence, §4.2's
// pair).
//
// Before the fix this printed NOTHING (the statement was dropped).
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           iowningcoll_isread_only_present_receiver_spec_7_5) {
    expectStdout(
        owningProg("  var c: IOwningCollection<R>? := a; "
                   "  Console.WriteLine(c?.IsReadOnly ?? false); "),
        "False\n");
}

// stdlib §4.2: `IOwningList<T>` inherits `IsReadOnly` from
// `IOwningCollection<T>`.
//
// Before the fix this printed NOTHING (the statement was dropped).
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           iowninglist_isread_only_present_receiver_spec_7_5) {
    expectStdout(
        owningProg("  var c: IOwningList<R>? := a; "
                   "  Console.WriteLine(c?.IsReadOnly ?? false); "),
        "False\n");
}

// stdlib §4.2 / §7.5: the null-receiver arm of the owning head.
//
// Before the fix this printed NOTHING (the statement was dropped).
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           iowningcoll_isread_only_null_receiver_spec_7_5) {
    expectStdout(
        owningProg("  var c: IOwningCollection<R>? := null; "
                   "  Console.WriteLine(c?.IsReadOnly ?? true); "),
        "True\n");
}

// ---------------------------------------------------------------------------
// THE READ IS A REAL `bool?` — it stores into a `bool?` local and carries the
// member's value (not a zero-initialised placeholder).
// ---------------------------------------------------------------------------

// stdlib §4.1 / §7.5: the `?.` result is the nullable of the member's type,
// so `var b: bool? := c?.IsReadOnly;` holds `false` (present receiver) — and
// the `??` answers `false`, NOT the `true` a degraded (zero-initialised)
// slot would answer.
//
// Before the fix the initializer degraded to a zero-initialised value (the
// #2434 note), so the local was NULL and the row answered `True`.
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           icol_isread_only_local_initializer_spec_7_5) {
    expectStdout(
        prog("  var a: Array<int> := [7, 8, 9]; "
             "  var c: ICollection<int>? := a; "
             "  var b: bool? := c?.IsReadOnly; "
             "  Console.WriteLine(b ?? true); "),
        "False\n");
}

// ---------------------------------------------------------------------------
// THE HEAD THAT DOES NOT DECLARE THE MEMBER — the `?.` spelling stays a
// diagnostic, exactly as the `.` spelling is (stdlib §4.1 declares no
// `IsReadOnly` on `IReadOnlyCollection<T>` / `IReadOnlyList<T>`).
//
// THIS IS THE SUITE'S ONE GREEN CONTROL (the other nine rows are RED on the
// base). It is green on the base because the `?.` spelling was ALREADY
// refused there — and it must STAY refused, so it goes RED under a wrong fix
// whose receiver predicate over-reaches (one that admits every collection
// interface head, including the two that declare no `IsReadOnly`).
// ---------------------------------------------------------------------------

// stdlib §4.1: `IReadOnlyCollection<T>` declares `Count` / `GetEnumerator`
// only — so `c?.IsReadOnly` there is the SAME diagnostic the `.` spelling
// draws ("no member `IsReadOnly` on `IReadOnlyCollection`"), and never a
// silently dropped statement.
//
// Before the fix the `?.` spelling was dropped SILENTLY: the program compiled,
// printed nothing, and exited 0 with no diagnostic at all.
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           irocol_isread_only_stays_rejected_spec_stdlib_4_1) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        prog("  var a: Array<int> := [7, 8, 9]; "
             "  var c: IReadOnlyCollection<int>? := a; "
             "  Console.WriteLine(c?.IsReadOnly ?? false); "),
        "no member `IsReadOnly` on `IReadOnlyCollection`"));
}

// ---------------------------------------------------------------------------
// THE LOOP — the `?.` lowering runs per iteration, and the repeated read
// leaks nothing (the ASan/LSan leg of the checked oracle).
// ---------------------------------------------------------------------------

// stdlib §4.1 / §7.5: 200 reads over a PRESENT receiver and 200 over a NULL
// one, each counted. The present receiver answers `false` 200 times, the null
// receiver answers null 200 times (the `?? true` default).
//
// Before the fix the `if` condition's expression failed to lower, so the
// whole statement was dropped and the counter stayed 0 — the row answers
// `0` instead of `400`.
BEZEL_TEST(null_cond_isread_only_collection_iface_8614,
           icol_isread_only_loop_200_no_leak_spec_7_5) {
    expectStdout(
        prog("  var a: Array<int> := [7, 8, 9]; "
             "  var c: ICollection<int>? := a; "
             "  var cn: ICollection<int>? := null; "
             "  var n := 0; var i := 0; "
             "  while i < 200 do "
             "    if (c?.IsReadOnly ?? true) = false then n := n + 1; end if; "
             "    if (cn?.IsReadOnly ?? true) = true then n := n + 1; end if; "
             "    i := i + 1; "
             "  end while; "
             "  Console.WriteLine(n); "),
        "400\n");
}
