// Spec-derived regression test for issue #10693 — a method reference to a
// CLASS-TYPED built-in `*ParseOrNull` (`DateTime.ParseOrNull`,
// `Guid.ParseOrNull`, `DateOnly.ParseOrNull`, `TimeOnly.ParseOrNull`)
// formed NOTHING at all: the reference was accepted at EVERY function-typed
// slot, codegen had no lowering for it, the local degraded to a
// ZERO-INITIALISED value, and the call through it SEGFAULTED.
//
// THE RULE. §27.6 *Method references* (v0.361): "A reference's **formed
// type** is the callee's own signature read as a function type". The
// built-in value records declare (stdlib §2.5 / §2.6):
//
//     public record DateTime: ...
//       public static method ParseOrNull(s: string): DateTime?;
//     public record Guid: ...
//       public static method ParseOrNull(s: string): Guid?;
//
// so `DateTime.ParseOrNull` forms `(string) -> DateTime?` — the SAME rule the
// SCALAR twin obeys (`Int32.ParseOrNull(s: string): int?` forms
// `(string) -> int?`, stdlib §9.1; issue #10606).
//
// THE DEFECT. The built-in VALUE heads' member arms in
// `ExprTC::resolveMemberAccess` (src/sema/ExprTypecheck_Calls.cpp) type their
// PROPERTIES and INSTANCE members, but a built-in class's STATIC METHOD was
// left UNTYPED in VALUE position. The reference therefore carried no source
// type, and the §5.1 gate — which converts the source type into the target's
// — had nothing to convert: the reference was accepted at `(string) ->
// DateTime?` (the one slot whose type it matches) AND at `(int) -> int`,
// `(string) -> int` and `(string, string) -> DateTime?` alike.
//
// THE SYMPTOM IS A RUNTIME SEGFAULT, NOT A COMPILE ERROR. The program
// COMPILES; codegen has no thunk for the class-typed reference, so
// `lowerLocalDecl` degrades the initializer to a zero-initialised value
// behind the warning "internal: lowerLocalDecl's initializer expression
// failed to lower to a value for this local's slot (degraded to a
// zero-initialized value) — #2434"; the local holds a NULL function pointer,
// and the call through it dies with SIGSEGV (run exit code 139). That is a
// SILENT-ACCEPTANCE INVERSION — the compiler admits a program whose value is
// not the value the source asks for.
//
// THE FIX. The class-typed `*ParseOrNull` family forms the FUNCTION type
// `(string) -> T?` in VALUE position (the callee position keeps the call
// path's own result type, exactly as #10606's `methodRef` lambda splits
// them), and codegen backs the reference with the same thunk the primitive
// intrinsics use — lowering the built-in's own call, so the reference and
// the call cannot disagree about what the member computes.
//
// THE ROWS. All three are RED on the base compiler, each for the reason the
// defect has: ROW 1 and ROW 2 compile on the base and then SEGFAULT, so the
// answer the row reads is missing; ROW 3 is ACCEPTED on the base (with the
// #2434 degradation warning) where the spec requires a refusal.
//
// THE MIRRORS — the OTHER THREE heads (Guid / DateOnly / TimeOnly), the
// SCALAR twin (#10606's shape) and the USER-defined twin that must behave the
// SAME as the built-in one — are NOT gtest rows: a row that is green on the
// base pins nothing (lane contract §7), so they are left as
// conformance-corpus candidates in the lane's probe directory (the harvest
// lane turns them into corpus cases).
#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageCount
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// ROW 1's program — the issue's repro shape: a method reference to a
// class-typed built-in `*ParseOrNull` at a function-typed slot, with the
// answer READ through the reference.
//
// The stdout is "parsed 2020-01-02T03:04:05" then "null": `v` is the parsed
// DateTime, and `w` is null exactly where `Parse` raises FormatException
// (stdlib §2.5's *OrNull tier: "the *OrNull form returns null where the
// throwing form raises").
const char kFunctionSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (string) -> DateTime? := DateTime.ParseOrNull;
    var v := f("2020-01-02T03:04:05");
    if v <> null then
      Console.WriteLine($"parsed {v}");
    end if;
    var w := f("not-a-date");
    if w = null then
      Console.WriteLine("null");
    end if;
    return 0;
  end Main;
end Program;
)bzl";

// ROW 2's program — the same reference at an INFERRED slot (`var f :=`).
// §27.6's rule does not depend on the slot's spelling: the formed type is
// the function type `(string) -> DateTime?` either way, and the call through
// the inferred binding must parse the date.
const char kInferredSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f := DateTime.ParseOrNull;
    Console.WriteLine($"parsed {f("2020-01-02T03:04:05")}");
    return 0;
  end Main;
end Program;
)bzl";

// ROW 3's program — the reference bound to a slot of the member's own RESULT
// TYPE, non-nullable (`(string) -> DateTime`). The formed type is
// `(string) -> DateTime?`, and §27.1.1's return slot of a value-typed
// (record) type is INVARIANT while the nullable view's reverse is barred, so
// the non-nullable slot cannot be reached from the formed type by §27.1.1's
// variance alone and §5.1 lists no conversion from `DateTime?` to `DateTime`.
// This must be REFUSED.
//
// This is the SILENT-ACCEPTANCE INVERSION the fix removes: on the base this
// program COMPILED (with the #2434 zero-initialisation degradation warning),
// and the local held a null function pointer — a value the source never
// asked for, and one that SEGFAULTED when called.
const char kNonNullableSlot[] = R"bzl(module P;
public class Program
  public static method Main(): int
    var f: (string) -> DateTime := DateTime.ParseOrNull;
    Console.WriteLine("compiled");
    return 0;
  end Main;
end Program;
)bzl";

// The harness packs the driver's whole stderr into ONE Diagnostic; a leak or
// sanitizer report arrives in its message text.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// Compiles, runs, and prints exactly `out`.
void expectStdout(const char* program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ── #10693: a class-typed built-in `*ParseOrNull` reference forms a FUNCTION
// type, and the call through it computes ─────────────────────────────────────

// ROW 1 — the issue's repro. The reference is formed at a function-typed
// slot and the calls through it answer the question they ask: the date
// parses, and a malformed date is null.
//
// RED on the base compiler: the base ACCEPTED this program (with the #2434
// zero-initialisation degradation warning) and the call through the degraded
// local SEGFAULTED — no stdout at all, and the run's exit code 139. The row
// reads the ANSWER, so it fails on the base for exactly the defect's reason.
BEZEL_TEST(sema_builtin_class_parse_or_null_forms_function_type_10693,
           class_parse_or_null_reference_forms_a_function_type_and_computes) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + stdlib §2.5 (v0.361)
    expectStdout(kFunctionSlot, "parsed 2020-01-02T03:04:05\nnull\n");
}

// ROW 2 — the same reference at an INFERRED slot. The formed type is the
// function type whichever way the slot is spelled, and the call through the
// inferred binding must parse the date.
//
// RED on the base compiler: the base accepted the reference with no type at
// all, so the inferred local was not a function value and the program did
// not answer.
BEZEL_TEST(sema_builtin_class_parse_or_null_forms_function_type_10693,
           class_parse_or_null_reference_at_an_inferred_slot_is_callable) {
    // per §27.6 (v0.361) + §27.7 (v0.361) + stdlib §2.5 (v0.361)
    expectStdout(kInferredSlot, "parsed 2020-01-02T03:04:05\n");
}

// ROW 3 — the BOUNDARY: the same reference bound to a NON-NULLABLE slot of
// the member's own result type. §27.1.1 bars the reverse of the nullable
// view, and §5.1 lists no conversion from `DateTime?` to `DateTime`, so this
// must be REFUSED with §5.1's own sentence.
//
// The diagnostic must not be DOUBLED by an `internal:` diagnostic: the
// base's shape was an ACCEPT with a codegen degradation warning, and a
// refusal that also carries the degradation diagnostic would report the
// defect twice instead of refusing it once.
//
// RED on the base compiler: the base ACCEPTED this program (with the #2434
// zero-initialisation degradation warning), so the refusal the row demands
// did not happen — the SILENT-ACCEPTANCE INVERSION.
BEZEL_TEST(sema_builtin_class_parse_or_null_forms_function_type_10693,
           class_parse_or_null_reference_at_a_non_nullable_slot_is_refused) {
    // per §27.6 (v0.361) + §5.1 (v0.361) + §27.1.1 (v0.361) + stdlib §2.5 (v0.361)
    auto r = runAot(kNonNullableSlot);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `f` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    // The §5.1 refusal stands ALONE: no `internal:` diagnostic may ride
    // along with it.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "internal:"), 0);
}
