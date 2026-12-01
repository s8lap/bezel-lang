// Spec-derived regression test for issue #9465.
//
// SPEC: stdlib §3.3 / §4.14 / §4.15 (v0.361) declare, on the SPAN VIEW
// family,
//
//   public property IsEmpty: bool => Length = 0;          // §4.14 Span<T>      (l.2744)
//   public property IsEmpty: bool => Length = 0;          // §4.14 ReadOnlySpan<T> (l.2904)
//   public property IsEmpty: bool => Length = 0;          // §4.15 ArraySpan<T> (l.3261)
//   public property IsEmpty: bool => Length = 0;          // §4.15 ReadOnlyArraySpan<T> (l.3331)
//   public pure property IsEmpty: bool => Length = 0;     // §3.3 ReadOnlyStringSpan (l.1526)
//
// — EXPRESSION-BODIED properties, so every one of them is GET-ONLY. Spec
// §23.2 (v0.361) is the authority — its heading is "Expression-bodied
// read-only properties" and it says "On every body-bearing form — an
// expression-bodied property or indexer, a get-only block form, and the
// expression-bodied properties of choices, enums, and extensions —
// read-onlyness is already expressed by the shape" — and language spec §23.3
// (v0.361) is the ordinary read-only-property rule the diagnostic cites ("A
// read-only property in block form omits `set`"). §17.6 (v0.361) adds
// "Read-only locations cannot be incremented." None of them is an assignable
// location.
//
// THE DEFECT (silent acceptance): an assignment to a span record's read-only
// `IsEmpty` COMPILED. The span family's members are typed as INTRINSICS — the
// §4.15 / §4.14 read arm in ExprTypecheck_Calls.cpp gives `s.IsEmpty` the type
// `bool` outright — so they carry NO `PropertySymbol`, and every symbol-keyed
// rule in `ExprTC::checkPropertyWriteTarget` was skipped. The write reached
// codegen, where a builtin member has no lvalue address to store into: the
// store was DROPPED and the program compiled with exit 0 and only the
// `internal:` #4045 backstop warning.
//
// MEASURED on the base r30-c1 (`ff53e1e85`), `bezelc -c`:
//
//     var s := b.AsSpan();         s.IsEmpty := true;  -> exit 0, ONE
//         diagnostic, and it is a WARNING: "internal: assignment target
//         lvalue address failed to resolve (store dropped — target retains
//         its previous value) — #4045"
//     var s := b.AsReadOnlySpan(); s.IsEmpty := true;  -> exit 0, the same
//     var s := a.AsSpan();         s.IsEmpty := true;  -> exit 0, the same
//     var s := "abc".AsSpan();     s.IsEmpty := true;  -> exit 0, the same
//     var s := b.AsSpan();         s.IsEmpty++;        -> exit 0, NO
//         diagnostic at all
//
// §9.8's `Range<T>` is the SAME defect and the SAME rule, and it is ALREADY
// rejected on this base — the stdlib declares
// `public pure readonly property IsEmpty: bool;` on it, so the
// `common::isBuiltinReadOnlyDeclaredProperty` row #9480 widened answers it
// (MEASURED on this base: `r.IsEmpty := true` is refused with "cannot assign
// to read-only property `IsEmpty` — it has no setter (§23.3)"). That case is
// therefore NOT a row here (a row green on the base pins nothing); it is
// carried as a conformance-corpus candidate instead.
//
// The BIT tier (stdlib §4.14 / §4.15's `BitReader` / `BitWriter` /
// `ArrayBitReader` / `ArrayBitWriter`, which declare the same
// `public pure property IsEmpty: bool => BitLength = 0;`) is NOT implemented
// by this compiler (#3283), so no program can name one — `s.AsBitReader()` is
// refused with "no member `AsBitReader` on `Span<T>`" — and the rule has no
// reachable shape to answer.
//
// Every row below is RED on the pre-fix compiler (the program COMPILED) and
// GREEN with the fix (rejected with the specific diagnostic). The one
// boundary control is the READ of the same property — the admitting twin —
// which must keep compiling AND running.
#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own program: an `OwningBuffer<byte>`'s `Span<T>` (stdlib
// §4.14) and the write to its read-only `IsEmpty`.
const char* kSpanProgram =
    "module M; import System.Collections.Generic;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    using var b := new OwningBuffer<byte>(4);\n"
    "    var s := b.AsSpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The §4.14 read-only form of the same family.
const char* kReadOnlySpanProgram =
    "module M; import System.Collections.Generic;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    using var b := new OwningBuffer<byte>(4);\n"
    "    var s := b.AsReadOnlySpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The §4.15 array-backed form of the same family.
const char* kArraySpanProgram =
    "module M; import System.Collections.Generic;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    var a := new Array<int>();\n"
    "    a.Add(7);\n"
    "    var s := a.AsSpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The §4.15 array-backed READ-ONLY form of the same family.
const char* kReadOnlyArraySpanProgram =
    "module M; import System.Collections.Generic;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    var a := new Array<int>();\n"
    "    a.Add(7);\n"
    "    var s := a.AsReadOnlySpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The §3.3 `ReadOnlyStringSpan` form — a `string`'s `AsSpan()`.
const char* kReadOnlyStringSpanProgram =
    "module M;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    var s := \"abc\".AsSpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

std::string with(const char* tmpl, const char* stmt) {
    std::string out(tmpl);
    const std::string needle = "%s";
    const size_t at = out.find(needle);
    if (at != std::string::npos) out.replace(at, needle.size(), stmt);
    return out;
}

// Every diagnostic's text, one per line — the input the leak census reads.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The rejection every row below asserts: the driver rejected the program at
// compile time (a real source location — not a crash, a timeout or a
// signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text — and not the base's `internal:` #4045 WARNING.
bool rejectedWith(const char* tmpl, const char* stmt,
                  std::initializer_list<const char*> needles) {
    JitResult r = runAot(with(tmpl, stmt));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const char* n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

// The needles of the ASSIGNMENT spelling: the compiler's ORDINARY
// read-only-property diagnostic (byte-identical in shape to #9250's `Length`
// one, and to the one §9.8's `Range<T>` receiver already takes).
const std::initializer_list<const char*> kAssignNeedles = {
    "assign to", "read-only property `IsEmpty`", "no setter", "23.3"};

// The needles of the INCREMENT spelling (§17.6's wording).
const std::initializer_list<const char*> kIncrementNeedles = {
    "increment/decrement", "read-only property `IsEmpty`", "no setter",
    "17.6", "23.3"};

}  // namespace

// stdlib §4.14 + §23.3: the ISSUE'S OWN PROGRAM — a `Span<T>`'s `IsEmpty` is
// get-only, so the write is rejected with the ordinary read-only-property
// diagnostic.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           span_isempty_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kSpanProgram, "s.IsEmpty := true;",
                                   kAssignNeedles));
}

// stdlib §4.14 + §23.3: the `ReadOnlySpan<T>` form of the same family.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           readonly_span_isempty_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlySpanProgram, "s.IsEmpty := true;",
                                   kAssignNeedles));
}

// stdlib §4.15 + §23.3: the `ArraySpan<T>` form of the same family.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           array_span_isempty_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kArraySpanProgram, "s.IsEmpty := true;",
                                   kAssignNeedles));
}

// stdlib §4.15 + §23.3: the `ReadOnlyArraySpan<T>` form of the same family.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           readonly_array_span_isempty_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyArraySpanProgram,
                                   "s.IsEmpty := true;", kAssignNeedles));
}

// stdlib §3.3 + §23.3: the `ReadOnlyStringSpan` form — a `string`'s
// `AsSpan()`.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           readonly_string_span_isempty_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyStringSpanProgram,
                                   "s.IsEmpty := true;", kAssignNeedles));
}

// §17.6: "The operand must be an assignable lvalue … Read-only locations
// cannot be incremented." The increment spelling of the same write compiled
// on the base with NO diagnostic at all; it reaches the same check (the
// `incOp` argument of the shared check) and takes the increment wording.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           span_isempty_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(kSpanProgram, "s.IsEmpty++;",
                                   kIncrementNeedles));
}

// §6.6: the compound-assignment family (`x op= e` is `x := x op e`) reaches
// the same write target. `bool` has no compound operator, so the shape is
// the assignment whose right-hand side READS the same property.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           span_isempty_assignment_from_read_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(kSpanProgram, "s.IsEmpty := not s.IsEmpty;",
                                   kAssignNeedles));
}

// BOUNDARY CONTROL (the suite's one): the READ of the same property is the
// admitting twin — the property is get-only, not absent — so it must keep
// compiling AND running. RED under a plausible wrong fix: one that rejects
// every `IsEmpty` MEMBER ACCESS on a span receiver instead of every WRITE to
// it.
//
// The program reads the property 200 times, so the row also carries the loop
// the leak check needs: the count is on stdout (0 — the span has length 4, so
// it is not empty) and the exit code is 0.
BEZEL_TEST(builtin_readonly_span_isempty_reject_9465,
           span_isempty_read_stays_admitted_spec_23_3) {
    JitResult r = runAotChecked(
        "module M; import System.Collections.Generic;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<byte>(4);\n"
        "    var s := b.AsSpan();\n"
        "    var i := 0;\n"
        "    var n := 0;\n"
        "    while i < 200 do\n"
        "      if s.IsEmpty then\n"
        "        n := n + 1;\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0\n");
    // LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
