// fix #10040 (§9.7 / §30.14, v0.361): a record whose field is a BUILT-IN
// CLASS or INTERFACE type is BORROW-BEARING, so it is NOT sendable.
//
// §9.7 (Records and disposal), verbatim: "A field is borrow-carrying when:
// Its type is a reference type (class or interface, nullable or not,
// including the `T?` forms)." And: "Reference-typed fields whose declared
// types are runtime-managed (`string`, `Type`, function types) do not make the
// record borrow-bearing because runtime-managed values have unbounded lifetime
// by construction."
//
// §30.14 (Sendable types), verbatim: "a **record** is sendable iff it is not
// borrow-bearing and every field's type is sendable … The two conditions are
// independent and neither implies the other. The first excludes the components
// that carry origin-domain borrows, which the per-component condition would
// admit — a field whose declared type is a sendable class type other than the
// runtime-managed `Type` is still a borrow of an object the origin domain
// owns (§9.7)."
//
// THE DEFECT. `isSendableType`'s record branch (`src/sema/Sendability.cpp`,
// `fieldSendable`) rejected a class-typed field only when the field type
// carried a USER `TypeSymbol` of kind Class. A declaration-less BUILT-IN —
// `Array<int>`, `FrozenArray<int>`, `LinkedList<int>`, … — fell through to
// `isSendableType(ft)`, which answered "sendable" for a borrowing collection
// of sendable-value elements. So `record R(A: Array<int>)` was accepted as a
// `Domain.Spawn` argument, and the worker read the array AFTER the origin
// domain had freed it: a cross-domain heap-use-after-free (the issue's ASan
// report, reproduced from `--probe --asan`).
//
// ROWS.
//   R1 (RED on r30-c1) — the issue's own `Domain.Spawn` repro with
//      `record R(A: Array<int>)`: rejected with ONE not-sendable diagnostic at
//      the spawn site (line:col + text).
//   R2 (RED on r30-c1) — the same shape with a LINKED-LIST field
//      (`LinkedList<int>`). The stdlib has NO `List<T>`: stdlib §4.6 states
//      "The name `List<T>` is reserved and unused … `List<T>` is not defined
//      in this version", so the linked-list class is the shape the issue's
//      "List/Dictionary/Set" family names here.
//   C1 (BASE-GREEN control, suite `record_borrow_field_sendable_10012`) — a
//      `FrozenArray<int>` field stays rejected. This row is RED under the WRONG
//      fix that reads stdlib §4.19's "`FrozenArray<T>` is sendable" flatly and
//      lets the record branch consult the field type's own sendability (the
//      #10012 commit e40f57443's shape): that fix admitted
//      `record R(A: FrozenArray<int>)` and its ASan use-after-free is what the
//      ruling rejected. The row lives in a suite named after #10012 because it
//      pins THAT issue's settled answer (the coordinator's ruling of
//      2026-12-01: "a record with a `FrozenArray<T>` field is borrow-bearing
//      and not sendable"). #10012's own test file is NOT in the tree — its
//      commit e40f57443 was REJECTED (review rev-m30m34) — so this suite is
//      what the `10012` filter matches.
//   C2 (BASE-GREEN control) — a record of VALUE-TYPE and `string` fields is
//      still sendable: it is spawned 200× under the sanitizer, asserting the
//      program's stdout, its exit code and that nothing leaked. This row is
//      RED under the WRONG fix that rejects every record (an over-broad
//      borrow test), and it is the admitting twin of R1: the same shape with a
//      legal field.
//
// Authority: §9.7, §30.14 (v0.361); stdlib §4.6 (the reserved `List<T>` name),
// stdlib §4.19 (`FrozenArray<T>` is a class).

#include <algorithm>
#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in a diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The number of diagnostics carrying `sub`.
int countDiagnosticsContaining(const JitResult& r, const std::string& sub) {
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) ++n;
    return n;
}

// The <line>:<col> the diagnostic that carries `sub` is reported at, or
// (0, 0) when there is none. The AOT harness packs the driver's whole stderr
// into ONE diagnostic, so the location is read off the TEXT's
// `<path>:<line>:<col>: ` prefix (the same reading
// `failedAtCompileTimeWithRealLocation` makes).
std::pair<int, int> locationOfDiagnosticContaining(const JitResult& r,
                                                    const std::string& sub) {
    static const std::regex kLoc(R"(:(\d+):(\d+): )");
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t pos = d.message.find(sub);
        if (pos == std::string::npos) continue;
        // The prefix is on the same line as `sub`.
        std::size_t lineStart = d.message.rfind('\n', pos);
        lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;
        std::size_t lineEnd = d.message.find('\n', pos);
        std::string line = d.message.substr(
            lineStart, (lineEnd == std::string::npos ? d.message.size()
                                                      : lineEnd) -
                           lineStart);
        std::smatch m;
        if (!std::regex_search(line, m, kLoc)) continue;
        return {std::stoi(m[1].str()), std::stoi(m[2].str())};
    }
    return {0, 0};
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
}

// The issue's own repro, as a program string. The delay loop is the issue's
// (400 000 000 iterations) shortened to 1000: that loop only widens the ASan
// race window of the fail-without report, and a program that is REJECTED
// never runs — keeping it huge would turn the fail-without arm into a
// timeout instead of a clean "was not rejected" failure.
const char* kArrayFieldRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public record R(A: Array<int>);\n"
    "public class Worker\n"
    "  public static method Run(r: R): int\n"
    "    var s := 0;\n"
    "    for var i in 0..<1000 do s := s + (i mod 2); end for;\n"
    "    var t := 0;\n"
    "    for var k in 0..<1000 do t := t + r.A[k mod 3]; end for;\n"
    "    return t + s;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Spawn1();\n"
    "    Console.WriteLine(await t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "  public static method Spawn1(): owned Task<int>\n"
    "    using var a: Array<int> := [1, 2, 3];\n"
    "    return Domain.Spawn(Worker.Run, new R(a));\n"
    "  end Spawn1;\n"
    "end C;\n";

// The same shape with a LINKED-LIST field. The stdlib has no `List<T>`
// (stdlib §4.6: the name is reserved and unused), so the linked-list class is
// the family member the issue names.
const char* kLinkedListFieldRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public record R(A: LinkedList<int>);\n"
    "public class Worker\n"
    "  public static method Run(r: R): int\n"
    "    return r.A.Count;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Spawn1();\n"
    "    Console.WriteLine(await t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "  public static method Spawn1(): owned Task<int>\n"
    "    using var a: LinkedList<int> := [1, 2, 3];\n"
    "    return Domain.Spawn(Worker.Run, new R(a));\n"
    "  end Spawn1;\n"
    "end C;\n";

// A `FrozenArray<int>` field — a CLASS (stdlib §4.19), so the record is
// borrow-bearing and not sendable.
const char* kFrozenArrayFieldRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public record R(A: FrozenArray<int>);\n"
    "public class Worker\n"
    "  public static method Run(r: R): int\n"
    "    return r.A.Length;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    using var t := Spawn1();\n"
    "    Console.WriteLine(await t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "  public static method Spawn1(): owned Task<int>\n"
    "    using var a: Array<int> := [1, 2, 3];\n"
    "    using var z := FrozenArray<int>.From(a);\n"
    "    return Domain.Spawn(Worker.Run, new R(z));\n"
    "  end Spawn1;\n"
    "end C;\n";

// The ADMITTING TWIN of R1: the same `Domain.Spawn` shape with a record of
// VALUE-TYPE and `string` fields — no borrow, so the record is sendable
// (§30.14's first condition) and the program runs.
const char* kValueFieldRecordProgram =
    "module M;\n"
    "import System;\n"
    "public record R(A: int, B: string, C: bool);\n"
    "public class Worker\n"
    "  public static method Run(r: R): int\n"
    "    return r.A + r.B.Length + (if r.C then 1 else 0);\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var t := Domain.Spawn(Worker.Run, new R(i, \"x\", true));\n"
    "      total := total + await t;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

const char* kNotSendable = "Domain.Spawn argument is not sendable";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — the issue's own repro: a record with an `Array<int>` field is
// borrow-bearing (§9.7) and so NOT sendable (§30.14). RED on r30-c1 (the base
// compiled the program and the worker read freed memory).
// ---------------------------------------------------------------------------
BEZEL_TEST(record_borrow_field_sendable_10040,
           array_field_record_rejected_not_sendable_spec_9_7) {
    auto r = runAot(kArrayFieldRepro);
    // ONE not-sendable diagnostic, at the spawn site.
    BEZEL_EXPECT_EQ(countDiagnosticsContaining(r, kNotSendable), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The site is the spawn call's `new R(a)` argument — the 18th line of the
    // program (1-based), at the column that argument starts.
    auto loc = locationOfDiagnosticContaining(r, kNotSendable);
    const std::string src = kArrayFieldRepro;
    const std::size_t argPos = src.find("new R(a)");
    const std::size_t argLine =
        1 + static_cast<std::size_t>(
                std::count(src.begin(), src.begin() + static_cast<long>(argPos),
                           '\n'));
    const std::size_t lineStart = src.rfind('\n', argPos) + 1;
    const int argCol = static_cast<int>(argPos - lineStart) + 1;
    BEZEL_EXPECT_EQ(loc.first, static_cast<int>(argLine));
    BEZEL_EXPECT_EQ(loc.second, argCol);
    // And the text names the rule.
    BEZEL_EXPECT_TRUE(
        countDiagnosticsContaining(r, "§30.14") >= 1);
}

// ---------------------------------------------------------------------------
// R2 — the same shape with a LINKED-LIST field (the stdlib has no `List<T>`;
// stdlib §4.6 reserves the name).
// ---------------------------------------------------------------------------
BEZEL_TEST(record_borrow_field_sendable_10040,
           linked_list_field_record_rejected_not_sendable_spec_9_7) {
    auto r = runAot(kLinkedListFieldRepro);
    BEZEL_EXPECT_EQ(countDiagnosticsContaining(r, kNotSendable), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    auto loc = locationOfDiagnosticContaining(r, kNotSendable);
    const std::string src = kLinkedListFieldRepro;
    const std::size_t argPos = src.find("new R(a)");
    const std::size_t argLine =
        1 + static_cast<std::size_t>(
                std::count(src.begin(), src.begin() + static_cast<long>(argPos),
                           '\n'));
    const std::size_t lineStart = src.rfind('\n', argPos) + 1;
    const int argCol = static_cast<int>(argPos - lineStart) + 1;
    BEZEL_EXPECT_EQ(loc.first, static_cast<int>(argLine));
    BEZEL_EXPECT_EQ(loc.second, argCol);
}

// ---------------------------------------------------------------------------
// C1 (BASE-GREEN control) — a `FrozenArray<int>` field stays rejected: the
// class is borrow-bearing by §9.7 whatever stdlib §4.19 says about the class
// ITSELF being sendable. RED under the wrong fix that lets the record branch
// consult the field type's own sendability (e40f57443's shape).
// ---------------------------------------------------------------------------
BEZEL_TEST(record_borrow_field_sendable_10012,
           frozen_array_field_record_rejected_not_sendable_control_spec_9_7) {
    auto r = runAot(kFrozenArrayFieldRepro);
    BEZEL_EXPECT_EQ(countDiagnosticsContaining(r, kNotSendable), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// ---------------------------------------------------------------------------
// C2 (BASE-GREEN control) — the admitting twin: a record of value-type and
// `string` fields is NOT borrow-bearing, so it stays sendable and the program
// runs — 200 spawns under the sanitizer, asserting stdout, the exit code and
// that nothing leaked. RED under the wrong fix that rejects every record.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_borrow_field_sendable_10040,
           value_field_record_still_sendable_control_spec_30_14) {
    auto r = runAot(kValueFieldRecordProgram);
    didNotCrash(r, 0, "20300\n");
    assertNoLeak(r);
}
