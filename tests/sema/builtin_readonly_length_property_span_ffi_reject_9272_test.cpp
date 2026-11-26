// Regression tests for issue #9272 — an assignment to the READ-ONLY `Length`
// of a compiler-INTRINSIC span record (`Span<T>` / `ReadOnlySpan<T>` /
// `ArraySpan<T>` / `ReadOnlyArraySpan<T>` / `ReadOnlyStringSpan`) or of an
// FFI-boundary head (`CString` / `WString` / `RawBytes`) COMPILED with only an
// `internal:` warning, and the store was silently dropped.
//
// TWO RULES, TWO DIAGNOSTICS.
//
// (1) stdlib §4.14 (v0.360) declares `public record Span<T>(Buffer:
// OwningBuffer<T>, Start: int, Length: int)` and `public record
// ReadOnlySpan<T>(Buffer: OwningBuffer<T>, Start: int, Length: int)`; §4.15
// (v0.360) declares `public record ArraySpan<T>(Source: Array<T>, Start: int,
// Length: int)` and `public record ReadOnlyArraySpan<T>(Source: Array<T>,
// Start: int, Length: int)`; §3.3 (v0.360) declares `public record
// ReadOnlyStringSpan(Source: string, Start: int, Length: int)`. `Length` is a
// POSITIONAL FIELD, so its auto-generated property is read-only: language spec
// §9.4 (v0.360) says "Properties auto-generated from positional fields are
// read-only", §9.1 (v0.360) says "Public read-only properties, one per
// positional field, with the same names". A USER record's positional field is
// ALREADY refused, with the diagnostic
//
//     cannot assign to the auto-generated property `Length` of a positional
//     record — a record's positional-field properties are read-only
//     (§9.1 / §9.4); use a `with` expression to produce a new value (§9.5)
//
// (fix #2309). The compiler-INTRINSIC span records did not get that refusal:
// their `Length` resolves to no `PropertySymbol` and no `FieldSymbol`, so
// every rule keyed on a symbol was skipped.
//
// (2) stdlib §10.1 (v0.360) declares `public readonly property Length: int;`
// on `CString`; §10.2 (v0.360) on `WString`; §10.3 (v0.360) on `RawBytes`.
// Language spec §23.3 (v0.360) makes a property with no setter read-only
// ("A read-only property in block form omits `set`"), §23.1 (v0.360) admits a
// `readonly` auto-property's assignment only in a field initializer or a
// constructor of the declaring type (which none of these runtime-provided
// types has), and §17.6 (v0.360) adds "Read-only locations cannot be
// incremented." So these three take the compiler's ORDINARY read-only-property
// diagnostic — byte-identical to #9250's:
//
//     cannot assign to read-only property `Length` — it has no setter (§23.3)
//     cannot increment/decrement read-only property `Length` — it has no
//     setter (§17.6 / §23.3)
//
// MEASURED on the base r30-c1 (`bc729a887`), on the issue's own programs
// (`bezelc -c`):
//
//     var s := b.AsSpan();
//     s.Length := 3;
//       -> COMPILED (exit 0) with exactly one diagnostic:
//          "internal: assignment target lvalue address failed to resolve
//           (store dropped — target retains its previous value) — #4045"
//
// i.e. a SILENT ACCEPTANCE: the store was DROPPED and the program ran. The
// same held for `c.Length := 3;` (a `CString`), `w.Length := 3;` (a `WString`)
// and `r.Length := 3;` (a `RawBytes`). The INCREMENT spelling
// (`s.Length++`) produced NO diagnostic at all.
//
// THE FIX. The same function, `ExprTC::checkPropertyWriteTarget`, now runs
// the SAME check on these heads: the span family's `Length` takes §9.1 / §9.4's
// positional-record diagnostic and the FFI trio's takes §23.3's
// read-only-property one.
//
// Every rejection below asserts on diagnostic TEXT, never on the coarse "did
// not run" signal: runAot's WIFSIGNALED branch synthesizes an Error for a
// runtime SIGSEGV too, so a bare `!ran` cannot tell a genuine rejection from
// a crash. Each row therefore pairs `failedAtCompileTimeWithRealLocation`
// (the house discriminator for "the driver rejected the program at compile
// time, with a real source location, and not a crash / timeout / signal") with
// an assertion on the SPECIFIC diagnostic, and that the diagnostic is an ERROR
// (not the `internal:` #4045 warning the base produced).
//
// Spec: stdlib §3.3 / §4.14 / §4.15 (the span records' positional fields),
// stdlib §10.1 / §10.2 / §10.3 (the FFI heads' `Length` declarations), language
// spec §9.1 / §9.4 (a positional record's generated property is read-only),
// §23.3 (the read-only-property rule), §23.1 (a `readonly` auto-property's
// assignable context), §17.6 ("Read-only locations cannot be incremented"),
// §6.6 (the compound-assignment family), §2.3 / §2.7 rule 1 (the shadowing of
// an always-available name). Spec revision v0.360.
//
// Model: none — the spec decides the case (stdlib §3.3 / §4.14 / §4.15 / §10.1
// / §10.2 / §10.3 + §9.1 / §9.4 / §23.3).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// stdlib §4.14's `Span<T>` — the issue's own program.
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

// stdlib §10.1's `CString` — the issue's own program.
const char* kCString =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var c := new CString(\"hi\");\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same head through its FACTORY shape (`CString.From(s)`).
const char* kCStringFrom =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var c := CString.From(\"hi\");\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §10.2's `WString` — the issue's own program.
const char* kWString =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var w := new WString(\"hi\");\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §10.3's `RawBytes` — the issue's own program.
const char* kRawBytes =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var r := new RawBytes(4);\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A USER record that shadows the stdlib's `Span<T>` (§2.3). Its
// positional-field property is refused by the EXISTING user-record rule, so
// the program is rejected on the base too — but with EXACTLY ONE diagnostic.
const char* kUserSpanRecord =
    "module P; import System;\n"
    "public record Span<T>(Start: int, Length: int);\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var s := new Span<int>(0, 3);\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A USER class that shadows the stdlib's `CString` (§2.3) and declares a
// WRITABLE `Length`.
const char* kUserCStringClass =
    "module P; import System;\n"
    "public class CString\n"
    "  private _n: int := 0;\n"
    "  public property Length: int\n"
    "    get => _n;\n"
    "    set => _n := value;\n"
    "  end Length;\n"
    "end CString;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var c := new CString();\n"
    "    c.Length := 5;\n"
    "    c.Length++;\n"
    "    Console.WriteLine(c.Length);\n"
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

// The needles of the ASSIGNMENT spelling of the SPAN rejection (§9.1 / §9.4).
const std::initializer_list<const char*> kPositionalAssignNeedles = {
    "assign to", "auto-generated property `Length`", "positional record",
    "read-only", "9.1", "9.4"};

// The needles of the INCREMENT spelling of the SPAN rejection (§17.6).
const std::initializer_list<const char*> kPositionalIncrementNeedles = {
    "increment/decrement", "auto-generated property `Length`",
    "positional record", "read-only", "9.1", "9.4", "17.6"};

// The needles of the ASSIGNMENT spelling of the FFI rejection (§23.3).
const std::initializer_list<const char*> kAssignNeedles = {
    "assign to", "read-only property `Length`", "no setter", "23.3"};

// The needles of the INCREMENT spelling of the FFI rejection (§17.6).
const std::initializer_list<const char*> kIncrementNeedles = {
    "increment/decrement", "read-only property `Length`", "no setter", "17.6",
    "23.3"};

}  // namespace

// stdlib §4.14 + §9.1 / §9.4: `Span<T>.Length` is a positional field, so its
// auto-generated property is read-only and the write is rejected with the
// positional-record diagnostic.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           span_length_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kSpan, "s.Length := 3;", kPositionalAssignNeedles));
}

// §6.6: the compound family (`x op= e` is `x := x op e`) reaches the same
// write-target check and takes the same rejection.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           span_length_compound_assignment_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kSpan, "s.Length += 1;", kPositionalAssignNeedles));
}

// §17.6: "Read-only locations cannot be incremented." The increment spelling
// of the same write reaches the same check (the `incOp` argument of the
// shared check) and is rejected with the increment wording.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           span_length_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kSpan, "s.Length++;", kPositionalIncrementNeedles));
}

// stdlib §4.14 + §9.1 / §9.4: the same rule on `ReadOnlySpan<T>`.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           readonly_span_length_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kReadOnlySpan, "s.Length := 3;",
                     kPositionalAssignNeedles));
}

// stdlib §4.15 + §9.1 / §9.4: the same rule on `ArraySpan<T>`.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           array_span_length_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kArraySpan, "s.Length := 3;", kPositionalAssignNeedles));
}

// stdlib §4.15 + §9.1 / §9.4: the same rule on `ReadOnlyArraySpan<T>`.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           readonly_array_span_length_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyArraySpan, "s.Length := 3;",
                                    kPositionalAssignNeedles));
}

// stdlib §3.3 + §9.1 / §9.4: the same rule on `ReadOnlyStringSpan`.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           readonly_string_span_length_assignment_rejected_spec_9_1_9_4) {
    BEZEL_EXPECT_TRUE(rejectedWith(kReadOnlyStringSpan, "s.Length := 3;",
                                    kPositionalAssignNeedles));
}

// stdlib §10.1 + §23.3: `CString.Length` is a `readonly` property, so the
// write is rejected with the ordinary read-only-property diagnostic.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           cstring_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kCString, "c.Length := 3;", kAssignNeedles));
}

// stdlib §10.1 + §23.3: the same head through its FACTORY shape
// (`CString.From(s)`), whose receiver carries the synthetic class symbol.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           cstring_from_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kCStringFrom, "c.Length := 3;", kAssignNeedles));
}

// §17.6: the increment spelling on a `CString`.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           cstring_length_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kCString, "c.Length++;", kIncrementNeedles));
}

// stdlib §10.2 + §23.3: `WString.Length` is a `readonly` property too.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           wstring_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kWString, "w.Length := 3;", kAssignNeedles));
}

// stdlib §10.3 + §23.3: `RawBytes.Length` is a `readonly` property too.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           rawbytes_length_assignment_rejected_spec_23_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith(kRawBytes, "r.Length := 3;", kAssignNeedles));
}

// §2.3 / §2.7 rule 1 + §9.1 / §9.4: a USER record that shadows the stdlib's
// `Span<T>` keeps its own positional-field property, and the program is
// rejected with EXACTLY ONE diagnostic — the user-record one. This row is a
// boundary control: it is red under the plausible wrong fix that keys on the
// head NAME without the `isUserDeclaredTypeSym` discriminator, because that
// fix would report the same store TWICE (the user-record rule and the
// span-family rule).
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           user_span_record_length_write_reports_one_diagnostic_spec_2_3) {
    auto r = runAot(with(kUserSpanRecord, "s.Length := 3;"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "auto-generated property"), 1);
}

// §2.3 / §2.7 rule 1 + §23.3: a USER class that shadows the stdlib's
// `CString` keeps its own WRITABLE `Length` — the always-available names are
// shadowable, so the user's declaration wins the name and its own members
// answer. This row is a boundary control: it is red under the plausible wrong
// fix that keys on the head name without the `isUserDeclaredTypeSym`
// discriminator.
BEZEL_TEST(builtin_readonly_length_property_span_ffi_9272,
           user_writable_cstring_length_stays_admitted_spec_2_3) {
    auto r = runAot(kUserCStringClass);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("6\n"));
}
