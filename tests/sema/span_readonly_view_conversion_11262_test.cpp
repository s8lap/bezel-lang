// fix #11262 (stdlib §4.14 / §4.15, v0.370): a SPAN VIEW does not
// implicitly convert to another span view.
//
// THE TEXT (stdlib §4.14, v0.370, verbatim):
//
//   "`AsReadOnly()` returns a `ReadOnlySpan<T>` viewing the same buffer
//   range. Bezel has no implicit record-to-record conversions, so passing a
//   `Span<T>` where a `ReadOnlySpan<T>` is expected requires the explicit
//   call."
//
// stdlib §4.15 carries the same rule for the array-backed family: "Callers
// construct a `ReadOnlyArraySpan<T>` from the source array directly (via
// `Array<T>.AsReadOnlySpan()`) or by calling `.AsReadOnly()` on an
// `ArraySpan<T>`."
//
// Spec §5.1's implicit-conversion table lists no record-to-record row, and a
// span view is a RECORD (stdlib §3.3 / §4.14 / §4.15) — so the conversion
// is refused, and `.AsReadOnly()` is the library's own remedy.
//
// THE DEFECT. `ExprTC::checkAssignable` (src/sema/ExprTypecheck.cpp) — the
// house §5.1 check every conversion site asks — carried an explicit escape
// hatch ("A span view passes to the other span views today") that suppressed
// its own refusal for every pair of span views. Every conversion site
// inherited it: an argument, an initializer, an assignment, a return, an
// operator operand, a record field, a collection-literal element, a generic
// method's argument and a `??` right operand.
//
// ORACLE. Each row compiles a program that must be REJECTED at compile time
// (a real rejection with a real source location, not a crash / timeout /
// sanitizer report) and pins the diagnostic's own words: the two types and,
// for the writable-span case, the `.AsReadOnly()` remedy.
//
// The ADMITTING twins (the same shapes with `.AsReadOnly()`, and the
// same-type shapes) are in the lane's `corpus-candidates/` directory, not
// here: a program that is green on the base arm as well as on the fix arm
// pins nothing as a gtest row.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A program that must be REJECTED at compile time, with the diagnostic
// carrying `needle`. `failedAtCompileTimeWithRealLocation` is the STRONG
// claim (a real rejection with a real location, never a crash / signal /
// timeout / sanitizer report).
void expectRejectedWith(const std::string& src, const char* needle) {
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
}

const char* kNoRecordToRecord =
    "Bezel has no implicit record-to-record conversions";
const char* kAsReadOnlyRemedy = "call `.AsReadOnly()` on the writable span";
const char* kDifferentStorage =
    "the two spans view different storage and no member converts one to the "
    "other";

// `decls` are the class's own members (declared BEFORE `Main`); `body` is
// `Main`'s body.
std::string program(const std::string& decls, const std::string& body) {
    return "module M; public class Program " + decls +
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// A read-only-span parameter, to pass a writable span to.
const char* kLenMethod =
    "  static method Len(s: ReadOnlySpan<int>): int => s.Length; "
    "  static method LenRO(s: ReadOnlyArraySpan<int>): int => s.Length; ";

}  // namespace

// ---------------------------------------------------------------------------
// The writable span and its read-only twin — stdlib §4.14 / §4.15.
// ---------------------------------------------------------------------------

// §4.14: a `Span<int>` at a `ReadOnlySpan<int>` PARAMETER is an error; the
// remedy is `.AsReadOnly()`.
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_argument_rejected_spec_4_14_issue_11262) {
    expectRejectedWith(
        program(kLenMethod,
                "    using var b := new OwningBuffer<int>(3); "
                "    var s: Span<int> := b.AsSpan(); "
                "    Console.WriteLine(Len(s)); "),
        "has type `Span<int>`, which does not implicitly convert to "
        "`ReadOnlySpan<int>`");
}

// §4.14: the same pair at an INITIALIZER.
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_initializer_rejected_spec_4_14_issue_11262) {
    expectRejectedWith(
        program("", "    using var b := new OwningBuffer<int>(3); "
                "    var s: ReadOnlySpan<int> := b.AsSpan(); "),
        "has type `Span<int>`, which does not implicitly convert to "
        "`ReadOnlySpan<int>`");
}

// §4.14: the same pair at an ASSIGNMENT (`:=`).
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_assignment_rejected_spec_4_14_issue_11262) {
    expectRejectedWith(
        program("", "    using var b := new OwningBuffer<int>(3); "
                "    var s: ReadOnlySpan<int> := b.AsReadOnlySpan(); "
                "    s := b.AsSpan(); "),
        "the assigned value has type `Span<int>`, which does not implicitly "
        "convert to `ReadOnlySpan<int>`");
}

// §4.14: the same pair at a RETURN.
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_return_rejected_spec_4_14_issue_11262) {
    expectRejectedWith(
        "module M; public class Holder "
        "  public owned B: OwningBuffer<int>; "
        "  public constructor() B := new OwningBuffer<int>(3); end constructor; "
        "  public method Get(): ReadOnlySpan<int> => B.AsSpan(); "
        "end Holder; "
        "public class Program "
        "  public static method Main(): int "
        "    using var h := new Holder(); "
        "    Console.WriteLine(h.Get().Length); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "does not implicitly convert to `ReadOnlySpan<int>`");
}

// §4.14: the same pair at an OPERATOR OPERAND (§25.2: an operator's
// parameter is matched against its operand "by the ordinary argument rules").
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_operator_operand_rejected_spec_4_14_issue_11262) {
    auto r = runAot(
        "module M; "
        "record V(X: int) "
        "  public static method operator +(v: V, p: ReadOnlySpan<int>): V => "
        "    new V(v.X + p.Length); "
        "end V; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<int>(3); "
        "    var v := new V(1); "
        "    v := v + b.AsSpan(); "
        "    Console.WriteLine(v.X); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "operator `+` is not defined for type `V`"));
}

// §4.14: the same pair at a RECORD FIELD (the positional constructor's
// argument).
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_record_field_rejected_spec_4_14_issue_11262) {
    expectRejectedWith(
        "module M; "
        "public record R(S: ReadOnlySpan<int>) "
        "end R; "
        "public class Program "
        "  public static method Main(): int "
        "    using var b := new OwningBuffer<int>(3); "
        "    var r := new R(b.AsSpan()); "
        "    Console.WriteLine(r.S.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "has type `Span<int>`, which does not implicitly convert to "
        "`ReadOnlySpan<int>`");
}

// §4.14: the same pair at a COLLECTION-LITERAL ELEMENT (§15.4).
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_literal_element_rejected_spec_4_14_issue_11262) {
    expectRejectedWith(
        program("", "    using var b := new OwningBuffer<int>(3); "
                "    var xs: Array<ReadOnlySpan<int>> := [b.AsSpan()]; "),
        "the collection-literal element has type `Span<int>`, which does not "
        "implicitly convert to `ReadOnlySpan<int>`");
}

// §4.14: the same pair at a GENERIC METHOD'S ARGUMENT (§14.5).
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_generic_argument_rejected_spec_4_14_issue_11262) {
    expectRejectedWith(
        program("  static method Id<T>(x: T): T => x; ",
                "    using var b := new OwningBuffer<int>(3); "
                "    var s: ReadOnlySpan<int> := "
                "      Id<ReadOnlySpan<int>>(b.AsSpan()); "),
        "has type `Span<int>`, which does not implicitly convert to "
        "`ReadOnlySpan<int>`");
}

// §7.7: the same pair at a `??` RIGHT OPERAND.
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonly_span_coalesce_operand_rejected_spec_7_7_issue_11262) {
    expectRejectedWith(
        program("", "    using var b := new OwningBuffer<int>(3); "
                "    var s: ReadOnlySpan<int>? := null; "
                "    var v: ReadOnlySpan<int> := s ?? b.AsSpan(); "),
        "the right operand of `??` has type `Span<int>`, which does not "
        "implicitly convert to `ReadOnlySpan<int>?`");
}

// §5.1 + §7.1: the same pair at a NULLABLE TARGET — the nullable lift does
// not rescue a conversion §5.1 does not admit.
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_nullable_readonly_span_rejected_spec_5_1_issue_11262) {
    expectRejectedWith(
        program("", "    using var b := new OwningBuffer<int>(3); "
                "    var s: ReadOnlySpan<int>? := b.AsSpan(); "),
        "has type `Span<int>`, which does not implicitly convert to "
        "`ReadOnlySpan<int>?`");
}

// ---------------------------------------------------------------------------
// The array-backed family — stdlib §4.15.
// ---------------------------------------------------------------------------

// §4.15: an `ArraySpan<int>` at a `ReadOnlyArraySpan<int>` position is an
// error; the remedy is `.AsReadOnly()`.
BEZEL_TEST(span_readonly_view_conversion_11262,
           arrayspan_into_readonlyarrayspan_rejected_spec_4_15_issue_11262) {
    expectRejectedWith(
        program(kLenMethod,
                "    var a: Array<int> := [1, 2, 3]; "
                "    var s: ReadOnlyArraySpan<int> := a.AsSpan(); "),
        "has type `ArraySpan<int>`, which does not implicitly convert to "
        "`ReadOnlyArraySpan<int>`");
}

// ---------------------------------------------------------------------------
// The array/buffer MIX — the two families view DIFFERENT storage.
// ---------------------------------------------------------------------------

// stdlib §4.14 / §4.15: a `ReadOnlyArraySpan<int>` (over an `Array<T>`) at
// a `ReadOnlySpan<int>` (over an `OwningBuffer<T>`) position is an error,
// and NO member converts one to the other — so the message names the two
// types rather than offering `.AsReadOnly()`.
BEZEL_TEST(span_readonly_view_conversion_11262,
           readonlyarrayspan_into_readonlyspan_rejected_spec_4_15_issue_11262) {
    expectRejectedWith(
        program(kLenMethod,
                "    var a: Array<int> := [1, 2, 3]; "
                "    var s: ReadOnlySpan<int> := a.AsReadOnlySpan(); "),
        "has type `ReadOnlyArraySpan<int>`, which does not implicitly convert "
        "to `ReadOnlySpan<int>`");
}

// stdlib §4.15: the same mix at a PARAMETER.
BEZEL_TEST(span_readonly_view_conversion_11262,
           readonlyarrayspan_into_readonlyspan_argument_rejected_spec_4_15_issue_11262) {
    expectRejectedWith(
        program(kLenMethod,
                "    var a: Array<int> := [1, 2, 3]; "
                "    Console.WriteLine(Len(a.AsReadOnlySpan())); "),
        "has type `ReadOnlyArraySpan<int>`, which does not implicitly convert "
        "to `ReadOnlySpan<int>`");
}

// stdlib §4.14 / §4.15: a `Span<int>` (over an `OwningBuffer<T>`) at a
// `ReadOnlyArraySpan<int>` (over an `Array<T>`) position is an error — the
// two families view different storage.
BEZEL_TEST(span_readonly_view_conversion_11262,
           span_into_readonlyarrayspan_rejected_spec_4_15_issue_11262) {
    expectRejectedWith(
        program(kLenMethod,
                "    using var b := new OwningBuffer<int>(3); "
                "    Console.WriteLine(LenRO(b.AsSpan())); "),
        "has type `Span<int>`, which does not implicitly convert to "
        "`ReadOnlyArraySpan<int>`");
}

// stdlib §3.3 / §4.14: a `ReadOnlyStringSpan` (over a `string`) at a
// `ReadOnlySpan<char>` (over an `OwningBuffer<char>`) position is an error.
BEZEL_TEST(span_readonly_view_conversion_11262,
           readonlystringspan_into_readonlyspan_rejected_spec_3_3_issue_11262) {
    expectRejectedWith(
        "module M; public class Program "
        "  static method Len(s: ReadOnlySpan<char>): int => s.Length; "
        "  public static method Main(): int "
        "    var str := \"abc\"; "
        "    var rs := str.AsSpan(); "
        "    Console.WriteLine(Len(rs)); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "has type `ReadOnlyStringSpan`, which does not implicitly convert to "
        "`ReadOnlySpan<char>`");
}

// ---------------------------------------------------------------------------
// The diagnostic's own words.
// ---------------------------------------------------------------------------

// The refusal says WHY (stdlib §4.14: no implicit record-to-record
// conversions) and offers the remedy (`.AsReadOnly()`).
BEZEL_TEST(span_readonly_view_conversion_11262,
           refusal_names_the_rule_and_the_remedy_spec_4_14_issue_11262) {
    auto r = runAot(
        program(kLenMethod,
                "    using var b := new OwningBuffer<int>(3); "
                "    Console.WriteLine(Len(b.AsSpan())); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoRecordToRecord));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kAsReadOnlyRemedy));
}

// The array/buffer mix names the two types and says no member converts them
// (there is no `.AsReadOnly()` between the families).
BEZEL_TEST(span_readonly_view_conversion_11262,
           refusal_names_the_two_types_for_the_mix_spec_4_15_issue_11262) {
    auto r = runAot(
        program(kLenMethod,
                "    var a: Array<int> := [1, 2, 3]; "
                "    Console.WriteLine(Len(a.AsReadOnlySpan())); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoRecordToRecord));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kDifferentStorage));
}
