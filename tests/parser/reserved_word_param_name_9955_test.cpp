// Regression tests for issue #9955 — a RESERVED WORD used as a PARAMETER
// NAME must yield ONE diagnostic, AT the word, with no cascade.
//
// §1.4 (v0.361): "Reserved words may not be used as identifiers, except for
// the contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out`, `ref` and `owned`
// among the unconditionally reserved words, and A.4's
// `Param ::= ParamModifiers? Identifier ":" Type` admits only an Identifier in
// the name slot.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0): the parameter-MODIFIER branch
// swallowed the word (A.4's ParamModifiers are `ref` / `out owned?` /
// `owned`), so the name slot was left empty, the ':' that A.4's
// `Identifier ":" Type` requires was read as the name, and the diagnostic
// pointed at THAT ':' — "expected parameter name" — while every use of the
// name in the body cascaded behind it ("expected expression"). The issue's
// repro produced TWO error lines; the ergonomics study's own program
// (t31-pipeline v1, task t31) produced FIVE.
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the word the author wrote, not the ':' behind it), and the ABSENCE of the
// cascade text.

#include <cstddef>
#include <cstdint>
#include <string>

#include "support/Diagnostic.hpp"     // DiagnosticEngine — the rows' oracle
#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"    // runAot — the real bezelc AOT oracle
#include "support/parse_support.hpp"  // parseAll — the per-diagnostic oracle
#include "test_harness.hpp"

using bezel::test::parseAll;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// The issue's repro, verbatim. The `out` parameter is on line 4 and the word
// `out` sits at column 27 of that line; the body's use of the name is on
// line 5.
const char* kIssueRepro =
    "module Probe.OutName;\n"
    "\n"
    "public class Program\n"
    "  private static method P(out: string)\n"
    "    Console.WriteLine(out);\n"
    "  end P;\n"
    "\n"
    "  public static method Main()\n"
    "    P(\"x\");\n"
    "  end Main;\n"
    "end Program;\n";

// The ergonomics study's program for this friction (F077 / task
// t31-pipeline), version 1 — the shape the issue quotes: an `out` parameter
// whose name the body then uses.
const char* kStudyProgram =
    "module Concurrency.Pipeline;\n"
    "\n"
    "import System.Threading;\n"
    "\n"
    "public class Program\n"
    "  private static async method Produce(out: ChannelSender<string>): Task\n"
    "    for var w in \"alpha beta gamma\".Split(' ') do\n"
    "      await out.SendAsync(w);\n"
    "    end;\n"
    "  end Produce;\n"
    "\n"
    "  public static async method Main(): Task\n"
    "    using var words := new Channel<string>();\n"
    "    using var upper := new Channel<string>();\n"
    "    await using var scope := new TaskScope();\n"
    "    var s1 := words.NewSender();\n"
    "    scope.Spawn(async lambda() => do\n"
    "      await Produce(move s1);\n"
    "    end);\n"
    "    var n := 0;\n"
    "    await scope.Join();\n"
    "    Console.WriteLine($\"done {n}\");\n"
    "  end Main;\n"
    "end Program;\n";

// The diagnostic the declaration must carry, byte for byte.
const char* kExpectedOut =
    "`out` is a reserved word and cannot be a parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeParamName = "expected parameter name";
const char* kCascadeExpression = "expected expression";

// True iff some diagnostic carries `needle`.
bool hasDiagnosticContaining(const bezel::DiagnosticEngine& engine,
                             const std::string& needle) {
    for (const auto& d : engine.diagnostics()) {
        if (d.message.find(needle) != std::string::npos) return true;
    }
    return false;
}

// The number of non-empty lines in the captured compiler stderr. The driver
// renders each diagnostic as "path:line:col: message" and prints NOTHING else
// (Driver.cpp's renderDiagnostic), so this is the diagnostic count.
std::size_t countDiagnosticLines(const std::string& blob) {
    std::size_t count = 0;
    std::size_t pos = 0;
    while (pos < blob.size()) {
        std::size_t eol = blob.find('\n', pos);
        if (eol == std::string::npos) eol = blob.size();
        if (eol > pos) ++count;
        pos = eol + 1;
    }
    return count;
}

}  // namespace

// §1.4 / Appendix B.1 / A.4: a reserved word in the parameter-name slot is
// ONE diagnostic, AT the word — pinned on the real AOT path (runAot).
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
BEZEL_TEST(reserved_word_param_name_9955,
           reserved_word_parameter_name_one_diagnostic_at_the_word_spec_1_4) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOut));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    // ONE diagnostic — the declaration's. The base produced TWO (the
    // mis-pointed "expected parameter name" plus the body's "expected
    // expression").
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOut) != std::string::npos);
    // The cascade is gone: neither follow-on error may appear.
    BEZEL_EXPECT_TRUE(blob.find(kCascadeParamName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// The same defect seen in the ergonomics study's own program (F077 / task
// t31-pipeline): five error lines before the fix, one after.
BEZEL_TEST(reserved_word_param_name_9955,
           study_program_t31_one_diagnostic_no_cascade_spec_1_4) {
    auto r = runAot(kStudyProgram);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOut));
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOut) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeParamName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// The per-diagnostic oracle (the neighbouring #2090 row's style): the error
// COUNT, the exact TEXT, and the LOCATION — the word the author wrote.
//
// Pre-fix this program produced two errors, the first at the ':' behind the
// word ("expected parameter name") and the second at the body's use
// ("expected expression"); post-fix it produces one, at the word.
BEZEL_TEST(reserved_word_param_name_9955,
           reserved_word_parameter_name_is_located_at_the_word_spec_1_4) {
    auto r = parseAll(kIssueRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedOut));
    // Line 4, column 27 — the `out` token. Pre-fix the diagnostic pointed at
    // line 4, column 30 (the ':' behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{27});
}
