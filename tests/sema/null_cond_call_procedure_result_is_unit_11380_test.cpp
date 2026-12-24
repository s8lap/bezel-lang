// Regression test for issue #11380 -- a null-conditional INVOCATION
// (`?(args)`) over a PROCEDURE-TYPED callee was typed `()?`, so it drew the
// §21.9 discarded-result warning and could not bind a `()`-typed target.
//
// THE DEFECT.
//
//   spec §7.6 (v0.377), verbatim: "The result type is nullable (or `()` for
//   procedure-typed values)."
//
//   The compiler lifted the callee's declared result to its nullable form
//   UNCONDITIONALLY, so `h?("x");` over an `h: ((string) -> ())?` was typed
//   `()?` — a non-`()` type. Two consequences, both measured on the base:
//
//     1. the §21.9 discarded-result warning fired on a statement §7.6 has
//        always excluded ("Method calls returning `()` ... no warning is
//        emitted for these");
//     2. `var u: () := h?("x");` was REFUSED — "the initializer for `u` is
//        nullable but the target type is non-nullable (§7)" — although the
//        result is `()`.
//
//   The `?.` MEMBER twin (`user?.Log("x");`) already answered `()` — §7.5
//   (v0.377, ruling at #11380) takes over §7.6's words: "Where the last
//   member of a `?.` chain has the result `()`, the chain has the type `()`"
//   — so the two spellings of ONE rule disagreed.
//
// WHAT IS NOT CHANGED:
//
//   * a VALUE-returning callee is still lifted: `f?(1);` over an
//     `f: ((int) -> int)?` is `int?`, and §21.9's warning still fires;
//   * a callee whose DECLARED result is `()?` keeps its type — §7.6's clause
//     reads the declared result, and `()?` is not `()`;
//   * a null receiver still skips the call AND its arguments (§7.5);
//   * the `?.` member spelling is unchanged.
//
// THE ORACLE.
//
//   Row 1 is a COMPILE-THE-PROGRAM row: the `()`-typed binding is legal only
//   when the result is `()`, so the program is REFUSED on the base and
//   ACCEPTED with the fix. It then RUNS and prints, so the row is not a
//   "did it compile" check.
//
//   Row 2 is a WARNING row. `runAot` fills `JitResult::diagnostics` only on a
//   REJECT (the child's stderr is discarded on the success path —
//   tests/support/aot_support.hpp), so the warning is observed through a
//   program that is rejected for an UNRELATED reason: the rejected program's
//   stderr carries the warnings too, and the row reads the line numbers out
//   of it. The rejection itself is pinned with a REAL source location and
//   with its own wording (`failedAtCompileTimeWithRealLocation` +
//   `diagnosticMessageContains`, tests/support/aot_result_asserts.hpp), not
//   with a bare `!r.ran` — a bare one cannot tell a genuine rejection from a
//   compiler crash, a runtime signal, a timeout, or an ASan report (#3892).
//   The row is bounded from BOTH sides — the procedure-typed callee must NOT
//   warn, and the value-returning callee MUST — so it cannot pass by a
//   compiler that warns nowhere.
//
//   The CONTROL for the second spelling (§7.5, the `?.` MEMBER twin) is NOT a
//   row here: it is green on the base, so it pins nothing as a gtest row. It
//   is pinned by the lit row `null_cond_call_procedure_result_is_unit_11380`
//   (its second MUST-NOT-WARN leg) and it is a conformance-corpus candidate,
//   named in the handback.
//
// Cite: spec §7.5 / §7.6 (v0.377, ruling at #11380), §4.7 (v0.377),
// §21.9 (v0.377).

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"  // runAot / JitResult
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The unused-result warning's text (§21.9). Quoted in full so a reworded
// remedy list does not silently un-pin the row.
constexpr const char* kUnusedResultWarning =
    "warning: the result of this expression statement is unused";

// The 1-based source line of a diagnostic line of the form
// `<path>:<line>:<col>: warning: <message>`, or -1 if `text` is not in that
// form.
//
// The compiler renders one diagnostic per line as
// `<path>:<line>:<col>: <severity>: <message>`, and the rejected program's
// whole stderr arrives as ONE diagnostic's message — so the lines are split
// out and the source line is read back out of the rendered prefix.
int sourceLineOf(const std::string& text) {
    const std::size_t sev = text.rfind(": warning: ");
    if (sev == std::string::npos) return -1;
    const std::string prefix = text.substr(0, sev);
    std::size_t p = prefix.size();
    while (p > 0 && (prefix[p - 1] == ':' || prefix[p - 1] == ' ')) --p;
    std::size_t c0 = p;
    while (c0 > 0 && std::isdigit(static_cast<unsigned char>(prefix[c0 - 1])))
        --c0;
    if (c0 == p) return -1;                   // no column
    if (c0 == 0 || prefix[c0 - 1] != ':') return -1;
    const std::size_t l1 = c0 - 1;
    std::size_t l0 = l1;
    while (l0 > 0 && std::isdigit(static_cast<unsigned char>(prefix[l0 - 1])))
        --l0;
    if (l0 == l1) return -1;                  // no line
    return std::stoi(prefix.substr(l0, l1 - l0));
}

// The 1-based source line of every diagnostic line of `text` that carries
// `needle`.
std::vector<int> linesOfDiagnostics(const std::string& text,
                                    const std::string& needle) {
    std::vector<int> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t nl = text.find('\n', start);
        const std::string line = text.substr(
            start, nl == std::string::npos ? std::string::npos : nl - start);
        if (line.find(needle) != std::string::npos) {
            const int ln = sourceLineOf(line);
            if (ln > 0) out.push_back(ln);
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return out;
}

// The 1-based source line of the line of `src` that contains `marker`.
int lineOfSource(const std::string& src, const std::string& marker) {
    std::size_t at = src.find(marker);
    if (at == std::string::npos) return -1;
    int line = 1;
    for (std::size_t i = 0; i < at; ++i)
        if (src[i] == '\n') ++line;
    return line;
}

// Every diagnostic line of a rejected program, joined — the rejected
// program's whole stderr, which carries the warnings too.
std::string rejectedStderr(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message;
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 -- the result of a procedure-typed callee is `()`, so it binds a
// `()`-typed target (§7.6).
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_null_cond_call_procedure_result_is_unit_11380,
           procedure_typed_callee_result_binds_a_unit_target) {
    JitResult r = runAot(
        "module M11380A; "
        "public class Program "
        "  public static method Main(): int "
        "    var h: ((string) -> ())? := null; "
        "    var u: () := h?(\"x\"); "
        "    Console.WriteLine(\"done\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("done\n"));
}

// ---------------------------------------------------------------------------
// Row 2 -- the §21.9 warning: the procedure-typed callee draws none, and the
// value-returning callee still draws one (§7.6 / §21.9).
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_null_cond_call_procedure_result_is_unit_11380,
           procedure_typed_callee_draws_no_discarded_result_warning) {
    // The program is rejected on purpose — the `var bad: int := "..."`
    // initializer is not convertible (§5.1) — so that the compiler's stderr
    // (warnings included) is observable through the reject path.
    const std::string src =
        "module M11380B;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var h: ((string) -> ())? := null;\n"
        "    h?(\"x\");\n"
        "    var f: ((int) -> int)? := null;\n"
        "    f?(1);\n"
        "    var bad: int := \"not an int\";\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = runAot(src);
    // The program is REJECTED AT COMPILE TIME, pinned with a REAL source
    // location and the rejection's own wording -- not with a bare
    // `!r.ran`, which cannot tell a genuine rejection from a compiler
    // crash, a runtime signal, a timeout, or an ASan report (#3892). The
    // row is bounded: the rejection must be the one the program asks for,
    // so the row cannot pass by an unrelated failure.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "has a type that is not implicitly convertible"));
    const std::string err = rejectedStderr(r);
    const int procLine = lineOfSource(src, "h?(\"x\");");
    const int valueLine = lineOfSource(src, "f?(1);");
    BEZEL_EXPECT_TRUE(procLine > 0);
    BEZEL_EXPECT_TRUE(valueLine > 0);
    const std::vector<int> warned =
        linesOfDiagnostics(err, kUnusedResultWarning);
    // The value-returning callee MUST warn: its result is `int?`.
    BEZEL_EXPECT_TRUE(std::find(warned.begin(), warned.end(), valueLine) !=
                      warned.end());
    // The procedure-typed callee MUST NOT warn: its result is `()`.
    BEZEL_EXPECT_TRUE(std::find(warned.begin(), warned.end(), procLine) ==
                      warned.end());
}

// ---------------------------------------------------------------------------
// The CONTROL for the SECOND SPELLING (§7.5) is NOT a row here: the `?.`
// MEMBER twin (`u?.Handle("y")`) binds a `()`-typed target on BOTH arms, so a
// row over it is green on the base and pins nothing. It is pinned by the lit
// row `null_cond_call_procedure_result_is_unit_11380.bzl` (its second
// MUST-NOT-WARN leg) and it is a conformance-corpus candidate, named in the
// handback.
// ---------------------------------------------------------------------------
