// Spec-derived regression test for issue #11036 — a valid generic
// `return new T();` printed TWO `internal:` warnings, and the second one
// came from a lowering that really FAILED.
//
// spec §14.2 "Constraints" (v0.370): "A value-type substitution satisfies
// the constraint exactly when it is defaultable (§17.11), and `new T()` for
// it is equivalent to `default(T)`: for records the zero-valued record; for
// enums the zero value — an enum with no declared zero-valued constant is
// not defaultable and does not satisfy the constraint. A nullable value type
// … is always defaultable, so it satisfies the constraint, and `new T()`
// there is `null`."
// spec §17.7 "The `new` operator" (v0.370): "§14.2's generic-body
// equivalence (`new T()` ≡ `default(T)` for a value substitution under
// `where T: new()`) is unaffected: `Guid` satisfies `new()` — `Guid` is
// defaultable — so generic factories still mint empty Guids."
// spec §17.11 "The `default` operator" (v0.370): "`default(T)` produces the
// zero value of type T."
// spec §14.1 "Generic declarations" (v0.370) — *Instantiation and its site*:
// the instantiation is what a call binds; the unspecialized template body is
// not an instantiation.
//
// WHAT THE DEFECT WAS, MEASURED on the base (r30-c1 at b23f33eb4), on the
// issue's own repro (`Make<T>(): T where T: value, new()` with
// `return new T();`, called at `int`):
//
//   warning: internal: codegen cannot construct 'new T()' in the dead
//            abstract template body: no monomorphization binding exists for
//            this type parameter … — #2477
//   warning: internal: return-value expression failed to lower to a value
//            (degraded to a zero/null return value) — #2491
//
// and the program printed `0` and exited 0.
//
// The TWO notes come from TWO DIFFERENT bodies, and the second one is not a
// false alarm at all — it reports a lowering that really failed:
//
//   * The #2477 note came from the DEAD TEMPLATE body (the unspecialized
//     `bz$M.Program$Make`): an abstract type parameter has no construction
//     there, by construction. Reporting that told a user who wrote a VALID
//     program that the compiler "cannot construct" something it is not
//     supposed to construct there.
//   * The #2491 note came from the LIVE SPECIALIZATION (`Program$Make$spec`,
//     the body the call actually binds): `new T()` at the VALUE-type
//     substitution `int` fell through every construction branch and
//     `lowerNew` returned nullptr, so the return degraded to the zero/null
//     fallback. §14.2 says that value-type substitution's `new T()` IS
//     `default(T)` — the zero value — so the specialization must LOWER it,
//     not fail.
//
// The same root cause is a HARD failure for an ENUM substitution: the enum's
// representation is its underlying i32, so the degraded POINTER null did not
// match the return type and the compile died with "Function return type
// does not match operand type of return inst!". A valid program (§14.2's
// enum row: an enum WITH a zero-valued constant is defaultable, so it
// satisfies `new()`) did not compile at all.
//
// THE FIX. `Emitter::lowerNew` (src/codegen/LlvmBackend_Exprs2.cpp) now
// resolves the monomorphization binding for a VALUE-type substitution and
// lowers the construction as the type's DEFAULT value (§17.11), and the
// #2477 note on the dead template body is gone.
//
// THE ORACLE. The diagnostics are read from an IN-PROCESS front-end + codegen
// run over the test's OWN `DiagnosticEngine` (the pattern
// tests/codegen/generic_template_local_degrade_7257_test.cpp uses), because
// `runAot` drops the compiler's diagnostics on a SUCCESSFUL compile — a row
// that asserted "the program compiled" would be VACUOUS. The AOT oracle
// carries the VALUE channel and the enum row's compile-failure leg.
//
// ROWS (all four are RED on the base):
//
//   1. positive     the issue's repro (a primitive substitution) ⇒ NO
//                   `internal:` diagnostic at all, and the program still
//                   prints `0`
//   2. positive     the DEAD TEMPLATE alone (the generic method is never
//                   called) ⇒ NO `internal:` diagnostic
//   3. positive     an ENUM substitution ⇒ the program COMPILES (the base
//                   dies with an IR-verification failure) and prints the
//                   enum's zero value
//   4. positive     the `Object` substitution ⇒ the program COMPILES with NO
//                   `internal:` diagnostic and prints `True` (on the base the
//                   value was a NULL POINTER and the program printed `False`)
//
// The NEGATIVE control — a live, called body whose return value does not
// lower ⇒ the #2491 note is STILL emitted — is a corpus candidate, not a
// gtest row: it is green on the base and on the tip, so as a gtest row it
// would pin nothing (it is in the lane's corpus-candidates/ directory and
// its program is in the lane's probe set).

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "codegen/LlvmBackend.hpp"
#include "lexer/Lexer.hpp"
#include "parser/Parser.hpp"
#include "sema/ExprTypecheck.hpp"
#include "sema/SemaContext.hpp"
#include "sema/SymbolCollection.hpp"
#include "sema/TypeResolution.hpp"
#include "support/Diagnostic.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The two needles this issue is about, matched as SUBSTRINGS of the
// diagnostic message, so a row pins the diagnostic's identity, not its
// position or its punctuation.
const char* k2477 = "internal: codegen cannot construct 'new T()'";
const char* k2491 = "internal: return-value expression failed to lower to a "
                    "value";

// The result of an in-process front-end + codegen run, with the diagnostics
// the test can actually SEE (the driver's own engine is a local).
struct Compiled {
    bool rejected = false;        // the front end or codegen reported an Error
    std::vector<std::string> messages;
};

Compiled compileInProcess(const std::string& src) {
    Compiled out;
    bezel::DiagnosticEngine diags;
    bezel::Lexer lexer(src, diags);
    bezel::Parser parser(lexer, diags);
    auto unit = parser.parseCompilationUnit();
    if (!unit) {
        out.rejected = true;
    } else {
        bezel::sema::SemaContext ctx(diags);
        bezel::sema::collectSymbols(*unit, ctx);
        bezel::sema::resolveTypes(*unit, ctx);
        bezel::sema::typecheckExpressions(*unit, ctx);
        if (!diags.hasErrors()) {
            auto llvmCtx = std::make_unique<llvm::LLVMContext>();
            (void)bezel::codegen::emitModule(*unit, ctx, *llvmCtx,
                                             bezel::codegen::CodegenOptions{});
        }
    }
    out.rejected = diags.hasErrors();
    for (const auto& d : diags.diagnostics())
        out.messages.push_back(d.message);
    return out;
}

// Every diagnostic whose message opens with the `internal:` prefix — the
// convention the ratchet scripts/check_internal_residual.py counts.
int countInternal(const Compiled& c) {
    int n = 0;
    for (const auto& m : c.messages)
        if (m.rfind("internal:", 0) == 0) ++n;
    return n;
}

int countNeedle(const Compiled& c, const char* needle) {
    int n = 0;
    for (const auto& m : c.messages)
        if (m.find(needle) != std::string::npos) ++n;
    return n;
}

void dump(const Compiled& c) {
    std::fprintf(stderr, "  rejected=%d diagnostics (%zu):\n", (int)c.rejected,
                 c.messages.size());
    for (const auto& m : c.messages)
        std::fprintf(stderr, "    [%s]\n", m.c_str());
}

// ── the programs ───────────────────────────────────────────────────────────

// (1) the issue's own repro: a generic method whose body is `return new T();`
// under `where T: value, new()`, called at `int`.
//
// `where T: value, new()` admits `int`: §14.2's `new()` row admits a
// defaultable value type, and a primitive is defaultable (§17.11's numeric
// row). So `new T()` there is `default(int)` = `0` — the program is valid and
// its value is `0`.
const char* kPrimitiveProgram =
    "module M11036; "
    "public class Program "
    "  public static method Make<T>(): T where T: value, new() "
    "    return new T(); "
    "  end Make; "
    "  public static method Main() "
    "    Console.WriteLine(Program.Make<int>()); "
    "  end Main; "
    "end Program; ";

// (2) the DEAD TEMPLATE alone: the same generic method, never called. Only
// the unspecialized template body is emitted, so this program reaches the
// #2477 site and NOTHING else — it is the shape that shows the #2477 note
// was about the template and never about the instantiation.
const char* kDeadTemplateProgram =
    "module M11036t; "
    "public class Program "
    "  public static method Make<T>(): T where T: value, new() "
    "    return new T(); "
    "  end Make; "
    "  public static method Main(): int "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// (3) an ENUM substitution. §14.2's enum row: an enum WITH a zero-valued
// constant is defaultable, so it satisfies `new()`, and `new T()` there is
// "the zero value". On the base this program did not compile at all — the
// degraded POINTER null did not match the enum's i32 return type.
const char* kEnumProgram =
    "module M11036e; "
    "public enum Level "
    "  Zero := 0, Low := 1; "
    "end Level; "
    "public class Program "
    "  public static method Make<T>(): T where T: value, new() "
    "    return new T(); "
    "  end Make; "
    "  public static method Main() "
    "    var lvl := Program.Make<Level>(); "
    "    if lvl = Level.Zero then Console.WriteLine(1); else "
    "      Console.WriteLine(2); end if; "
    "  end Main; "
    "end Program; ";

// (4) the `Object` substitution. `Object` is a CLASS (§8.1) with an implicit
// public parameterless constructor (§22.7), so §14.2's class arm applies: the
// generic body constructs a fresh instance. On the base the construction fell
// through every branch (the Object construction arm sits ABOVE the
// substitution resolution) and the value degraded to a NULL POINTER — so the
// program printed `False` for "is it there?" and carried the #2491 note.
const char* kObjectProgram =
    "module M11036o; "
    "public class Program "
    "  public static method Make<T>(): owned T where T: class, new() "
    "    return new T(); "
    "  end Make; "
    "  public static method Main() "
    "    using var o := Program.Make<Object>(); "
    "    Console.WriteLine(o <> null); "
    "  end Main; "
    "end Program; ";

// (5) a RECORD substitution with a FIELD INITIALIZER — the shape §9.2
// decides: "`default(R)` runs no initializer, and neither does `new T()`
// in a generic body at a value-type substitution, which is `default(T)`
// (§14.2): a record whose initializers matter there is built by a factory
// the caller passes." The record is the corpus case s9_2_0038's shape
// (`record Limits` with `public Retries: int := 3;`), so the expected
// value is `0`, NOT `3`.
const char* kRecordInitializerProgram =
    "module M11036r; "
    "public record Limits "
    "  public Retries: int := 3; "
    "end Limits; "
    "public class Program "
    "  public static method Make<T>(): T where T: value, new() "
    "    return new T(); "
    "  end Make; "
    "  public static method Main() "
    "    Console.WriteLine(Program.Make<Limits>().Retries); "
    "  end Main; "
    "end Program; ";

// (6) a NULLABLE RECORD substitution — §14.2: "A nullable value type
// (`int?`, `Priority?`, the nullable form of any record, enum or choice)
// is such a substitution and is always defaultable, so it satisfies the
// constraint, and `new T()` there is `null`." The nullness is observed
// through `= null`, which a POSITIONAL record admits (§9.1's positional
// records are auto-hashable, so the comparison operator exists).
const char* kNullableRecordProgram =
    "module M11036n; "
    "public record Point(X: int, Y: int); "
    "public class Program "
    "  public static method Nullness<T>(): bool where T: new() "
    "    using var t: T := new T(); "
    "    return t = null; "
    "  end Nullness; "
    "  public static method Main() "
    "    Console.WriteLine(Program.Nullness<Point?>()); "
    "  end Main; "
    "end Program; ";

// (7) a RECORD substitution whose field is a STRING — the zero-valued
// record holds a NULL string, so no string is allocated at all: the
// initializer does not run (§9.2) and nothing can leak. The loop runs 200
// times so a construction (rather than a default) that leaked would show
// as a leak census rather than a single lost allocation.
const char* kRecordStringFieldProgram =
    "module M11036l; "
    "public record Bag "
    "  public Tag: string? := \"hello\"; "
    "end Bag; "
    "public class Program "
    "  public static method Make<T>(): T where T: value, new() "
    "    return new T(); "
    "  end Make; "
    "  public static method Main() "
    "    var bad := 0; "
    "    for var i in 0..<200 do "
    "      var b := Program.Make<Bag>(); "
    "      if b.Tag <> null then bad := bad + 1; end if; "
    "    end for; "
    "    Console.WriteLine(bad); "
    "  end Main; "
    "end Program; ";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's repro: a valid generic `return new T();` at a
// primitive substitution emits NO `internal:` diagnostic.
//
// RED on the base: the compile emitted TWO of them — the #2477 note from the
// dead template body and the #2491 degrade note from the LIVE specialization
// (whose `new T()` at `int` really did fail to lower). The value channel
// (the program prints `0`) is unchanged by the fix and by the base.
// ===========================================================================
BEZEL_TEST(codegen_generic_new_T_value_substitution_11036,
           primitive_substitution_emits_no_internal_diagnostic) {
    Compiled c = compileInProcess(kPrimitiveProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    // The exact needles this issue is about: neither may appear.
    BEZEL_EXPECT_EQ(countNeedle(c, k2477), 0);
    BEZEL_EXPECT_EQ(countNeedle(c, k2491), 0);
    // The stronger form: no `internal:` diagnostic AT ALL for this program.
    BEZEL_EXPECT_EQ(countInternal(c), 0);
    // The value is unchanged: §14.2's `default(int)` = `0`.
    JitResult r = runAot(kPrimitiveProgram);
    if (!r.ran) dump(compileInProcess(kPrimitiveProgram));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
}

// ===========================================================================
// ROW 2 — the DEAD TEMPLATE alone emits no `internal:` diagnostic.
//
// RED on the base: it emitted exactly ONE — the #2477 note. The template
// body is not an instantiation (§14.1), so its abstract `new T()` has no
// construction to dispatch to, and that is the definition of a template
// rather than a defect of the program.
// ===========================================================================
BEZEL_TEST(codegen_generic_new_T_value_substitution_11036,
           dead_template_body_emits_no_internal_diagnostic) {
    Compiled c = compileInProcess(kDeadTemplateProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(countNeedle(c, k2477), 0);
    BEZEL_EXPECT_EQ(countInternal(c), 0);
}

// ===========================================================================
// ROW 3 — an ENUM substitution COMPILES and yields the enum's zero value.
//
// RED on the base: the compile died with "Function return type does not
// match operand type of return inst!" — the degraded pointer null against
// the enum's i32 return type. §14.2's enum row admits the substitution (an
// enum with a zero-valued constant is defaultable), so the program is valid
// and must build.
// ===========================================================================
BEZEL_TEST(codegen_generic_new_T_value_substitution_11036,
           enum_substitution_compiles_and_yields_the_zero_value) {
    JitResult r = runAot(kEnumProgram);
    if (!r.ran) dump(compileInProcess(kEnumProgram));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}

// ===========================================================================
// ROW 4 — the `Object` substitution CONSTRUCTS a fresh instance.
//
// RED on the base: the Object construction arm sits above the substitution
// resolution, so `new T()` at `Object` fell through every branch, the value
// degraded to a NULL POINTER (the program printed `False`) and the #2491
// degrade note was reported. §14.2's class arm makes `Object` a fresh
// instance.
// ===========================================================================
BEZEL_TEST(codegen_generic_new_T_value_substitution_11036,
           object_substitution_constructs_a_fresh_instance) {
    Compiled c = compileInProcess(kObjectProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(countInternal(c), 0);
    JitResult r = runAot(kObjectProgram);
    if (!r.ran) dump(compileInProcess(kObjectProgram));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// ===========================================================================
// ROW 5 — a RECORD substitution with a FIELD INITIALIZER yields the
// zero-valued record: the initializer does NOT run.
//
// spec §9.2 "Body records" (v0.375), *The parameterless form*: "`default(R)`
// runs no initializer, and neither does `new T()` in a generic body at a
// value-type substitution, which is `default(T)` (§14.2): a record whose
// initializers matter there is built by a factory the caller passes."
// spec §14.2 "Constraints" (v0.375): "A value-type substitution satisfies
// the constraint exactly when it is defaultable (§17.11), and `new T()` for
// it is equivalent to `default(T)`: for records the zero-valued record".
//
// RED on the round-1 patch (and on the base): the record kept the
// CONSTRUCTION path, so `Retries` was the initializer's `3`. The expected
// value is `0` — this is the corpus case s9_2_0038's shape and its expected
// stdout.
// ===========================================================================
BEZEL_TEST(codegen_generic_new_T_value_substitution_11036,
           record_substitution_is_the_zero_valued_record) {
    Compiled c = compileInProcess(kRecordInitializerProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(countInternal(c), 0);
    JitResult r = runAot(kRecordInitializerProgram);
    if (!r.ran) dump(compileInProcess(kRecordInitializerProgram));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
}

// ===========================================================================
// ROW 6 — a NULLABLE RECORD substitution yields `null`.
//
// spec §14.2 "Constraints" (v0.375): "A nullable value type (`int?`,
// `Priority?`, the nullable form of any record, enum or choice) is such a
// substitution and is always defaultable, so it satisfies the constraint,
// and `new T()` there is `null`."
//
// RED on the round-1 patch (and on the base): the exclusion tested the
// DECLARATION and not the nullability, so a nullable record took the
// CONSTRUCTION path and the value was a record, not the null — the program
// printed `False`.
// ===========================================================================
BEZEL_TEST(codegen_generic_new_T_value_substitution_11036,
           nullable_record_substitution_is_null) {
    Compiled c = compileInProcess(kNullableRecordProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(countInternal(c), 0);
    JitResult r = runAot(kNullableRecordProgram);
    if (!r.ran) dump(compileInProcess(kNullableRecordProgram));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// ===========================================================================
// ROW 7 — a RECORD substitution whose field is a STRING allocates NOTHING:
// the zero-valued record holds a null string, over a 200-iteration loop.
//
// spec §9.2 (v0.375): "`default(R)` runs no initializer, and neither does
// `new T()` in a generic body at a value-type substitution".
// spec §17.11 "The `default` operator" (v0.375): "Records all of whose
// declared fields are defaultable …: the record value with each field at
// its zero value."
//
// RED on the round-1 patch (and on the base): the construction path ran
// the initializer, so the field held `"hello"` (the program printed `200`,
// one non-null field per iteration) and a string was allocated per
// iteration.
//
// The leak census is the point of the loop: a wrong fix that CONSTRUCTS the
// record and then loses the string it allocated would print `0` and still
// leak, so this row is the one that pins "no initializer runs" AND "nothing
// is allocated". The ASan/LSan oracle is `runAotChecked`; a toolchain SKIP
// fails the row instead of passing it silently (the skip-absorbing guard
// shape is forbidden).
// ===========================================================================
BEZEL_TEST(codegen_generic_new_T_value_substitution_11036,
           record_with_a_string_field_does_not_leak) {
    JitResult r = runAotChecked(kRecordStringFieldProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    BEZEL_EXPECT_FALSE(
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs));
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}
