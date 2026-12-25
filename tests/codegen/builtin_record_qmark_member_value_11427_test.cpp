// Issue #11427 (§7.5, stdlib §2.5, v0.377) -- the `?.` MEMBER READ of a
// BUILT-IN RECORD's COMPONENT over a receiver that is NOT nullable: the
// read answers the DEFAULT value instead of the component's value.
//
// --- THE NORMATIVE SENTENCES (CHECKED in docs/, v0.377) --------------------
//
// spec §7.5 *Null-conditional access (`?.`)*:
//   "`x?.M` returns null if `x` is null; otherwise it performs the access.
//   The result type is always nullable"
//
//   (§7.5 has NO numbered rules -- it is two sentences, and the two quoted
//   above are the whole of it.)
//
// stdlib §2.5 *`DateTime`, `TimeSpan`, `DateOnly`, `TimeOnly`*:
//
//   `public record DateTime: IComparable<DateTime>, IEquatable<DateTime>`
//     `public readonly property Ticks: long;`
//     `public readonly property Year: int;         // 1..9999`
//     `public readonly property Month: int;        // 1..12`
//     `public readonly property Day: int;          // 1..31`
//     `public readonly property Hour: int;         // 0..23`
//     `public readonly property Minute: int;       // 0..59`
//     `public readonly property Second: int;       // 0..59`
//     `public readonly property Millisecond: int;  // 0..999`
//     `public readonly property DayOfWeek: DayOfWeek;`
//     `public readonly property DayOfYear: int;`
//     `public readonly property Kind: DateTimeKind;`
//     `public readonly property Date: DateOnly;        // the date components`
//     `public readonly property TimeOfDay: TimeOnly;   // the time-of-day components`
//
//   `public record TimeSpan: ...`
//     `public readonly property Ticks: long;`
//     `public readonly property Days: int;`
//     ... `public readonly property TotalDays: double;`
//
//   `public record DateOnly: ...`
//     `public readonly property Year: int;`
//     `public readonly property Month: int;`
//     `public readonly property Day: int;`
//
//   `public record TimeOnly: ...`
//     `public readonly property Hour: int;`
//     `public readonly property Minute: int;`
//     `public readonly property Second: int;`
//     `public readonly property Millisecond: int;`
//
// --- THE DEFECT ------------------------------------------------------------
//
// MEASURED on the base (r49-batch49p at 73022ecbf), over a NON-NULLABLE
// `DateTime`:
//
//   Console.WriteLine(d?.Year ?? -1);
//     -> compiled with the internal #3079 warning ("the argument of this
//        `Console.WriteLine` failed to lower to a value, so the whole
//        statement emits nothing -- not even the line terminator") and
//        printed NOTHING.
//
//   var y: int? := d?.Year;
//     -> compiled with the internal #2434 warning ("lowerLocalDecl's
//        initializer expression failed to lower to a value for this local's
//        slot (degraded to a zero-initialized value)") and read the DEFAULT
//        `-1`.
//
//   var s: string := d?.Year;
//     -> COMPILED: the `?.` node carried NO TYPE at all, so an untyped
//        expression satisfied a `string` slot.
//
// THE CAUSE: sema's `resolveNullCondMember` gated EVERY time-value-record
// `?.` arm on a NULLABLE receiver, so a `?.` over a receiver that is NOT
// nullable found no arm and the node stayed UNTYPED.  An UNTYPED expression
// is a SILENT ACCEPT (the permissive-acceptance backstop dropped the whole
// enclosing statement), so the access lowered to NOTHING.
//
// The TIME-VALUE records have no entry in the compiler's built-in-record
// COMPONENT table -- the #11369 commit's own handback says so: "The
// TIME-VALUE records (`DateTime`, `TimeSpan`, `DateOnly`, `TimeOnly`) have
// no entry in the component table, so their components are still untyped
// over a non-nullable receiver (`d?.Year` still reads the DEFAULT)" -- so
// the #11369 arm could not reach them.
//
// THE FIX: the `?.` node is typed from the `.` spelling's OWN answer (the
// `.` TWIN), and the access is lowered through the `.` spelling's OWN
// lowering, so the two spellings of ONE member cannot disagree.
//
// --- THE ORACLE ------------------------------------------------------------
//
// `runAot` -- the strict AOT oracle (fork-isolated `Driver::compileFile` +
// clang link + native exec).  Every value row asserts the EXACT stdout: a
// silently wrong value (the #2434 / #3079 degraded-slot shape) exits 0, so
// "it ran" is not an oracle.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

std::string prog(const std::string& body) {
    return "module M; import System; "
           "public class Program "
           "public static method Main(): int " +
           body + " return 0; end Main; end Program;";
}

}  // namespace

// =====================================================================
// FIX ROW 1 -- §7.5: "`x?.M` returns null if `x` is null; otherwise it
// performs the access. The result type is always nullable".  A receiver
// that is NOT nullable is never null, so the access OCCURS and the
// result is the component's value -- lifted to nullable, as §7.5
// requires.
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "2024".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           datetime_year_read_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "var y: int? := d?.Year; "
        "Console.WriteLine(y ?? -1); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024\n"));
}

// =====================================================================
// FIX ROW 2 -- the whole `int`-typed COMPONENT family of stdlib §2.5's
// `DateTime` (`Month` / `Day` / `Hour` / `Minute` / `Second` /
// `Millisecond` / `DayOfYear`).
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "5 6 0 0 0 0 127".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           datetime_component_reads_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "var a: int? := d?.Month; var b: int? := d?.Day; "
        "var c: int? := d?.Hour; var e: int? := d?.Minute; "
        "var f: int? := d?.Second; var g: int? := d?.Millisecond; "
        "var h: int? := d?.DayOfYear; "
        "Console.WriteLine((a ?? -1).ToString() + \" \" + (b ?? -1).ToString() "
        "+ \" \" + (c ?? -1).ToString() + \" \" + (e ?? -1).ToString() + \" \" "
        "+ (f ?? -1).ToString() + \" \" + (g ?? -1).ToString() + \" \" "
        "+ (h ?? -1).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5 6 0 0 0 0 127\n"));
}

// =====================================================================
// FIX ROW 3 -- the `long`-typed `Ticks` (stdlib §2.5).
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "638505504000000000".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           datetime_ticks_read_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "var t: long? := d?.Ticks; "
        "Console.WriteLine((t ?? -1L).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("638505504000000000\n"));
}

// =====================================================================
// FIX ROW 4 -- the ENUM-typed components (`DayOfWeek` / `Kind`,
// stdlib §2.5's `public enum DayOfWeek: byte` / `DateTimeKind: byte`).
// The `?.` result is the enum lifted to nullable, so the read is a
// `byte`-backed carrier.
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "System.DayOfWeek System.DateTimeKind".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           datetime_enum_component_reads_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "Console.WriteLine((d?.DayOfWeek.ToString() ?? \"none\") + \" \" "
        "+ (d?.Kind.ToString() ?? \"none\")); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText,
                     std::string("System.DayOfWeek System.DateTimeKind\n"));
}

// =====================================================================
// FIX ROW 5 -- stdlib §2.5's `Date: DateOnly` / `TimeOfDay: TimeOnly`:
// the two components whose DECLARED type is another built-in record.
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "2024 0".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           datetime_record_component_reads_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "var dd: DateOnly? := d?.Date; var tt: TimeOnly? := d?.TimeOfDay; "
        "Console.WriteLine((dd?.Year ?? -1).ToString() + \" \" "
        "+ (tt?.Hour ?? -1).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024 0\n"));
}

// =====================================================================
// FIX ROW 6 -- stdlib §2.5's `TimeSpan` components, over a NON-NULLABLE
// receiver (`Ticks` / `Days` / `Hours` / `TotalDays`).
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "36600000000 0 1 0.04236111111111111".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           timespan_component_reads_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var t := TimeSpan.FromTicks(36600000000L); "
        "var a: long? := t?.Ticks; var b: int? := t?.Days; "
        "var c: int? := t?.Hours; var e: double? := t?.TotalDays; "
        "Console.WriteLine((a ?? -1L).ToString() + \" \" + (b ?? -1).ToString() "
        "+ \" \" + (c ?? -1).ToString() + \" \" + (e ?? -1.0).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText,
                     std::string("36600000000 0 1 0.04236111111111111\n"));
}

// =====================================================================
// FIX ROW 7 -- stdlib §2.5's `DateOnly` / `TimeOnly` components, over a
// NON-NULLABLE receiver.
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "2024 5 6 1 2 3 4".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           dateonly_and_timeonly_reads_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var o := new DateOnly(2024, 5, 6); "
        "var u := new TimeOnly(1, 2, 3, 4); "
        "var a: int? := o?.Year; var b: int? := o?.Month; var c: int? := o?.Day; "
        "var e: int? := u?.Hour; var f: int? := u?.Minute; "
        "var g: int? := u?.Second; var h: int? := u?.Millisecond; "
        "Console.WriteLine((a ?? -1).ToString() + \" \" + (b ?? -1).ToString() "
        "+ \" \" + (c ?? -1).ToString() + \" \" + (e ?? -1).ToString() + \" \" "
        "+ (f ?? -1).ToString() + \" \" + (g ?? -1).ToString() + \" \" "
        "+ (h ?? -1).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024 5 6 1 2 3 4\n"));
}

// =====================================================================
// FIX ROW 8 -- §7.5's CHAIN: "a suffix to the right of a `?.` is typed
// at the value it meets on the path where it runs -- the preceding
// segment's own declared type".  `d?.Date.Year` over a NON-NULLABLE
// receiver: the segment `d?.Date` is a `DateOnly` on the path where the
// chain runs, so `.Year` reads the `DateOnly`'s year.
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "2024".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_qmark_chain_continuation_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "Console.WriteLine((d?.Date.Year ?? -1).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024\n"));
}

// =====================================================================
// FIX ROW 9 -- §7.7's `??` after the `?.` read: the left operand is
// `int?`, so the `??` yields the component's value.
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "2024".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_qmark_result_through_a_coalesce_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "Console.WriteLine((d?.Year ?? -1).ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024\n"));
}

// =====================================================================
// FIX ROW 10 -- the read inside a LAMBDA body (the closure captures the
// `DateTime`).
//
// Pre-fix: the #3079 warning and NOTHING printed.
// Post-fix: "2024".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_qmark_read_in_a_lambda_body) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "var f: () -> int := lambda() => (d?.Year ?? -1); "
        "Console.WriteLine(f().ToString()); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024\n"));
}

// =====================================================================
// FIX ROW 11 -- the read inside an ASYNC method's body.
//
// Pre-fix: the #2434 warning and the DEFAULT.
// Post-fix: "2024".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_qmark_read_in_an_async_method_body) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "public static async method Main(): Task<int> "
        "  var d := new DateTime(2024, 5, 6); "
        "  var y: int? := d?.Year; "
        "  Console.WriteLine((y ?? -1).ToString()); "
        "  return y ?? -1; "
        "end Main; end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024\n"));
}

// =====================================================================
// FIX ROW 12 -- the read inside a GENERIC method's body (§14.1: the body
// is lowered once, with the type parameter unbound).
//
// Pre-fix: the #2434 warning and the DEFAULT.
// Post-fix: "2024".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_qmark_read_in_a_generic_method_body) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "public static method Gen<T>(v: T): T "
        "  var d := new DateTime(2024, 5, 6); "
        "  var y: int? := d?.Year; "
        "  Console.WriteLine((y ?? -1).ToString()); "
        "  return v; "
        "end Gen; "
        "public static method Main(): int "
        "  _ := Gen(1); "
        "  return 0; "
        "end Main; end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024\n"));
}

// =====================================================================
// FIX ROW 13 -- the read over a NULLABLE receiver: the `?.` answers the
// component's value when the receiver is PRESENT.  This shape is GREEN
// ON THE BASE (the #7778 arm), so it is a CONTROL: the fix must not
// change it.
//
// Pre-fix: "2024".
// Post-fix: "2024".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_nullable_receiver_still_reads_the_component_value) {
    auto r = runAot(prog(
        "var d: DateTime? := new DateTime(2024, 5, 6); "
        "var y: int? := d?.Year; "
        "Console.WriteLine(y ?? -1); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2024\n"));
}

// =====================================================================
// FIX ROW 14 -- §7.5's "The result type is always nullable" at a
// NON-NULLABLE parameter: the `?.` result is `int?`, so it is not
// implicitly convertible to the `Console.WriteLine` parameter (§7) -- the
// same refusal the NULLABLE receiver's twin already drew, and the same one
// a USER record's `?.` read draws.
//
// Pre-fix: COMPILED (the `?.` node was untyped, so the argument satisfied
// any target type) and the statement emitted NOTHING.
// Post-fix: refused, with §7's diagnostic.
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_qmark_result_is_refused_at_a_nonnullable_parameter) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "Console.WriteLine(d?.Year); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "is nullable but the target type is non-nullable"));
}

// =====================================================================
// FIX ROW 15 -- the SILENT-ACCEPT row: an UNTYPED `?.` node satisfies ANY
// target type, so an `int?` landed in a `string` slot.  With the node
// typed, §7 refuses the assignment.
//
// Pre-fix: COMPILED (and the `string` slot held the `int?`'s bits).
// Post-fix: refused, with §7's diagnostic.
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_value_11427,
           the_qmark_result_is_not_accepted_at_a_string_slot) {
    auto r = runAot(prog(
        "var d := new DateTime(2024, 5, 6); "
        "var s: string := d?.Year; "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "is nullable but the target type is non-nullable"));
}
