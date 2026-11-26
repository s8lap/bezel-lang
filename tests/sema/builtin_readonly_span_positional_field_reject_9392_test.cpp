// Regression tests for issue #9392 — an assignment to a span record's OTHER
// POSITIONAL FIELDS (`Start` / `Buffer` / `Source`) COMPILED with only an
// `internal:` warning, and the store was silently dropped.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// stdlib §4.14 (v0.360) declares `public record Span<T>(Buffer:
// OwningBuffer<T>, Start: int, Length: int)` and `public record
// ReadOnlySpan<T>(Buffer: OwningBuffer<T>, Start: int, Length: int)`;
// §4.15 (v0.360) declares `public record ArraySpan<T>(Source: Array<T>, Start:
// int, Length: int)` and `public record ReadOnlyArraySpan<T>(Source: Array<T>,
// Start: int, Length: int)`; §3.3 (v0.360) declares `public record
// ReadOnlyStringSpan(Source: string, Start: int, Length: int)`.
//
// `Start` / `Buffer` / `Source` are POSITIONAL FIELDS exactly as `Length` is,
// so their auto-generated properties are read-only too: language spec §9.4
// (v0.360) says "Properties auto-generated from positional fields are
// read-only", §9.1 (v0.360) says "Public read-only properties, one per
// positional field, with the same names".  A USER record's positional field is
// ALREADY refused, with the diagnostic
//
//     cannot assign to the auto-generated property `X` of a positional record
//     — a record's positional-field properties are read-only (§9.1 / §9.4)
//
// (fix #2309).  The compiler-INTRINSIC span records did not get that refusal:
// their members resolve to no `PropertySymbol` and no `FieldSymbol`, so every
// rule keyed on a symbol was skipped.
//
// #9272 already refused the `Length` of these heads; the OTHER positional
// fields were the same silent acceptance.
//
// THE DEFECT (MEASURED on the base r30-c1 (`4e63ae00e`), `bezelc -c`):
//
//     using var b := new OwningBuffer<byte>(4);
//     var s := b.AsSpan();
//     s.Start := 3;
//       -> exit 0, one diagnostic:
//          "internal: assignment target lvalue address failed to resolve
//           (store dropped — target retains its previous value) — #4045"
//
// and the same for `s.Buffer := b;`, `s.Source := a;` and the compound
// spelling `s.Start += 1;`.
//
// THE FIX. `ExprTC::checkPropertyWriteTarget` (src/sema/ExprTypecheck.cpp)
// now runs the same write-target check on the span family's positional
// fields, keyed on `sema::intrinsicSpanComponentSlot` — the record's OWN
// declared component set (slot 0 is the source component, 1 is `Start`, 2 is
// `Length`), so the rule covers exactly the record's positional fields.
//
// Every rejection below asserts on diagnostic TEXT, never on the coarse "did
// not run" signal: runAot's WIFSIGNALED branch synthesizes an Error for a
// runtime SIGSEGV too, so a bare `!ran` cannot tell a genuine rejection from
// a crash.  Each row therefore pairs `failedAtCompileTimeWithRealLocation`
// (the house discriminator for "the driver rejected the program at compile
// time, with a real source location, and not a crash / timeout / signal") with
// an assertion on the SPECIFIC diagnostic, and that the diagnostic is an ERROR
// (not the `internal:` #4045 warning the base produced).
//
// Spec: stdlib §3.3 / §4.14 / §4.15 (the span records' positional fields),
// language spec §9.1 / §9.4 (a positional record's generated property is
// read-only), §17.6 ("Read-only locations cannot be incremented"), §6.6 (the
// compound-assignment family), §2.3 / §2.7 rule 1 (the shadowing of an
// always-available name). Spec revision v0.360.
//
// Model: none — the spec decides the case (stdlib §3.3 / §4.14 / §4.15 +
// §9.1 / §9.4).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// stdlib §4.14's `Span<T>`.
const char* kSpan =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new OwningBuffer<byte>(4);\n"
    "    var s := b.AsSpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §4.14's `ReadOnlySpan<T>`.
const char* kReadOnlySpan =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new OwningBuffer<byte>(4);\n"
    "    var s := b.AsReadOnlySpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §4.15's `ArraySpan<T>`.
const char* kArraySpan =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new Array<int>();\n"
    "    a.Add(7);\n"
    "    var s := a.AsSpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §4.15's `ReadOnlyArraySpan<T>`.
const char* kReadOnlyArraySpan =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new Array<int>();\n"
    "    a.Add(7);\n"
    "    var s := a.AsReadOnlySpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §3.3's `ReadOnlyStringSpan`.
const char* kReadOnlyStringSpan =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var s := \"abc\".AsSpan();\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A USER class that shadows the stdlib's `Span<T>` (§2.3) and declares a
// WRITABLE `Start` — the accepting twin of the family.
//
// (A CLASS, not a record: §9.4's "value receivers are borrows" refuses a
// record accessor body's store into the receiver's own storage, so a record
// cannot declare a writable `Start` at all — §9.4's second boundary, "In the
// body form, properties may be declared with any mutability", is reachable
// only from a class.)
const char* kUserSpanClass =
    "module P; import System;\n"
    "public class Span<T>\n"
    "  private _start: int := 0;\n"
    "  public property Start: int\n"
    "    get => _start;\n"
    "    set => _start := value;\n"
    "  end Start;\n"
    "end Span;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var s := new Span<int>();\n"
    "    s.Start := 3;\n"
    "    Console.WriteLine(s.Start);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A USER record that shadows the stdlib's `Span<T>` (§2.3) with a POSITIONAL
// field — its positional-field property is refused by the EXISTING user-record
// rule, so the program is rejected on the base too — but with EXACTLY ONE
// diagnostic.
const char* kUserSpanPositionalRecord =
    "module P; import System;\n"
    "public record Span<T>(Start: int, Length: int);\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var s := new Span<int>(0, 3);\n"
    "    s.Start := 3;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

std::string with(const char* tmpl, const char* stmt) {
    std::string out(tmpl);
    const std::string needle = "%s";
    const size_t at = out.find(needle);
    if (at != std::string::npos) out.replace(at, needle.size(), stmt);
    return out;
}

// The rejection every row below asserts: the driver rejected the program at
// compile time (a real source location, not a crash / timeout / signal), and
// the diagnostic is the SPECIFIC one.
bool rejectedWith(const char* tmpl, const char* stmt,
                  std::initializer_list<const char*> needles) {
    auto r = runAot(with(tmpl, stmt));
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

// The needles of the ASSIGNMENT spelling (§9.1 / §9.4).
const std::initializer_list<const char*> kPositionalAssignNeedles = {
    "assign to", "auto-generated property", "positional record", "read-only",
    "9.1", "9.4"};

// The needles of the INCREMENT spelling (§17.6).
const std::initializer_list<const char*> kPositionalIncrementNeedles = {
    "increment/decrement", "auto-generated property", "positional record",
    "read-only", "9.1", "9.4", "17.6"};

}  // namespace

// stdlib §4.14 + §9.1 / §9.4: `Span<T>.Start` is a positional field, so its
// auto-generated property is read-only and the write is rejected with the
// positional-record diagnostic.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           span_start_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kSpan, "s.Start := 3;", kPositionalAssignNeedles));
}

// stdlib §4.14 + §9.1 / §9.4: the same rule on `Span<T>.Buffer`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           span_buffer_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kSpan, "s.Buffer := b;", kPositionalAssignNeedles));
}

// stdlib §4.14 + §9.1 / §9.4: the same rule on `ReadOnlySpan<T>.Start`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           readonly_span_start_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kReadOnlySpan, "s.Start := 3;", kPositionalAssignNeedles));
}

// stdlib §4.14 + §9.1 / §9.4: the same rule on `ReadOnlySpan<T>.Buffer`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           readonly_span_buffer_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kReadOnlySpan, "s.Buffer := b;", kPositionalAssignNeedles));
}

// stdlib §4.15 + §9.1 / §9.4: the same rule on `ArraySpan<T>.Start`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           array_span_start_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kArraySpan, "s.Start := 3;", kPositionalAssignNeedles));
}

// stdlib §4.15 + §9.1 / §9.4: the same rule on `ArraySpan<T>.Source`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           array_span_source_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kArraySpan, "s.Source := a;", kPositionalAssignNeedles));
}

// stdlib §4.15 + §9.1 / §9.4: the same rule on `ReadOnlyArraySpan<T>.Start`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           readonly_array_span_start_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyArraySpan, "s.Start := 3;",
                                    kPositionalAssignNeedles));
}

// stdlib §4.15 + §9.1 / §9.4: the same rule on
// `ReadOnlyArraySpan<T>.Source`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           readonly_array_span_source_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyArraySpan, "s.Source := a;",
                                    kPositionalAssignNeedles));
}

// stdlib §3.3 + §9.1 / §9.4: the same rule on `ReadOnlyStringSpan.Start`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           readonly_string_span_start_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyStringSpan, "s.Start := 3;",
                                    kPositionalAssignNeedles));
}

// stdlib §3.3 + §9.1 / §9.4: the same rule on `ReadOnlyStringSpan.Source`.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           readonly_string_span_source_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyStringSpan, "s.Source := \"xyz\";",
                                    kPositionalAssignNeedles));
}

// §6.6: the compound family (`x op= e` is `x := x op e`) reaches the same
// write-target check and takes the same rejection.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           span_start_compound_assignment_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kSpan, "s.Start += 1;", kPositionalAssignNeedles));
}

// §17.6: "Read-only locations cannot be incremented."  The increment spelling
// of the same write reaches the same check (the `incOp` argument of the
// shared check) and is rejected with the increment wording.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           span_start_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kSpan, "s.Start++;", kPositionalIncrementNeedles));
}

// §2.3 / §2.7 rule 1 + §9.1 / §9.4: a USER record that shadows the stdlib's
// `Span<T>` and declares a WRITABLE `Start` keeps its own member — the
// always-available names are shadowable, so the user's declaration wins the
// name and its own members answer.  This row is a boundary control: it is red
// under the plausible wrong fix that keys on the head name without the
// `isUserDeclaredTypeSym` discriminator.
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           user_writable_span_start_stays_admitted_spec_2_3) {
    auto r = runAot(kUserSpanClass);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// §2.3 / §2.7 rule 1 + §9.1 / §9.4: a USER record that shadows the stdlib's
// `Span<T>` with a POSITIONAL field keeps the EXISTING user-record
// diagnostic, and the program is rejected with EXACTLY ONE diagnostic.  This
// row is a boundary control: it is red under the plausible wrong fix that
// reports the same store TWICE (the user-record rule and the span-family
// rule).
BEZEL_TEST(builtin_readonly_span_positional_field_reject_9392,
           user_span_record_start_write_reports_one_diagnostic_spec_2_3) {
    auto r = runAot(with(kUserSpanPositionalRecord, "s.Start := 3;"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "auto-generated property"), 1);
}
