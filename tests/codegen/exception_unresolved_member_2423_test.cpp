// Regression tests for issue #2423 — an unresolved member access on a
// declaration-less built-in exception type compiled with ZERO diagnostic and,
// at runtime, read uninitialized stack memory through the destination local
// (confirmed to leak raw pointer-shaped bytes; no crash, no ASan report).
//
// Root cause: `ExprTC::resolveMemberAccess` (src/sema/ExprTypecheck_Calls.cpp)
// special-cases member access on a declaration-less built-in exception type
// (`declaration == nullptr`, e.g. a caught `Exception`/`ArgumentException`/…)
// by matching the member NAME against hand-written lists (Message,
// StackTrace, CauseChain, ParamName). When the name matched none of them, the
// function fell all the way through to a bare `return;` with NO diagnostic —
// `ctx_.setExprType` was simply never called. Codegen mirrors the gap
// (`Emitter::lowerExpr`'s MemberAccessExpr handling, LlvmBackend_Exprs.cpp,
// returns nullptr for the same unmatched case), and `Emitter::lowerLocalDecl`
// (LlvmBackend_Setup.cpp) has no fallback when the initializer fails to
// lower: the destination `alloca` is declared and later loaded, but never
// stored to — a textbook uninitialized-stack read.
//
// The fix adds the missing diagnostic at the tail of `resolveMemberAccess`'s
// `!targetType` branch: any member access on a declaration-less built-in
// exception type (name ends "Exception") or the built-in `ExceptionInfo`
// record whose member name matched none of the special-cased accessors above,
// and is not one of the universal Object members (ToString/Equals/
// GetHashCode/GetType/ReferenceEquals/Dispose — resolved independently by the
// enclosing CallExpr machinery), is now a compile error.
//
// language spec §31.4 "Standard exception types" (v0.235) declares the
// closed `Exception`/`ArgumentException` surface; stdlib §2.17 "Built-in
// exception types (cross-reference)" (v0.235) names the exception types
// whose documented surface goes beyond `Exception`'s:
// `SerializationException.{Offset,Line,Column}` (stdlib §2.15) and
// `DomainFaultedException.FaultStackTrace` (stdlib §6.8) are declared
// members. Rejecting them with the ordinary "no member" wording would
// misstate a documented fact (they ARE declared members), so they got a
// distinct, accurate diagnostic instead ("declared ... but not yet
// implemented"), which still closes the same uninitialized-stack-read hole
// for them without implementing the getters.
//
// fix #8399 (stdlib §6.8, v0.357) IMPLEMENTED `DomainFaultedException.
// FaultStackTrace` — the copied stack-trace text of the original exception
// (spec §30.14) — so it is no longer in that set and no longer rejected;
// Group 4's row is flipped to expect the program to compile and run.
// fix #2337 (stdlib §2.15 Errors, v0.360) then IMPLEMENTED
// `SerializationException.{Offset,Line,Column}`, so Group 3's rows are
// flipped the same way and no "declared but not yet implemented" built-in
// exception member remains.
// `TypeInitializationException.InnerException` is the fourth type §2.17
// names — but unlike the others it IS fully implemented in codegen
// (LlvmBackend_Exprs.cpp reads byte offset 16 by matching
// `ma->member == "InnerException"` structurally, independent of sema ever
// setting `ma`'s exprType) and is exercised by
// tests/codegen/type_init_inner_exception_1107_test.cpp and others; it is
// therefore exempted from the new reject so this fix does not regress a
// working, tested feature.

#include "support/aot_support.hpp"   // runAot — AOT test harness (JIT->AOT migration, P1)
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

int run(const std::string& program) {
    auto r = runAot(program);
    return r.ran ? r.exitCode : -999;
}

// Returns true iff the run produced an Error diagnostic containing `keyword`.
// Per tests/README.md: runAot's WIFSIGNALED path also synthesizes an Error
// diagnostic for a runtime crash, so a genuine compile-time rejection must be
// distinguished by asserting on the diagnostic TEXT (this helper), never by
// exit code or `!r.ran` alone — mirrors the precedent in
// tests/codegen/user_exception_message_595_test.cpp.
bool hasError(const std::string& program, const char* keyword) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
                d.message.find(keyword) != std::string::npos)
            return true;
    }
    return false;
}

}  // namespace

// ── Group 1: the core #2423 repro — bogus member on a caught `Exception` ──

// #2423 repro (property-read form): `e.ThisMemberDoesNotExist` on a caught
// `Exception` must be a compile error naming the member and the type, not a
// silent accept. Before the fix: compiled at exit 0 with zero diagnostics
// (verified on origin/main) and read uninitialized stack memory at runtime.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           bogus_property_read_on_caught_exception_rejected_spec_31_4) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new Exception(\"x\"); "
        "  catch var e: Exception => do "
        "    var x: long? := e.ThisMemberDoesNotExist; "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(
        hasError(program,
                 "no member `ThisMemberDoesNotExist` on `Exception`"));
}

// #2423 / a plausible real-world typo (`Mesage` for `Message`) must also be
// rejected — the generalized claim in the issue, not just the exact repro.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           typo_mesage_for_message_rejected) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new Exception(\"x\"); "
        "  catch var e: Exception => do "
        "    Console.WriteLine(e.Mesage); "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(hasError(program, "no member `Mesage` on `Exception`"));
}

// #2423 (method-call form): `e.Bogus()` — the callee is the same
// MemberAccessExpr shape; must be rejected identically to the property form.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           bogus_method_call_form_rejected) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new Exception(\"x\"); "
        "  catch var e: Exception => do "
        "    var s := e.Bogus(); "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(hasError(program, "no member `Bogus` on `Exception`"));
}

// #2423 (catch-filter `when` guard, §31.2 CatchArm grammar): a bogus member
// used as the filter expression must be rejected too, not silently typed
// (which would otherwise make the guard's `bool` requirement fail lower down
// on an untyped expression instead of naming the real problem).
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           bogus_member_in_catch_filter_rejected) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new Exception(\"x\"); "
        "  catch var e: Exception when e.Bogus => return 1; "
        "  end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(hasError(program, "no member `Bogus` on `Exception`"));
}

// #2423 (freshly-constructed, not caught): the receiver need not be a
// catch-bound variable — any expression typed as a declaration-less built-in
// exception hits the same gap.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           bogus_member_on_fresh_construction_rejected) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  var e := new Exception(\"x\"); "
        "  var s := e.Bogus; "
        "  _ := e; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(hasError(program, "no member `Bogus` on `Exception`"));
}

// #2423 on a DIFFERENT built-in exception (ArgumentException) — confirms the
// fix is not special-cased to plain `Exception`.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           bogus_member_on_argumentexception_rejected) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new ArgumentException(\"bad\", \"p\"); "
        "  catch var e: ArgumentException => do "
        "    var s := e.NotAThing; "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(
        hasError(program, "no member `NotAThing` on `ArgumentException`"));
}

// ── Group 2: legitimate §31.4 members keep working (no false rejects) ──────

// §31.4: Message, StackTrace, CauseChain, and ArgumentException.ParamName
// remain accepted — the fix must not regress the documented surface.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           documented_members_still_accepted_spec_31_4) {
    const std::string program =
        "module M; "
        "class C public static method Main(): int "
        "  try "
        "    throw new ArgumentException(\"bad\", \"p\"); "
        "  catch var e: ArgumentException => do "
        "    var m := e.Message; "
        "    var st := e.StackTrace; "
        "    var cc := e.CauseChain; "
        "    var pn := e.ParamName; "
        "    return (if m.Length > 0 and cc.Count = 0 and pn = \"p\" then 42 "
        "             else 1); "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_EQ(run(program), 42);
}

// ── Group 3: SerializationException.{Offset,Line,Column} — stdlib §2.15 ────
// FLIPPED by fix #2337 (stdlib §2.15 Errors, v0.360): these rows used to
// expect the distinct "declared ... but is not yet implemented" diagnostic
// (citing #2337) that held the members back while no layer implemented them.
// They ARE implemented now — stdlib §2.15: "`SerializationException` locates
// the fault through its declared surface — `Offset` for the binary format,
// `Line`/`Column` for JSON; the other format's properties are `null` on each
// instance" — so each program COMPILES and RUNS, and a JSON read fault
// (a type mismatch on a one-line document) carries a null `Offset`, `Line`
// 1 and a non-null `Column`.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           serializationexception_offset_implemented_stdlib_2_15) {
    const std::string program =
        "module M; import System.Serialization; "
        "record Pt(X: int): ISerializable, IDeserializable; "
        "class C public static method Main(): int "
        "  using var d := new JsonDeserializer(\"{\\\"X\\\": \\\"bad\\\"}\"); "
        "  try "
        "    var p := Pt.Deserialize(d); "
        "    return -1; "
        "  catch var e: SerializationException => do "
        "    var o: long? := e.Offset; "
        "    if o = null then return 7; else return -2; end; "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    // stdlib §2.15: JSON locates by Line/Column; its Offset is null.
    BEZEL_EXPECT_EQ(run(program), 7);
}

BEZEL_TEST(codegen_exception_unresolved_member_2423,
           serializationexception_line_implemented_stdlib_2_15) {
    const std::string program =
        "module M; import System.Serialization; "
        "record Pt(X: int): ISerializable, IDeserializable; "
        "class C public static method Main(): int "
        "  using var d := new JsonDeserializer(\"{\\\"X\\\": \\\"bad\\\"}\"); "
        "  try "
        "    var p := Pt.Deserialize(d); "
        "    return -1; "
        "  catch var e: SerializationException => do "
        "    var l: int? := e.Line; "
        "    if l = 1 then return 7; else return -2; end; "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    // stdlib §2.15: a JSON fault on a one-line document is on Line 1.
    BEZEL_EXPECT_EQ(run(program), 7);
}

BEZEL_TEST(codegen_exception_unresolved_member_2423,
           serializationexception_column_implemented_stdlib_2_15) {
    const std::string program =
        "module M; import System.Serialization; "
        "record Pt(X: int): ISerializable, IDeserializable; "
        "class C public static method Main(): int "
        "  using var d := new JsonDeserializer(\"{\\\"X\\\": \\\"bad\\\"}\"); "
        "  try "
        "    var p := Pt.Deserialize(d); "
        "    return -1; "
        "  catch var e: SerializationException => do "
        "    var col: int? := e.Column; "
        "    if col <> null then return 7; else return -2; end; "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    // stdlib §2.15: a JSON fault carries a Column.
    BEZEL_EXPECT_EQ(run(program), 7);
}

// ── Group 4: DomainFaultedException.FaultStackTrace — stdlib §6.8 ──────────
// FLIPPED by fix #8399 (stdlib §6.8, v0.357): the member WAS declared and
// unimplemented (this file's row used to expect the distinct "declared …
// but is not yet implemented" diagnostic, citing #2337 — wrongly, for this
// member: #2337 tracks `SerializationException`'s Offset/Line/Column). It
// IS implemented now: `FaultStackTrace` is the copied stack-trace text of the
// original exception (spec §30.14), so the program COMPILES and RUNS, and
// the read yields the original's stack-trace text — the §31.4 `""` stub (the
// compiler formats no stack traces).
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           domainfaultedexception_faultstacktrace_implemented_stdlib_6_8) {
    const std::string program =
        "module M; import System.Threading; "
        "class Worker public static method Fail() "
        "  throw new Exception(\"domain-fault-test\"); "
        "end Fail; end Worker; "
        "class Program public static async method Main(): Task<int> "
        "  using var t := Domain.Spawn(Worker.Fail); "
        "  try "
        "    await t; "
        "    return -1; "
        "  catch var e: DomainFaultedException => do "
        "    var fst := e.FaultStackTrace; "
        "    if fst.Length = 0 then return 7; else return -2; end; "
        "  end end; "
        "  return 0; "
        "end Main; end Program;";
    // stdlib §6.8: the member is accepted and reads the original exception's
    // stack-trace text (the §31.4 `""` stub — no stack traces are formatted).
    BEZEL_EXPECT_EQ(run(program), 7);
}

// ── Group 5: TypeInitializationException.InnerException keeps working ─────
// The one member of the "beyond Exception's surface" set (stdlib §2.17) that
// IS fully implemented; must stay exempt from the new reject. Mirrors
// tests/codegen/type_init_inner_exception_1107_test.cpp's established repro
// shape as a direct guard on this fix's exemption condition.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           typeinitializationexception_innerexception_not_regressed) {
    const std::string program =
        "module M; "
        "class FS public static _v: int := Throw(); "
        "  private static method Throw(): int "
        "    throw new ArgumentException(\"inner-msg\"); return 0; "
        "  end Throw; "
        "end FS; "
        "class C public static method Main(): int "
        "  try _ := FS._v; "
        "  catch var ex: TypeInitializationException => do "
        "    if ex.InnerException is not null then return 55; else return 1; "
        "    end; "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_EQ(run(program), 55);
}

// ── Group 6: a user-defined exception subclass is a DIFFERENT code path ───
// A user subclass has a real TypeSymbol (declaration != nullptr), so it never
// reaches this fix's new code at all — it goes through the pre-existing
// `knownCompleteUserType` "no member `X` on type `Y` (§11.3, §12.1)" path.
// This guards that the two diagnostic paths stay correctly separated: the
// subclass's own real member (MyCode) and its inherited Message both work,
// and a bogus member gets the OLD wording, not the new §31.4 one.
BEZEL_TEST(codegen_exception_unresolved_member_2423,
           user_defined_exception_subclass_unaffected) {
    const std::string kDecl =
        "class MyError: Exception "
        "  private _myCode: int; "
        "  public constructor(msg: string, code: int) "
        "    base(msg); _myCode := code; "
        "  end constructor; "
        "  public method MyCode(): int return _myCode; end MyCode; "
        "end MyError; ";
    // Legit inherited + own member: still accepted and correct.
    BEZEL_EXPECT_EQ(run(
        "module M; " + kDecl +
        "class C public static method Main(): int "
        "  try throw new MyError(\"custom\", 7); "
        "  catch var e: MyError => return e.MyCode(); "
        "  end; "
        "  return 0; "
        "end Main; end C;"),
        7);
    // Bogus member on the subclass: rejected, but by the PRE-EXISTING
    // known-complete-user-type diagnostic (§11.3/§12.1), not this fix's new
    // §31.4 one — the two paths must not cross-fire.
    const std::string bogusProgram =
        "module M; " + kDecl +
        "class C public static method Main(): int "
        "  try throw new MyError(\"custom\", 7); "
        "  catch var e: MyError => do "
        "    var x := e.TotallyBogusOnSubclass; "
        "  end end; "
        "  return 0; "
        "end Main; end C;";
    BEZEL_EXPECT_TRUE(hasError(
        bogusProgram, "no member `TotallyBogusOnSubclass` on type `MyError`"));
    BEZEL_EXPECT_TRUE(hasError(bogusProgram, "\xC2\xA7""11.3"));
}
