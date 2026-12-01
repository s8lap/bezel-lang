// Regression tests for issue #9942 — the `?.` spelling of a member access on
// a DECLARATION-LESS built-in exception receiver accepted a member the type
// does NOT declare, while the `.` spelling of the SAME access rejected it.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §31.4 "Standard exception types" (v0.235) declares each
// built-in exception type as an ordinary `public class`/`public record` with a
// CLOSED member surface ("public class Exception … Message … StackTrace …
// CauseChain … SupersededChain … end Exception;"), and stdlib §2.15 "Errors"
// (v0.360) declares `SerializationException.{Offset,Line,Column}` — members
// of THAT type, not of `Exception`'s. The `.` spelling refuses a member
// outside the surface (fix #2423, the "no member `X` on `Exception`;
// documented surface: …" diagnostic).
//
// The `?.` spelling is a DISTINCT AST node (`ast::NullCondMemberExpr`) with
// its own resolver (`ExprTC::resolveNullCondMember`,
// src/sema/ExprTypecheck_Calls.cpp), and that resolver had NO closed-surface
// refusal: `e?.Offset` on an `Exception` receiver and `e?.Bogus` on an
// `ArgumentException` receiver were accepted with NO diagnostic at all. The
// `?.` node was left UNTYPED, and codegen — whose `?.` arms match on the
// member NAME — lowered the access to nothing behind the #3079 warning
// ("the argument of this `Console.WriteLine` failed to lower to a value, so
// the whole statement emits nothing — not even the line terminator"), so the
// program printed NOTHING and exited 0.
//
// language spec §7.5 rule 2 (v0.359): "`x?.M` resolves `M` as `x.M` does."
// The two spellings of ONE member could not disagree about whether the
// member EXISTS.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The `?.` resolver now refuses an undeclared member on a declaration-less
// built-in exception receiver with the SAME sentence the `.` spelling emits —
// both are built by ONE shared helper
// (`builtinExceptionSurfaceRejectMessage`), so the two spellings quote the
// same surface and the same wording. The member set is asked of the ONE
// statement of the §31.4 surface (`builtinExceptionSurfaceMemberOf`), so the
// `?.` spelling cannot accept a member the `.` spelling refuses.
//
// The §8.1 universal members (`ToString` / `Equals` / `GetHashCode` /
// `GetType` / `ReferenceEquals` / `Dispose`) and
// `TypeInitializationException.InnerException` are exempt — exactly as they
// are on the `.` spelling (fix #1107/#1266), and the documented §31.4
// members keep working.
//
// Every row below is RED on the base (the program compiles and the assertion
// finds no diagnostic) and GREEN with the fix.

#include "support/aot_support.hpp"   // runAot — AOT test harness (JIT->AOT migration, P1)
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// Returns true iff the run produced an Error diagnostic containing `needle`.
// Per tests/README.md: runAot's WIFSIGNALED path also synthesizes an Error
// diagnostic for a runtime crash, so a genuine compile-time rejection must be
// distinguished by asserting on the diagnostic TEXT (this helper), never by
// exit code or `!r.ran` alone — mirrors the precedent in
// tests/codegen/exception_unresolved_member_2423_test.cpp.
bool hasError(const std::string& program, const char* needle) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
                d.message.find(needle) != std::string::npos)
            return true;
    }
    return false;
}

// The `.` spelling's sentence, spelled out in full — the `?.` spelling must
// emit THIS text, not a paraphrase of it (spec §7.5 rule 2: the two
// spellings of one member cannot disagree).
const char* kOffsetOnException =
    "no member `Offset` on `Exception`; documented surface: Message, "
    "StackTrace, CauseChain, SupersededChain and the universal "
    "`ToString`/`Equals`/`GetHashCode`/`GetType` (\xC2\xA7""8.1) "
    "(language spec \xC2\xA7""31.4, v0.235; stdlib \xC2\xA7""2.17)";

const char* kBogusOnArgumentException =
    "no member `Bogus` on `ArgumentException`; documented surface: Message, "
    "StackTrace, CauseChain, SupersededChain, ParamName and the universal "
    "`ToString`/`Equals`/`GetHashCode`/`GetType` (\xC2\xA7""8.1) "
    "(language spec \xC2\xA7""31.4, v0.235; stdlib \xC2\xA7""2.17)";

}  // namespace

// ── #9942 repro 1: `e?.Offset` on an `Exception` receiver ─────────────────
//
// `Offset` is declared on `SerializationException` (stdlib §2.15), NOT on
// `Exception` (spec §31.4) — so the `.` spelling refuses it and the `?.`
// spelling must refuse it with the same sentence.
//
// Before the fix: compiled clean (exit 0) with only the #3079 warning, and
// the program printed NOTHING.
BEZEL_TEST(codegen_exception_nullcond_member_9942,
           nullcond_offset_on_exception_rejected_spec_31_4) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new Exception(\"x\"); "
        "  catch var e: Exception => do "
        "    Console.WriteLine(e?.Offset = null); "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(hasError(program, kOffsetOnException));
}

// ── #9942 repro 2: `e?.Bogus` on an `ArgumentException` receiver ──────────
//
// The same rule on a DIFFERENT built-in exception: the refusal must not be
// special-cased to plain `Exception`, and the quoted surface must be THAT
// type's (stdlib §2.17: `ArgumentException` adds `ParamName`).
BEZEL_TEST(codegen_exception_nullcond_member_9942,
           nullcond_bogus_on_argumentexception_rejected_spec_31_4) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new ArgumentException(\"x\"); "
        "  catch var e: ArgumentException => do "
        "    Console.WriteLine(e?.Bogus = null); "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(hasError(program, kBogusOnArgumentException));
}

// ── #9942, the CALL form: `e?.Bogus()` ────────────────────────────────────
//
// The callee of a `?.` call is the same `ast::NullCondMemberExpr` node, and
// the `.` spelling refuses the call form of the same member (fix #2423's
// "bogus_method_call_form_rejected" row) — so the `?.` spelling must refuse
// it too, with the same sentence.
//
// Before the fix: compiled clean (exit 0) with only the #3079 warning.
BEZEL_TEST(codegen_exception_nullcond_member_9942,
           nullcond_bogus_call_form_rejected_spec_31_4) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new Exception(\"x\"); "
        "  catch var e: Exception => do "
        "    var s := e?.Bogus(); "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(
        hasError(program,
                 "no member `Bogus` on `Exception`; documented surface: "
                 "Message, StackTrace, CauseChain, SupersededChain and the "
                 "universal `ToString`/`Equals`/`GetHashCode`/`GetType` "
                 "(\xC2\xA7""8.1) (language spec \xC2\xA7""31.4, v0.235; "
                 "stdlib \xC2\xA7""2.17)"));
}
