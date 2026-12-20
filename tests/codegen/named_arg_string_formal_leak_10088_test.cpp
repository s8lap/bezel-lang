// Regression tests for issue #10088 — a named `string` local passed to a
// method as a NAMED ARGUMENT (`f(t := 1, s := p)`) leaks one string per
// call: the escape walk paired the argument with the callee's formal by the
// argument's WRITTEN POSITION, so the argument that binds the `string` formal
// was compared against the formal at its own written index, the relaxation
// that admits a plain `string` formal as a CALL-BOUNDED BORROW never fired,
// and the argument was read as an ESCAPE — so the caller's scope-end release
// never armed and the local's +1 leaked. The same call written POSITIONALLY
// (`f(p, 1)`) is clean.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §22.5 (v0.363) *Optional parameters and named arguments*:
//     "Named arguments may appear in any order after positional arguments.
//     Each supplied argument binds exactly one parameter" — and the argument
//     binds the parameter it NAMES, whatever its written position. So the
//     binding of `s := p` is the formal named `s`, NOT the formal at the
//     argument's written position.
//   * spec §28.3 (v0.363) *The potential source set*: "`owned` parameters are
//     never sources — they are consumed into the callee and die there", so a
//     PLAIN parameter is one: the caller's reference survives the call, and
//     the caller's scope-end release stays armed.
//   * spec §28.9 (v0.363): a `string` is runtime-managed — its lifetime is
//     managed by the runtime and the caller's own binding releases it at its
//     scope end.
//   * spec §14.1 (v0.363): an instantiation of a generic declaration is "the
//     constructed type or constructed member obtained by substituting type
//     arguments for its type parameters" — so a `T` formal bound to `string`
//     is an ordinary `string` parameter at that instantiation, and the
//     argument accounting of the generic call path matches the non-generic
//     twin's.
//
// THE DEFECT. `StringEscapeWalker::walkCallArgs` (src/codegen/
// LlvmBackend_Setup.cpp) gated its call-bounded-borrow relaxation on
// `a.name.empty()` and read the callee's formal at the argument's WRITTEN
// index. A NAMED argument therefore never reached the relaxation at all, and
// the generic-binding reader (`calleeTypeParamBindingAtCall`) paired the
// callee's own type parameter with the argument at the formal's index rather
// than with the argument that BINDS that formal.
//
// MEASURED on the base (r30-c1), 200 iterations under ASan/LSan:
//   * the non-generic callee `Get(s: string, t: int)` — LEAK 7290 B / 400
//     allocations;
//   * the generic twin `Get<T>(s: T, t: int)` — LEAK 7290 B / 400;
//   * the POSITIONAL spelling of the same call — clean.
//
// THE LEAK ROWS ARE ON `runAotChecked` (the generated code is ASan/LSan
// instrumented, so a leak flips the exit code to 99 and the report text
// carries "LeakSanitizer") — per tests/README.md, a row whose subject is a
// leak must be on the checked oracle, because `runAot` does not leak-check.
//
// The boundary control below is the shape that must never become a
// use-after-free: a named argument at an `Object`/interface formal that the
// callee STORES. It is green on the base (the conservative ESCAPE) and turns
// RED under the plausible wrong fix "release every named-argument string",
// which freed the string under the slot (the #8307 shape).

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    return text;
}

// The leak check: the program must run to completion, print `expected`, and
// report no LeakSanitizer / AddressSanitizer finding.
void expectNoLeak(const std::string& program, const std::string& expected) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The MUST-NOT-BE-A-USE-AFTER-FREE check: LeakSanitizer is off (a leak is
// tolerated and NOT pinned — the `Object` slot's +1 has no sound discharge),
// the generated-code AddressSanitizer is on, so a use-after-free aborts the
// program and the exit code and the stdout both change.
void expectNoUseAfterFree(const std::string& program,
                          const std::string& expected) {
    auto r = runAotCheckedLenient(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// The standard caller: a `string` local `p` built per iteration and passed
// to the callee by `call`; the expected stdout is the sum of the 200 lengths
// of "p0" … "p199" (690) plus whatever `call` adds.
std::string callerProgram(const std::string& method, const std::string& call) {
    return
        "module M;\n"
        "class Program\n"
        "  " + method + "\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + " + call + ";\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// The issue's own shape, and the generic twin of it: the argument is bound to
// the formal it NAMES (§22.5), whatever its written position.
//
// RED without the fix: 7290 B / 400 allocations leaked over 200 iterations
// (both the non-generic callee and the generic twin).
BEZEL_TEST(codegen_named_arg_string_formal_leak_10088,
           named_arg_string_formal_is_released_at_its_scope_end) {
    // per §22.5, §28.3, §28.9 (v0.363): the plain `string` formal, bound by
    // NAME. The argument is a call-bounded borrow, so the caller's local is
    // released at its scope end exactly as at the positional spelling.
    expectNoLeak(callerProgram(
                     "public static method Get(s: string, t: int): int => s.Length;",
                     "Get(t := 1, s := p)"),
                 "690\n");
    // The generic twin: a formal declared at the callee's own `T`, bound to
    // `string` at THIS call by the INFERENCE (§14.5) — the argument that
    // binds that formal is the one that names it.
    expectNoLeak(callerProgram(
                     "public static method Get<T>(s: T, t: int): int => $\"{s}\".Length;",
                     "Get(t := 1, s := p)"),
                 "690\n");
    // The same generic twin at an EXPLICIT type argument (§14.1).
    expectNoLeak(callerProgram(
                     "public static method Get<T>(s: T, t: int): int => $\"{s}\".Length;",
                     "Get<string>(t := 1, s := p)"),
                 "690\n");
}

// The MUST-NOT-DOUBLE-FREE shape: the string local is still USED after the
// call that takes it. A fix that released the string at the CALL (instead of
// at the local's scope end) would read it freed; a fix that released it twice
// would abort with "refcount over-release (string)".
//
// RED without the fix for the same reason as the row above (the leak); the
// point of the row is that it stays GREEN with the fix.
BEZEL_TEST(codegen_named_arg_string_formal_leak_10088,
           named_arg_string_formal_is_still_usable_after_the_call) {
    expectNoLeak(callerProgram(
                     "public static method Get(s: string, t: int): int => s.Length;",
                     "Get(t := 1, s := p) + p.Length"),
                 "1380\n");
    expectNoLeak(callerProgram(
                     "public static method Get<T>(s: T, t: int): int => $\"{s}\".Length;",
                     "Get(t := 1, s := p) + p.Length"),
                 "1380\n");
}

// BOUNDARY CONTROL (green on the base): a named argument at an
// `Object`/interface formal that the callee STORES must never become a
// use-after-free. On the base this is the conservative ESCAPE (the caller's
// release stays unarmed, and the field's +1 is the documented residual
// leak); the row runs with LeakSanitizer off, so a leak or a clean run passes
// but a crash or a heap-use-after-free fails, and the exact stdout is
// pinned. It turns RED under the plausible wrong fix "release every
// named-argument string argument", which freed the string under the slot
// (the #8307 shape).
BEZEL_TEST(codegen_named_arg_string_formal_leak_10088,
           named_arg_object_formal_stored_by_callee_is_not_a_use_after_free) {
    // per §28.9, §28.3, §17.4 (v0.363): a string that reaches an
    // `Object`-typed field through an `Object`-typed SOURCE is stored raw —
    // the source is not statically a `string`, so the store takes no
    // reference of its own. Releasing the caller's string then frees it
    // under the field.
    expectNoUseAfterFree(
        "module M;\n"
        "public class Holder\n"
        "  public O: Object := \"\";\n"
        "  public method Put(o: Object)\n"
        "    this.O := o;\n"
        "  end Put;\n"
        "end Holder;\n"
        "class Program\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var h := new Holder();\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      h.Put(o := p);\n"
        "      acc := acc + p.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "690\n");
}
