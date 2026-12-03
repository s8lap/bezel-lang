// fix #10102 — a catch-arm body that is a COMPOUND statement (`if` / `while` /
// `for` / `try`) is REJECTED with a 30-plus-line diagnostic cascade, while the
// `case`-arm twin is admitted.
//
// THE SPEC. Appendix A.7 (v0.361):
//
//     CatchArm ::= CatchPattern ("when" Expression)? "=>" ArmBody
//     ArmBody  ::= Expression
//                | Statement      /* valid only in a CaseStmt (A.6)
//                                 or in a catch arm; reads as a single
//                                 statement whose terminating `;` ends the
//                                 arm body, the same as `do Statement end` */
//                | "do" Statement* "end"
//
// The `Statement` alternative is ANY statement — it is not a keyword subset —
// and §31.2.2 says the same in prose: "A catch arm's body uses the same shape
// as a `case` arm body (§19.2). Three forms are valid (catch arms are always
// statement-position, so all three apply): … **A single statement**:
// `=> Log(ex);` ends with the statement's `;`."
//
// THE DEFECT. The catch arm's ArmBody dispatch read a KEYWORD SUBSET
// (`return` / `var` / `const` / `yield` / `break` / `continue` / `using` /
// `await`), so a compound-statement body fell to the EXPRESSION-leading path,
// where `parseExpression` cannot read the keyword — and the parser then
// walked the rest of the file as if the keyword belonged to the enclosing
// `try` statement. MEASURED on r30-c1: 35 diagnostic lines for one legal
// program (`catch E => if … end if;`), 30 for the `while` form and 32 for the
// `try` form, while the `case`-arm twin of the same shape drew NONE. That is
// the wrong-lines symptom the `campaign:diagnostics-ergonomics` work is
// about, on a program the grammar ADMITS.
//
// THE FIX is in the parser's arm-body dispatch only (`src/parser/`):
// `Parser::atArmBodyStatementStart()` — one helper — answers "does a
// STATEMENT start here?", and BOTH arm bodies (`parseCaseStmtArm` and the
// catch-arm path) dispatch on it. §31.2.2 requires the two arms to admit the
// SAME ArmBody forms, so the two surfaces are now one.
//
// THE ORACLE is `runAotChecked` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec) with the GENERATED code
// under AddressSanitizer. Each row's PROGRAM loops 200 times, so a leak on the
// catch-arm path is not a one-shot accident the sanitizer's noise can hide
// (CLAUDE.md, *Test and oracle rules*), and each row asserts the program's own
// stdout and exit code, so a row whose program silently did the wrong thing
// fails rather than passing on "it ran". Each row also asserts
// LeakSanitizer counted nothing.
//
// SEVEN rows: one per compound-statement form (`if`, `while`, `for`, `try`)
// with the catch arm TAKEN, the issue's literal repro, one row mixing a
// compound-statement arm with an EXPRESSION arm in the same catch block, and
// one row pinning that the compound body is TYPE-CHECKED (§5.1) and not
// merely parsed.
//
// PRE-FIX, EVERY ROW BELOW IS RED: the program does not parse, so it never
// runs (`r.ran` is false and the exit code is not 0) — or, for the type-error
// row, the program draws 35 diagnostic lines instead of the one §5.1
// diagnostic.
//
// THE ADMITTING TWINS — the `case`-arm form of the same shape, and the catch
// arm's expression body — were already admitted before the fix, so they are
// NOT gtest rows (a row that is green on the base pins nothing): they are in
// the lane's `corpus-candidates/` directory with the spec sentence that
// decides them.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"   // checkedToolchainSkipped
#include "support/aot_support.hpp"           // runAotChecked — the real AOT path
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAotChecked;

namespace {

// The compiler's diagnostics, as one text blob.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The program ran, produced the exact expected output, and leaked nothing.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The number of iterations every row's program loops (the leak-repro window:
// CLAUDE.md, "one-shot leak repros (loop 50–500×)").
constexpr int kIterations = 200;

// ── ROW 1's PROGRAM — the ISSUE'S LITERAL REPRO ────────────────────────────
//
// Issue #10102's own repro, with its CATCH ARM character for character:
//
//     catch ArgumentException
//       => if n > 0 then
//            return 2;
//          end if;
//
// (the `Main` method is wrapped in the 200-iteration leak-repro loop every
// row uses, so the row prints "200" — the issue's program prints "1" once.)
//
// The `try` body returns 1, so the catch arm is NOT taken at runtime. The
// point of this row is the ADMISSION: before the fix this program drew 35
// diagnostic lines and never compiled.
const char* kIssueRepro = R"BZL(module Probe.CatchArmIf;

public class Program
  private static method F(n: int): int
    try
      return 1;
    catch ArgumentException
      => if n > 0 then
           return 2;
         end if;
    end try;
    return 0;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F(1);
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 2's PROGRAM — the `if` body, with the catch arm TAKEN ───────────────
//
// The same shape as the issue's repro, but the `try` body THROWS, so the
// catch arm's compound body really runs: every call returns 2, so 200 calls
// sum to 400. A program whose catch arm did not run would abort with the
// uncaught exception (no output, non-zero exit) or print a different total.
const char* kCatchArmIfBody = R"BZL(module Probe.CatchArmIfRun;

public class Program
  private static method F(n: int): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => if n > 0 then
           return 2;
         end if;
    end try;
    return 0;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F(1);
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 3's PROGRAM — the `while` body ─────────────────────────────────────
//
// The catch arm's body is a `while` statement; it counts 3 down and the
// method returns the count, so 200 calls sum to 600.
const char* kCatchArmWhileBody = R"BZL(module Probe.CatchArmWhileRun;

public class Program
  private static method F(n: int): int
    var r := 0;
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => while n > 0 do
           n := n - 1;
           r := r + 1;
         end while;
    end try;
    return r;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F(3);
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 4's PROGRAM — the `for` body ───────────────────────────────────────
//
// The catch arm's body is a `for` statement over `0..n`; the range is
// INCLUSIVE (§21.4), so F(3) counts 4 and 200 calls sum to 800.
const char* kCatchArmForBody = R"BZL(module Probe.CatchArmForRun;

public class Program
  private static method F(n: int): int
    var r := 0;
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => for var i in 0..n do
           r := r + 1;
         end for;
    end try;
    return r;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F(3);
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 5's PROGRAM — the `try` body ───────────────────────────────────────
//
// The catch arm's body is a `try` statement with its own catch arm; the
// inner arm is not reached, so the count is 1 per call and 200 calls sum
// to 200.
const char* kCatchArmTryBody = R"BZL(module Probe.CatchArmTryRun;

public class Program
  private static method F(n: int): int
    var r := 0;
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => try
           r := r + 1;
         catch ArgumentException
           => r := 99;
         end try;
    end try;
    return r;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F(1);
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 6's PROGRAM — a compound-body arm MIXED with an expression arm ─────
//
// One catch block, two arms: the FIRST arm's body is an EXPRESSION (the
// expression form of ArmBody, §31.2.2) and the SECOND arm's body is a
// COMPOUND STATEMENT. `FA` throws the exception the first arm matches (so the
// expression arm runs and prints "e"); `FB` throws the one the second arm
// matches (so the compound-body arm runs and returns 5). The two arms sit in
// the SAME block, so the row proves the mixed block is admitted and that each
// arm's own shape is taken.
const char* kCatchArmMixedBodies = R"BZL(module Probe.CatchArmMixed;

public class Program
  private static method FA(): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => Console.Write("e"),
      InvalidOperationException => if 1 > 0 then
                                    return 5;
                                  end if;
    end try;
    return 0;
  end FA;

  private static method FB(): int
    try
      throw new InvalidOperationException("boom");
    catch ArgumentException
      => Console.Write("e"),
      InvalidOperationException => if 1 > 0 then
                                    return 5;
                                  end if;
    end try;
    return 0;
  end FB;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + FA();
      total := total + FB();
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// The mixed row's expected stdout: one "e" per iteration (the expression
// arm's body), then the total (200 x 5 from the compound-body arm).
std::string mixedExpectedStdout() {
    std::string out;
    for (int i = 0; i < kIterations; ++i) out += 'e';
    out += "1000\n";
    return out;
}

// ── ROW 7's PROGRAM — a TYPE ERROR inside the compound body ────────────────
//
// The catch arm's body is a COMPOUND STATEMENT whose body carries a type
// error: `var s: int := "not an int";` (§5.1). A.7's ArmBody `Statement`
// alternative is ANY statement, so the statements inside it carry their own
// obligations — the compound body is not merely PARSED, it is TYPE-CHECKED.
const char* kTypeErrorInCatchArmBody = R"BZL(module Probe.CatchArmTypeError;

public class Program
  private static method F(n: int): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => if n > 0 then
           var s: int := "not an int";
           _ := s;
         end if;
    end try;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)}");
  end Main;
end Program;
)BZL";

// The AOT harness reports a compile REJECT as ONE Error diagnostic carrying
// the captured compiler output (aot_support.hpp: "on a compile/link reject …
// one Error diagnostic carrying the driver stderr"). So the COUNT of
// diagnostics is the count of diagnostic LINES in that captured output — the
// compiler prints one line per diagnostic and nothing else.
std::size_t diagnosticLineCount(const std::string& captured) {
    std::size_t lines = 0;
    std::size_t pos = 0;
    while (pos < captured.size()) {
        const std::size_t nl = captured.find('\n', pos);
        const std::string line = captured.substr(
            pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty()) ++lines;
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lines;
}

}  // namespace

// ── ROW 1 ───────────────────────────────────────────────────────────────────
//
// A.7 ArmBody's `Statement` alternative, in a catch arm: the issue's LITERAL
// repro, admitted. §31.2.2: "A catch arm's body uses the same shape as a
// `case` arm body (§19.2) … A single statement: `=> Log(ex);` ends with the
// statement's `;`."
//
// RED on r30-c1: the program drew 35 diagnostic lines and never compiled.
BEZEL_TEST(parser_catch_arm_10102,
           issue_repro_compound_statement_body_is_admitted_spec_31_2_2) {
    const JitResult r = runAotChecked(kIssueRepro);
    expectClean(r, 0, std::string("200\n"));
}

// ── ROW 2 ───────────────────────────────────────────────────────────────────
//
// The same shape with the catch arm TAKEN: the `try` body throws, the
// compound-statement body runs, and every call returns 2 — so the total (400)
// is only reachable if the catch arm's `if` body really executed.
BEZEL_TEST(parser_catch_arm_10102,
           if_body_compiles_runs_and_takes_the_branch_spec_31_2_2) {
    const JitResult r = runAotChecked(kCatchArmIfBody);
    expectClean(r, 0, std::string("400\n"));
}

// ── ROW 3 ───────────────────────────────────────────────────────────────────
//
// The `while` form of the compound statement. RED on r30-c1: 30 diagnostic
// lines.
BEZEL_TEST(parser_catch_arm_10102,
           while_body_compiles_runs_and_takes_the_branch_spec_31_2_2) {
    const JitResult r = runAotChecked(kCatchArmWhileBody);
    expectClean(r, 0, std::string("600\n"));
}

// ── ROW 4 ───────────────────────────────────────────────────────────────────
//
// The `for` form of the compound statement.
BEZEL_TEST(parser_catch_arm_10102,
           for_body_compiles_runs_and_takes_the_branch_spec_31_2_2) {
    const JitResult r = runAotChecked(kCatchArmForBody);
    expectClean(r, 0, std::string("800\n"));
}

// ── ROW 5 ───────────────────────────────────────────────────────────────────
//
// The `try` form of the compound statement — the catch arm's body is itself a
// `try` statement with its own catch arm. RED on r30-c1: 32 diagnostic lines.
BEZEL_TEST(parser_catch_arm_10102,
           try_body_compiles_runs_and_takes_the_branch_spec_31_2_2) {
    const JitResult r = runAotChecked(kCatchArmTryBody);
    expectClean(r, 0, std::string("200\n"));
}

// ── ROW 6 ───────────────────────────────────────────────────────────────────
//
// A compound-statement arm MIXED with an expression arm in the same catch
// block — §31.2.2's "Three forms are valid (catch arms are always
// statement-position, so all three apply)". The row proves the mixed block
// is admitted AND that each arm's own shape is taken at runtime: the
// expression arm prints "e" 200 times and the compound-body arm contributes
// 5 per call.
BEZEL_TEST(parser_catch_arm_10102,
           compound_body_arm_mixed_with_an_expression_arm_spec_31_2_2) {
    const JitResult r = runAotChecked(kCatchArmMixedBodies);
    expectClean(r, 0, mixedExpectedStdout());
}

// ── ROW 7 ───────────────────────────────────────────────────────────────────
//
// A.7 ArmBody's `Statement` alternative is ANY statement, so the statements
// INSIDE the compound body carry their own obligations: the body is
// type-checked, and a type error inside it is reported — as ONE diagnostic,
// at the type error.
//
// This row is what makes the fix load-bearing on the SEMANTIC side: a "fix"
// that only made the parser accept the shape without type-checking the body
// would draw ZERO diagnostics here, and the row would fail.
//
// §5.1 is the rule the one diagnostic cites.
//
// RED on r30-c1: the body did not parse, so the program drew 35 diagnostic
// lines and none of them was the §5.1 type error.
BEZEL_TEST(parser_catch_arm_10102,
           compound_statement_body_is_type_checked_spec_31_2_2_5_1) {
    const JitResult r = runAotChecked(kTypeErrorInCatchArmBody);

    // REJECTED (the type error is an error), by the FRONT END (an
    // infrastructure failure leaves hasErrors() false).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§5.1"));
    if (r.diagnostics.diagnostics().empty()) return;
    const std::string captured = r.diagnostics.diagnostics().front().message;

    // ONE diagnostic for the ONE cause — the type error inside the arm's
    // compound body. (The base drew 35.)
    BEZEL_EXPECT_EQ(diagnosticLineCount(captured), std::size_t{1});

    // And it is the §5.1 diagnostic, at the type error (line 9, column 26 of
    // the program above).
    BEZEL_EXPECT_TRUE(
        captured.find(
            ":9:26: the initializer for `s` has a type that is not "
            "implicitly convertible to the target type") != std::string::npos);
    BEZEL_EXPECT_TRUE(captured.find("§5.1") != std::string::npos);

    // The cascade's own needles are gone: the base's "expected expression"
    // and "expected 'end' to close 'try' statement" lines.
    BEZEL_EXPECT_TRUE(captured.find("expected expression") == std::string::npos);
    BEZEL_EXPECT_TRUE(
        captured.find("expected 'end' to close 'try' statement") ==
        std::string::npos);
}
