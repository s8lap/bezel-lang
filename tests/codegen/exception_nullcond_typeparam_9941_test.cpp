// Regression tests for issue #9941 — the `?.` spelling of a §31.4 fault-
// location member on a TYPE-PARAMETER receiver (`e: T` under
// `where T: SerializationException`) was typed but NOT lowered, so the read
// silently produced null instead of the member's value.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// stdlib §2.15 "Errors" (v0.360) declares `SerializationException.Column:
// int?` (`Offset: long?` / `Line: int?` alongside it) — the fault's location
// in the parsed document. spec §14.2 (v0.360): inside a generic body, `T`'s
// surface is what its constraints establish, and a `where T:
// SerializationException` bound brings stdlib §2.15's surface with it. spec
// §7.5 (v0.359): "`x?.M` returns null if `x` is null; otherwise it performs
// the access."
//
// The `.` spelling read the member in that position. The `?.` spelling did
// not:
//
//   * SEMA. `ExprTC::resolveNullCondMember` (src/sema/ExprTypecheck_Calls.cpp)
//     had no twin of the `.` spelling's type-parameter CONSTRAINT surface
//     (resolveMemberAccess's #6757 block, the one that types `e.Column` for a
//     bare `T`), so the `?.` node was left UNTYPED.
//   * CODEGEN. The `?.` ser-location arm (LlvmBackend_Exprs.cpp) selects on
//     sema's nullable-primitive type and gated the receiver on
//     `isBuiltinExceptionTypeRef` / `hasBuiltinExceptionBase` — neither of
//     which a bare type parameter satisfies. The `.` spelling's twin
//     (`isInheritedExcSurfaceAccess`, LlvmBackend_impl.hpp) resolves the
//     receiver through `resolveTypeParamRef` FIRST — the active
//     monomorphization binding — and so sees the CONCRETE substituted type.
//
// With the node untyped and the arm unfired, the read lowered to NOTHING
// behind the #2434 warning ("lowerLocalDecl's initializer expression failed
// to lower to a value for this local's slot (degraded to a zero-initialized
// value)"), and the program read a zero where the JSON fault's column was.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// SEMA types the `?.` node exactly as the CONCRETE builtin receiver's `?.`
// spelling types it (the #2337 arm) and exactly as the `.` spelling types
// it (the type-parameter constraint block): the declared type is ALREADY
// nullable (`long?` / `int?`), so the §7.5 lift is a no-op and the three
// spellings cannot disagree about the value. CODEGEN resolves the receiver
// through the active substitution, exactly as the `.` spelling does.
//
// The row below is RED on the base (the program printed `-1` — the zero-
// initialized slot — instead of the fault's column) and GREEN with the fix.

#include "support/aot_support.hpp"   // runAot — AOT test harness (JIT->AOT migration, P1)
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's repro, verbatim: the `?.` spelling of `Column` on a type-
// parameter whose bound is `SerializationException`.
//
// The document `{"X": "bad"}` faults on the value token, so the JSON fault
// carries a Column (stdlib §2.15: "Line/Column for JSON").
const char* kProgram =
    "module M; "
    "import System.Serialization; "
    "public record Pt(X: int): ISerializable, IDeserializable; "
    "public class Program "
    "  static method Where<T>(e: T): int where T: SerializationException "
    "    var c: int? := e?.Column; "
    "    if c = null then return -1; end; "
    "    return c ?? -2; "
    "  end Where; "
    "  public static method Main() "
    "    try "
    "      var p := Json.Parse<Pt>(\"{\\\"X\\\": \\\"bad\\\"}\"); "
    "    catch "
    "      var e: SerializationException => Console.WriteLine(Where(e)) "
    "    end; "
    "  end Main; "
    "end Program;";

}  // namespace

// #9941: the `?.` read on a type-parameter receiver must read the member.
BEZEL_TEST(codegen_exception_nullcond_typeparam_9941,
           nullcond_column_on_typeparam_bound_reads_the_member_stdlib_2_15) {
    auto r = runAot(kProgram);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The JSON fault's column. Before the fix: `-1` (the zero-initialized
    // slot behind the #2434 warning).
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}
