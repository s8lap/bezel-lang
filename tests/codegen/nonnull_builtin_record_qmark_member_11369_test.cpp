// Issue #11369 (§7.5, v0.377) -- the `?.` MEMBER READ over a BUILT-IN RECORD
// whose receiver is NOT nullable.
//
// --- THE NORMATIVE SENTENCES (CHECKED in docs/, v0.377) --------------------
//
// spec §7.5 *Null-conditional access (`?.`)*:
//   "`x?.M` returns null if `x` is null; otherwise it performs the access. The
//   result type is always nullable"
//   (§7.5 has NO numbered rules: it is TWO sentences, and the two quoted
//   above are the whole of it. The round-1 version of this file cited a
//   "rule 2" of §7.5 that does not exist -- a label, not a sentence of the
//   specification -- and this file cites none.)
//
// the built-in records' DECLARED COMPONENTS -- the compiler's component table
//   mirrors these declarations:
//   stdlib §4.8   `public record DictionaryEntry<K, V>(Key: K, Value: V);`
//   spec §31.4    `public record ExceptionInfo(TypeName: string, Message: string,
//                 StackTrace: string);`
//   stdlib §2.15  `public record JsonOptions(Indented: bool, IndentWidth: int,
//                 AllowTrailingCommas: bool, IgnoreUnknownFields: bool,
//                 MaxDepth: int);`
//   spec §16.3 / stdlib §9.8  `public record Range<T>` with
//                 `Start: T?`, `End: T?`, `Step: long`, ...
//
// --- THE DEFECT ------------------------------------------------------------
//
// MEASURED on the base (r30-c1 8688efc4b), for a NON-NULLABLE `JsonOptions`:
//
//   Console.WriteLine(o?.MaxDepth);
//     -> compiled with the internal #3079 warning ("the argument of this
//        `Console.WriteLine` failed to lower to a value, so the whole
//        statement emits nothing") and printed NOTHING -- the line was gone
//        entirely, not even an empty line.
//
//   var x: int? := o?.MaxDepth;
//     -> compiled with the internal #2434 warning ("lowerLocalDecl's
//        initializer expression failed to lower to a value for this local's
//        slot (degraded to a zero-initialized value)") and read the DEFAULT
//        `-1` where §7.5 requires the component's value.
//
//   var x: string := o?.MaxDepth;
//     -> COMPILED: the `?.` node carried no type at all, so an untyped
//        expression satisfied a `string` slot.
//
// THE CAUSE: every built-in-record `?.` arm in `resolveNullCondMember` was
// gated on the receiver being NULLABLE, so a `?.` over a receiver that is
// NOT nullable found no arm at all and the node stayed UNTYPED.  An UNTYPED
// expression is a SILENT ACCEPT: the permissive-acceptance backstop dropped
// the whole enclosing statement.
//
// The `?.` over a USER record, a class or a `string` was already typed (and
// is refused at a non-nullable parameter, §7) -- the built-in record was the
// odd one out.
//
// NOT A ROW HERE: the `ExceptionInfo` shape (`a?.TypeName` over a
// non-nullable `ExceptionInfo`) is GREEN ON THE BASE -- the exception
// closed-surface arm (#9942, spec §31.4) already types it, nullability
// aside -- so it is a control, not a regression row: it lives in the lane's
// `corpus-candidates/` directory under `s9_5_9987.bzl`.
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
    return "module M; import System; import System.Serialization; "
           "class P public static method Main() " +
           body + " end Main; end P;";
}

}  // namespace

// =====================================================================
// FIX ROW 1 -- §7.5: "`x?.M` returns null if `x` is null; otherwise it
// performs the access."  A NON-NULLABLE receiver is never null, so the
// access OCCURS and the result is the component's value -- lifted to
// nullable, as §7.5 requires ("The result type is always nullable").
//
// Pre-fix: the #2434 warning and "-1" (the DEFAULT).
// Post-fix: "64".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_11369,
           jsonoptions_component_read_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var o := new JsonOptions(false, 2, false, false, 64); "
        "var x: int? := o?.MaxDepth; "
        "Console.WriteLine(x ?? -1); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("64\n"));
}

// =====================================================================
// FIX ROW 2 -- a BOOL component (stdlib §2.15's `Indented: bool`).  The
// `?.` result is `bool?`, so the `??` default is the other bool.
//
// Pre-fix: the #2434 warning and "False" (the DEFAULT).
// Post-fix: "True".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_11369,
           jsonoptions_bool_component_read_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var o := new JsonOptions(true, 2, false, false, 64); "
        "var x: bool? := o?.Indented; "
        "Console.WriteLine(x ?? false); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 3 -- the `Range<T>` family's DECLARED properties (stdlib §9.8's
// `Start: T?`), over a NON-NULLABLE receiver.  The component's declared
// type is ALREADY nullable, so §7.5's lift is a no-op.
//
// Pre-fix: the #2434 warning and "-1" (the DEFAULT).
// Post-fix: "1".
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_11369,
           range_endpoint_read_over_a_nonnullable_receiver) {
    auto r = runAot(prog(
        "var r: Range<int> := 1..<5; "
        "var x: int? := r?.Start; "
        "Console.WriteLine(x ?? -1); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}

// =====================================================================
// FIX ROW 4 -- §7.5's "The result type is always nullable", at a
// NON-NULLABLE parameter.  The `?.` result is `int?`, so it is not
// implicitly convertible to the `Console.WriteLine` parameter (§7) -- the
// same refusal the NULLABLE receiver's twin already drew, and the same one
// a USER record's `?.` read draws.
//
// Pre-fix: COMPILED (the `?.` node was untyped, so the argument satisfied
// any target type) and the statement emitted NOTHING.
// Post-fix: refused, with §7's diagnostic.
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_11369,
           the_qmark_result_is_refused_at_a_nonnullable_parameter) {
    auto r = runAot(prog(
        "var o := new JsonOptions(false, 2, false, false, 64); "
        "Console.WriteLine(o?.MaxDepth); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "is nullable but the target type is non-nullable"));
}

// =====================================================================
// FIX ROW 5 -- the SILENT-ACCEPT row: an UNTYPED `?.` node satisfies ANY
// target type, so an `int?` landed in a `string` slot.  With the node
// typed, §7 refuses the assignment.
//
// Pre-fix: COMPILED (and the `string` slot held the `int?`'s bits).
// Post-fix: refused, with §7's diagnostic.
// =====================================================================
BEZEL_TEST(codegen_conditional_builtin_record_11369,
           the_qmark_result_is_not_accepted_at_a_string_slot) {
    auto r = runAot(prog(
        "var o := new JsonOptions(false, 2, false, false, 64); "
        "var x: string := o?.MaxDepth; "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "is nullable but the target type is non-nullable"));
}
