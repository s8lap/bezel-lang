// fix #7635 / §22.13 (v0.361): a GENERIC class's static initializer ran
// LAZILY at the first static-FIELD access — never before the class's static
// METHOD ran.
//
// Spec §22.13 (v0.361): "Across types, a type's static fields are initialized
// lazily on first use (§22.7 defines a type's first use: the first time any of
// its code runs or its static state is read, an instance construction, as a
// base class too, included). Once initialization begins for a type, all of its
// static fields are initialized before any of its methods can run on behalf of
// an outside observer: the type's own static initialization — its static field
// initializers and the code they call, which execute while later fields may
// still be unassigned and are bounded by the forward-reference rule below
// rather than by this ordering sentence, and its static constructor and the
// code it calls, which run with every field initializer complete — is ordinary
// self-execution, not an outside observation."
//
// Spec §22.12 rule 1 (v0.361): "a type's static initializer runs exactly once
// process-wide".
//
// THE DEFECT.  A call to a generic class's static method is MONOMORPHIZED
// (`emitMethodCall`'s `parentIsGeneric` arm → `emitInlineGenericMethod` →
// the `$spec` callee), and that specialized callee ran NO `ensureinit` at its
// entry — so the instantiation's lazy initialization was triggered only by a
// static-FIELD access, and by NOTHING at all when the method's body read no
// static field.
//
// MEASURED on the base (r30-c1):
//   * `G<int>.Run()` whose body reads no static field: the initializer never
//     ran at all — the program printed "boom" and no "init";
//   * `G<int>.Run()` whose body reads the static field: the program printed
//     "boom" and only THEN "init" — the initializer ran after the method's
//     body had started.
//
// The oracle is the program's EXACT stdout (never the absence of a crash): a
// program that failed to compile would satisfy a crash-only oracle.  The rows
// loop 200x so the ASan/LSan leg the suite's forced-ASan sweep turns on has a
// real run to look at; the initializer itself runs ONCE per process
// (§22.12 rule 1), so its "init" is printed once, ahead of the first method
// call.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The run's diagnostics, as one text (the sanitizer reports live there).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The oracle: the program ran, exited 0, printed EXACTLY `out`, and the run
// carried no sanitizer report.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long bytes = 0, allocs = 0;
    const bool saw =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    BEZEL_EXPECT_EQ(saw ? allocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(saw ? bytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

std::string repeated(const std::string& line, int n) {
    std::string out;
    for (int i = 0; i < n; ++i) out += line + "\n";
    return out;
}

// The generic class and its initializer.  `X`'s initializer has an observable
// side effect ("init"), so a row can tell WHEN it ran; its value (9) tells
// WHICH cell holds it.
const char* kGenericClass =
    "class G<T>\n"
    "  public static readonly X: int := Helper.Next();\n"
    "  public static method Run(): int\n"
    "    Console.WriteLine(\"boom\");\n"
    "    return 1;\n"
    "  end Run;\n"
    "end G;\n"
    "class Helper\n"
    "  public static method Next(): int\n"
    "    Console.WriteLine(\"init\");\n"
    "    return 9;\n"
    "  end Next;\n"
    "end Helper;\n";

// The same class, but the static method READS the static field.
const char* kGenericClassReadingField =
    "class G2<T>\n"
    "  public static readonly X: int := Helper.Next();\n"
    "  public static method Run(): int\n"
    "    Console.WriteLine(\"boom\");\n"
    "    return X;\n"
    "  end Run;\n"
    "end G2;\n"
    "class Helper\n"
    "  public static method Next(): int\n"
    "    Console.WriteLine(\"init\");\n"
    "    return 9;\n"
    "  end Next;\n"
    "end Helper;\n";

}  // namespace

// The issue's shape: a generic class's static method whose body reads NO
// static field.  §22.13 (v0.361): the call is the instantiation's FIRST USE
// ("the first time any of its code runs"), so the static fields must be
// initialized before the method's body runs — the initializer's "init" is
// printed ONCE, ahead of the method's "boom".
//
// On the base this row is RED for the right reason: the initializer never ran
// at all, so the program printed only the 200 "boom" lines.
BEZEL_TEST(static_init_7635,
           generic_static_init_runs_before_the_static_method) {
    const JitResult r = runAot(
        std::string("module M;\n") + kGenericClass +
        "class C\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      _ := G<int>.Run();\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectClean(r, "init\n" + repeated("boom", 200));
}

// The TWIN: the same generic class, but the static method READS the static
// field.  §22.13 (v0.361) still requires the initializer to run BEFORE the
// method's body — the field access must not be what triggers it.
//
// On the base this row is RED for the right reason: the program printed
// "boom" and only then "init" (the initializer ran at the field access,
// inside the first call).
BEZEL_TEST(static_init_7635,
           generic_static_init_runs_before_the_static_method_that_reads_the_field) {
    const JitResult r = runAot(
        std::string("module M;\n") + kGenericClassReadingField +
        "class C\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      _ := G2<int>.Run();\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectClean(r, "init\n" + repeated("boom", 200));
}

// The CELL row: the initializer's VALUE must be in the cell the method's body
// reads.  §22.12 (v0.361): "each distinct instantiation has its own static
// state" — the instantiation's cell, not the template-level one, and not a
// second cell the initializer and the reader disagree about.
//
// This is the row that pins the fix's own hazard: the per-instantiation
// initializer runs at the specialized method's ENTRY (before any field
// access), so it must materialize the SAME per-instantiation cell the body's
// access finds.  MEASURED with the entry-ensureinit but without that
// agreement: the program printed "init", "boom" and then 0 — the value 0
// being the zero default of the OTHER cell, the initializer having written 9
// into a second global of the same name.
BEZEL_TEST(static_init_7635,
           generic_static_init_value_reaches_the_static_method_that_reads_it) {
    const JitResult r = runAot(
        std::string("module M;\n") +
        "class G3<T>\n"
        "  public static readonly X: int := Helper.Next();\n"
        "  public static method Run(): int\n"
        "    Console.WriteLine(\"boom\");\n"
        "    Console.WriteLine(X);\n"
        "    return X;\n"
        "  end Run;\n"
        "end G3;\n"
        "class Helper\n"
        "  public static method Next(): int\n"
        "    Console.WriteLine(\"init\");\n"
        "    return 9;\n"
        "  end Next;\n"
        "end Helper;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      _ := G3<int>.Run();\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectClean(r, "init\n" + repeated("boom\n9", 200));
}

// The RAISING twin — and the CONTROL for the entry-ensureinit shape.
//
// rev-m07 finding 1 (BLOCKING): with the per-instantiation guard emitted at
// the SPECIALIZED callee's function ENTRY, a RAISING initializer raised
// BEFORE the callee's root scope opened, so the callee never enrolled (and so
// never disposed) the `owned` argument it was handed — §28.3 (v0.361):
// "Exceptions therefore do not produce leaks."
//
// MEASURED (the review's probe, `r7635_owned_arg_raise.bzl`):
//   * base:              "body" / "init" / "caught", exit 0, NO leak — the
//                        raise happened inside the body, after the scope
//                        opened;
//   * entry-ensureinit:  "init" / "caught", exit 0, and 16 bytes leaked per
//                        call (200 calls → 3200 bytes in 200 allocations) —
//                        the raise happened at the entry, before the scope
//                        existed, so nobody disposed the caller's Cell.
//
// This row is that probe, 200 calls.  It is a CONTROL in the strict sense:
// it is RED under the plausible wrong fix — the entry-ensureinit — and GREEN
// only with the fix, while the other three rows of this file stay green
// under both.  Its stdout oracle also pins the ORDERING the fix is for: the
// initializer runs FIRST and the method's body NEVER runs (the base prints
// "body" before "init", so this row is RED on the base as well).
//
// The runner is `runAotChecked`, NOT `runAot`: `runAot` runs the program with
// `ASAN_OPTIONS=detect_leaks=0` (the #1822 sweep), so LeakSanitizer never
// reports and the leak this row exists for would be invisible — a vacuous
// oracle.  `runAotChecked` instruments the generated code with the
// AddressSanitizer and runs it under LeakSanitizer, so the leak surfaces as a
// report in the diagnostics (and `ran == false`).
BEZEL_TEST(static_init_7635,
           raising_initializer_does_not_leak_the_callers_owned_argument) {
    const JitResult r = runAotChecked(
        "module M;\n"
        "class Cell\n"
        "  public val: int;\n"
        "  public constructor(v: int)\n"
        "    val := v;\n"
        "  end constructor;\n"
        "end Cell;\n"
        "class G<T>\n"
        "  public static readonly X: int := Helper.Boom();\n"
        "  public static method Take(owned c: Cell): int\n"
        "    Console.WriteLine(\"body\");\n"
        "    return X;\n"
        "  end Take;\n"
        "end G;\n"
        "class Helper\n"
        "  public static method Boom(): int\n"
        "    Console.WriteLine(\"init\");\n"
        "    throw new Exception(\"boom\");\n"
        "  end Boom;\n"
        "end Helper;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var c := new Cell(i);\n"
        "      try\n"
        "        _ := G<int>.Take(move c);\n"
        "      catch Exception =>\n"
        "        Console.WriteLine(\"caught\");\n"
        "      end;\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectClean(r, "init\n" + repeated("caught", 200));
}

// The OWNING-CHOICE twin of the row above, with the argument an INLINE owned
// temporary (rev-m07 round 2, finding 1 — BLOCKING).
//
// The #7538 call-site sweep (`markMoveOnlyChoiceArgsMovedFrom`) zero-stores
// the caller's owning-choice argument at the call site.  The round-2 cut of
// this fix ALSO hoisted the per-instantiation `ensureinit` into that sweep,
// ahead of the zero-store, so a RAISING initializer raised in the CALLER —
// and an inline temporary (`Own.Held(new Cell(i))`) is held by no caller
// binding, so on that edge nobody disposed it.  §28.3 (v0.361): "Exceptions
// therefore do not produce leaks."
//
// MEASURED (rev-m07 round 2, `r2_leak_choice_raise_200`):
//   * base:              "body" / "init" / "caught" — NO leak (the raise
//                        happened inside the callee's body, after its root
//                        scope enrolled the `owned` parameter);
//   * round-2 cut:       "init" / "caught" x200, 3200 bytes leaked in 200
//                        allocations — the call-site hoist raised in the
//                        caller, before the callee's root scope existed;
//   * this fix:          "init" / "caught" x200, NO leak — the guard runs
//                        only in the callee's root scope, after the scope
//                        enrolled `src`, so the callee disposes it.
//
// RED on the base (stdout: the body runs before the initializer) and RED on
// the round-2 cut (the leak); GREEN only with the call-site hoist removed.
// `runAotChecked` for the same reason as the row above: `runAot` turns
// LeakSanitizer off.
BEZEL_TEST(static_init_7635,
           raising_initializer_does_not_leak_an_inline_owning_choice_argument) {
    const JitResult r = runAotChecked(
        "module M;\n"
        "class Cell\n"
        "  public val: int;\n"
        "  public constructor(v: int)\n"
        "    val := v;\n"
        "  end constructor;\n"
        "end Cell;\n"
        "choice Own\n"
        "  Held(owned r: Cell),\n"
        "  Empty;\n"
        "end Own;\n"
        "class G<T>\n"
        "  public static readonly X: int := Helper.Boom();\n"
        "  public static method Take(owned src: Own): int\n"
        "    Console.WriteLine(\"body\");\n"
        "    return X;\n"
        "  end Take;\n"
        "end G;\n"
        "class Helper\n"
        "  public static method Boom(): int\n"
        "    Console.WriteLine(\"init\");\n"
        "    throw new Exception(\"boom\");\n"
        "  end Boom;\n"
        "end Helper;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        _ := G<int>.Take(Own.Held(new Cell(i)));\n"
        "      catch Exception =>\n"
        "        Console.WriteLine(\"caught\");\n"
        "      end;\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectClean(r, "init\n" + repeated("caught", 200));
}
