// fix #10743 / §22.12 rule 1 / §22.13 (v0.361): a GENERIC class's static
// ASYNC method ran its per-instantiation static initializer TWICE.
//
// Spec §22.12 rule 1 (v0.361): "a type's static initializer runs exactly once
// process-wide".
//
// Spec §22.13 (v0.361): "Across types, a type's static fields are initialized
// lazily on first use (§22.7 defines a type's first use: the first time any of
// its code runs or its static state is read, an instance construction, as a
// base class too, included). Once initialization begins for a type, all of its
// static fields are initialized before any of its methods can run on behalf of
// an outside observer: ..."
//
// Spec §2.8.3 rule 4 (v0.361): "each distinct instantiation has its own static
// state" — so a generic class has a PER-TYPE guard and a PER-INSTANTIATION
// guard, and they are SEPARATE once-guards.
//
// THE DEFECT.  A call to a generic class's static method is MONOMORPHIZED, and
// the specialized callee (`$spec`) runs the PER-INSTANTIATION `ensureinit` —
// the guard fix #7635 gave the SYNCHRONOUS path (`Emitter::buildSpecialized-
// MethodFn` → `pendingGenericInstInit_` → the callee's own root scope).
//
// The ASYNC path ran the PER-TYPE guard instead (`Emitter::emitAsyncMethod`:
// `emitEnsureStaticInit(ms->parent)` at the async entry), and the per-TYPE
// guard runs the TEMPLATE's initializer body — so the instantiation's
// initializer ran TWICE: once through the per-TYPE guard and once through the
// per-instantiation guard the body's own static-field access ran.
//
// MEASURED on the base (r30-c1), `objdump -dr` on the compiled objects:
//   * `bz$M.G.1$ensureinit` (the PER-TYPE guard) called `bz$G$sfinit` (the
//     TEMPLATE's initializer) from the specialized async entry
//     (`G$Run$spec`), and
//   * `bz$M.G.1$int$ensureinit` (the PER-INSTANTIATION guard) called
//     `bz$M.G.1$int$sfinit` from the specialized body
//     (`bz$async$M.G.1$Run$Resume.4`),
// so the initializer's side effect ("init") printed twice.
//
// MEASURED on the base (r30-c1), stdout:
//   * the issue's repro: "init" / "boom" / "init" / "9" / "done" — the
//     initializer printed TWICE; and
//   * the SYNCHRONOUS twin (the same class, a plain static method): "init" /
//     "boom" / "9" / "done" — ONCE.  The async path was the odd one out.
//
// The oracle is the program's EXACT stdout (never the absence of a crash): a
// program that failed to compile would satisfy a crash-only oracle.  The rows
// loop 200x so the ASan/LSan leg the suite's forced-ASan sweep turns on has a
// real run to look at; the initializer itself runs ONCE per instantiation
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
// side effect ("init"), so a row can tell WHEN it ran AND HOW MANY TIMES it
// ran; its value (9) tells WHICH cell holds it.
const char* kGenericClass =
    "class Helper\n"
    "  public static method Next(): int\n"
    "    Console.WriteLine(\"init\");\n"
    "    return 9;\n"
    "  end Next;\n"
    "end Helper;\n"
    "class G<T>\n"
    "  private static readonly _n: int := Helper.Next();\n"
    "  public static async method Run(): Task<int>\n"
    "    Console.WriteLine(\"boom\");\n"
    "    Console.WriteLine(_n);\n"
    "    return _n;\n"
    "  end Run;\n"
    "end G;\n";

// The same class, but the static method's body holds a LAMBDA that reads the
// static field.
const char* kGenericClassWithLambda =
    "class Helper\n"
    "  public static method Next(): int\n"
    "    Console.WriteLine(\"init\");\n"
    "    return 9;\n"
    "  end Next;\n"
    "end Helper;\n"
    "class G<T>\n"
    "  private static readonly _n: int := Helper.Next();\n"
    "  public static async method Run(): Task<int>\n"
    "    var f := lambda(): int => _n;\n"
    "    Console.WriteLine(\"boom\");\n"
    "    Console.WriteLine(f());\n"
    "    return f();\n"
    "  end Run;\n"
    "end G;\n";

// The same class, but the static field is a `readonly string` — a
// runtime-managed value (§28.9), so the row also exercises the string's own
// lifetime under the sanitizer.
const char* kGenericClassWithStringField =
    "class Helper\n"
    "  public static method Next(): string\n"
    "    Console.WriteLine(\"init\");\n"
    "    return \"hello\";\n"
    "  end Next;\n"
    "end Helper;\n"
    "class G<T>\n"
    "  private static readonly _s: string := Helper.Next();\n"
    "  public static async method Run(): Task<int>\n"
    "    Console.WriteLine(\"boom\");\n"
    "    Console.WriteLine(_s);\n"
    "    return 0;\n"
    "  end Run;\n"
    "end G;\n";

}  // namespace

// The issue's shape: a generic class's ASYNC static method, whose body reads
// the instantiation's static field.
//
// §22.12 rule 1 (v0.361): the instantiation's static initializer runs exactly
// once, so "init" is printed ONCE — not once per guard.
//
// RED on the base: the program printed "init" / "boom" / "init" / "9" (the
// per-TYPE guard at the async entry ran the TEMPLATE's initializer, and the
// body's static-field access ran the PER-INSTANTIATION one), so the exact
// stdout oracle fails.
BEZEL_TEST(static_init_10743,
           async_static_method_runs_the_instantiation_initializer_once) {
    const JitResult r = runAot(
        std::string("module M;\n") + kGenericClass +
        "class Program\n"
        "  public static async method Main(): Task<int>\n"
        "    for var i in 0..<200 do\n"
        "      _ := await G<int>.Run();\n"
        "    end for;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, "init\n" + repeated("boom\n9", 200) + "done\n");
}

// The LAMBDA twin: the static field is read from inside a lambda the static
// method holds.  The lambda's own read is a static-FIELD access, so it runs
// the per-instantiation guard too — and with the per-TYPE guard still at the
// async entry, the initializer printed twice.
//
// RED on the base for the same reason as the row above.
BEZEL_TEST(static_init_10743,
           async_static_method_holding_a_lambda_runs_the_initializer_once) {
    const JitResult r = runAot(
        std::string("module M;\n") + kGenericClassWithLambda +
        "class Program\n"
        "  public static async method Main(): Task<int>\n"
        "    for var i in 0..<200 do\n"
        "      _ := await G<int>.Run();\n"
        "    end for;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, "init\n" + repeated("boom\n9", 200) + "done\n");
}

// The TWO-INSTANTIATION row: `G<int>` and `G<string>` are two distinct
// instantiations, each with its OWN static state (§2.8.3 rule 4), so each
// runs its OWN initializer — exactly ONCE each (§22.12 rule 1).  The two
// "init" lines are therefore expected, and exactly two of them are.
//
// RED on the base: the program printed "init" FOUR times (once per guard per
// instantiation).
BEZEL_TEST(static_init_10743,
           two_instantiations_each_run_their_own_initializer_once) {
    const JitResult r = runAot(
        std::string("module M;\n") + kGenericClass +
        "class Program\n"
        "  public static async method Main(): Task<int>\n"
        "    for var i in 0..<100 do\n"
        "      _ := await G<int>.Run();\n"
        "      _ := await G<string>.Run();\n"
        "    end for;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, "init\nboom\n9\ninit\n" + repeated("boom\n9", 199) +
                      "done\n");
}

// The STRING-FIELD row: the instantiation's static field is a `readonly
// string` — a runtime-managed value (§28.9), so the row also exercises the
// string's lifetime under the sanitizer.
//
// The runner is `runAotChecked`, NOT `runAot`: `runAot` runs the program with
// `ASAN_OPTIONS=detect_leaks=0` (the #1822 sweep), so LeakSanitizer never
// reports and a leak would be invisible — a vacuous oracle.  `runAotChecked`
// instruments the generated code with the AddressSanitizer and runs it under
// LeakSanitizer.
//
// RED on the base for the same reason as the row above (the initializer
// printed twice).
BEZEL_TEST(static_init_10743,
           static_readonly_string_field_runs_the_initializer_once) {
    const JitResult r = runAotChecked(
        std::string("module M;\n") + kGenericClassWithStringField +
        "class Program\n"
        "  public static async method Main(): Task<int>\n"
        "    for var i in 0..<200 do\n"
        "      _ := await G<int>.Run();\n"
        "    end for;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, "init\n" + repeated("boom\nhello", 200) + "done\n");
}
