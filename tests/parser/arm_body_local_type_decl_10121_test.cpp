// fix #10121 — an ARM BODY that is a LOCAL TYPE DECLARATION (`record` / `enum`)
// is REJECTED with a 30-plus-line diagnostic CASCADE, although §21.10 admits
// the local type declaration in "statement-position arm bodies".
//
// THE SPEC. §21.10 (v0.361), "Local type declarations", the paragraph
// "Grammar and admissible positions":
//
//     "`record` and `enum` are reserved (§1.4, Appendix B.1) and begin no other
//      statement, so the statement reading commits at the first token and no
//      existing program changes meaning. […] `LocalTypeDecl` is admitted
//      wherever a `Statement` is: method, constructor, destructor, and accessor
//      bodies, lambda `do`-bodies, `do … end` blocks, loop bodies, and
//      STATEMENT-POSITION ARM BODIES."
//
// with Appendix A.6 (v0.361):
//
//     Statement     ::= LocalDecl | LocalConstDecl | AssignmentStmt | ExpressionStmt
//                      | DiscardStmt | IfStmt | WhileStmt | ForStmt | DoEndBlock
//                      | CaseStmt | ReturnStmt | ThrowStmt | BreakStmt | ContinueStmt
//                      | TryStmt | YieldStmt | IncrementStmt | LocalTypeDecl
//     LocalTypeDecl ::= RecordDecl | EnumDecl
//
// and Appendix A.7 (v0.361):
//
//     ArmBody ::= Expression
//                | Statement   /* valid only in a CaseStmt (A.6) or in a catch
//                               arm; reads as a single statement whose
//                               terminating `;` ends the arm body, the same as
//                               `do Statement end` */
//                | "do" Statement* "end"
//
// §31.2.2 says a catch arm's body "uses the same shape as a `case` arm body
// (§19.2)", so the two arms admit the SAME ArmBody forms.
//
// THE DEFECT. The arm-body dispatch read a KEYWORD LIST that missed
// `record`/`enum`, so a local type declaration in arm-body position fell to
// the EXPRESSION path, where `parseExpression` cannot read the keyword — and
// the parser then walked the rest of the file as if the keyword belonged to the
// enclosing `try` / `case` statement. MEASURED on r30-c1: a catch arm whose
// body is a local `record` declaration drew 7 diagnostic lines on a 14-line
// program (the issue's own repro, on a longer file, drew 30), and the `case`-
// arm twin of the very same shape drew 10. The cascade's first line is
// "expected expression" AT the `record` keyword — the wrong-lines symptom the
// `campaign:diagnostics-ergonomics` work is about, on a program the grammar
// ADMITS.
//
// THE FIX is in the parser's arm-body dispatch only (`src/parser/Parser.cpp`):
// `Parser::atArmBodyStatementStart()` — the ONE helper both arms dispatch on
// (#10102) — gains the two keywords. §21.10's own sentence ("`record` and
// `enum` … begin no other statement, so the statement reading commits at the
// first token and no existing program changes meaning") is what makes that
// safe: nothing that parses today changes meaning.
//
// THE ORACLE is `runAotChecked` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec) with the GENERATED code
// under AddressSanitizer. Each row's PROGRAM loops 200 times, so a leak on the
// arm-body path is not a one-shot accident the sanitizer's noise can hide
// (CLAUDE.md, *Test and oracle rules*), and each row asserts the program's own
// stdout and exit code, so a row whose program silently did the wrong thing
// fails rather than passing on "it ran". Each row also asserts LeakSanitizer
// counted nothing.
//
// FOUR rows: the catch arm's body is a local `record` declaration (the issue's
// shape, in the SHORTHAND spelling A.3's `RecordDecl ::= … ( ";" | RecordBody )`
// gives it), the `case`-arm twin, the catch arm's body is a local `enum`
// declaration, and the catch arm's body is a local `record` declaration in its
// FULL spelling (a body, closed by its own `end R;`) — the other reading of
// the issue's literal repro.
//
// PRE-FIX, EVERY ROW BELOW IS RED: the program does not parse, so it never
// runs (`r.ran` is false and the exit code is not 0).
//
// THE ADMITTING TWINS — the same local type declaration in the positions §21.10
// already admitted (a method body, a plain `try` body, a loop body, and a
// catch arm's `do … end` block) — were already admitted before the fix, so they
// are NOT gtest rows (a row that is green on the base pins nothing): they are
// in the lane's `corpus-candidates/` directory with the spec sentence that
// decides them.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"   // checkedToolchainSkipped
#include "support/aot_support.hpp"           // runAotChecked — the real AOT path
#include "test_harness.hpp"

using bezel::test::JitResult;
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

// ── ROW 1's PROGRAM — the ISSUE'S SHAPE, in the catch arm ───────────────────
//
// A catch arm whose body is a LOCAL `record` DECLARATION. §21.10: a local type
// declaration is "admitted wherever a `Statement` is", and "statement-position
// arm bodies" are named. A.7's `ArmBody ::= … | Statement |` admits it: "reads
// as a single statement whose terminating `;` ends the arm body" — and for the
// shorthand record spelling that `;` is the declaration's own.
//
// The `try` body THROWS, so the catch arm is TAKEN at runtime; the method then
// returns 7 and the 200 calls sum to 1400. A program whose catch arm did not
// run would abort with the uncaught exception (no output, non-zero exit) or
// print a different total.
//
// RED on r30-c1: the program drew 7 diagnostic lines and never compiled.
const char* kCatchArmLocalRecord = R"BZL(module Probe.CatchArmLocalRecord;

public class Program
  private static method F(): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => record R(x: int);
    end try;
    return 7;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F();
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 2's PROGRAM — the `case`-arm twin ───────────────────────────────────
//
// The SAME local type declaration as ROW 1, in a `case` arm. §31.2.2 says the
// two arms admit the same ArmBody forms, and A.7's Statement alternative is
// "valid only in a CaseStmt (A.6) or in a catch arm" — the case arm is the
// arm A.6's CaseStmt names.
//
// RED on r30-c1: the program drew 10 diagnostic lines and never compiled.
const char* kCaseArmLocalRecord = R"BZL(module Probe.CaseArmLocalRecord;

public class Program
  private static method F(): int
    var x := 1;
    case x of
      _ => record R(y: int);
    end case;
    return 7;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F();
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 3's PROGRAM — the local `enum` declaration ──────────────────────────
//
// A catch arm whose body is a LOCAL `enum` DECLARATION. A.6's
// `LocalTypeDecl ::= RecordDecl | EnumDecl` names both kinds, and §21.10 says
// "A `record` or `enum` may be declared as a statement" — so the enum is
// admitted wherever the record is.
//
// A.3's `EnumDecl ::= … EnumConstants Member* "end" Identifier? ";"` gives the
// enum its own `end K;`, so the declaration's terminating `;` is that one and
// it ends the arm body.
//
// RED on r30-c1: the program drew 7 diagnostic lines and never compiled.
const char* kCatchArmLocalEnum = R"BZL(module Probe.CatchArmLocalEnum;

public class Program
  private static method F(): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => enum K A, B; end K;
    end try;
    return 7;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F();
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

// ── ROW 4's PROGRAM — the local `record` in its FULL spelling ───────────────
//
// The OTHER reading of the issue's literal repro: the local record declared
// with a BODY, so A.3's `RecordDecl ::= … ( ";" | RecordBody )` takes the
// `RecordBody ::= Member* "end" Identifier? ";"` alternative and the
// declaration carries its OWN `end R;`. The declaration's terminating `;` is
// that one, and it ends the arm body.
//
// RED on r30-c1: the program drew 7 diagnostic lines and never compiled.
const char* kCatchArmLocalRecordFullBody = R"BZL(module Probe.CatchArmLocalRecordFull;

public class Program
  private static method F(): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => record R(x: int) end R;
    end try;
    return 7;
  end F;

  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + F();
      i := i + 1;
    end;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// ── ROW 1 ───────────────────────────────────────────────────────────────────
//
// §21.10 (v0.361): "`LocalTypeDecl` is admitted wherever a `Statement` is:
// … and statement-position arm bodies." A.6's `Statement ::= … | LocalTypeDecl`,
// A.7's `ArmBody ::= … | Statement |`, and §31.2.2's "A catch arm's body uses
// the same shape as a `case` arm body".
//
// RED on r30-c1: the program drew 7 diagnostic lines and never compiled.
BEZEL_TEST(parser_arm_body_local_type_10121,
           catch_arm_local_record_body_is_admitted_spec_21_10_a_6_a_7) {
    const JitResult r = runAotChecked(kCatchArmLocalRecord);
    expectClean(r, 0, std::string("1400\n"));
}

// ── ROW 2 ───────────────────────────────────────────────────────────────────
//
// The `case`-arm twin of ROW 1 — A.7's Statement alternative is "valid only in
// a CaseStmt (A.6) or in a catch arm".
//
// RED on r30-c1: the program drew 10 diagnostic lines and never compiled.
BEZEL_TEST(parser_arm_body_local_type_10121,
           case_arm_local_record_body_is_admitted_spec_21_10_a_6_a_7) {
    const JitResult r = runAotChecked(kCaseArmLocalRecord);
    expectClean(r, 0, std::string("1400\n"));
}

// ── ROW 3 ───────────────────────────────────────────────────────────────────
//
// A.6's `LocalTypeDecl ::= RecordDecl | EnumDecl` — the `enum` kind of the
// local type declaration, in the same arm-body position.
//
// RED on r30-c1: the program drew 7 diagnostic lines and never compiled.
BEZEL_TEST(parser_arm_body_local_type_10121,
           catch_arm_local_enum_body_is_admitted_spec_21_10_a_6_a_7) {
    const JitResult r = runAotChecked(kCatchArmLocalEnum);
    expectClean(r, 0, std::string("1400\n"));
}

// ── ROW 4 ───────────────────────────────────────────────────────────────────
//
// The other spelling of the local `record` declaration — A.3's `RecordBody`
// alternative, whose own `end R;` closes the declaration and whose `;` ends
// the arm body.
//
// RED on r30-c1: the program drew 7 diagnostic lines and never compiled.
BEZEL_TEST(parser_arm_body_local_type_10121,
           catch_arm_local_record_full_body_is_admitted_spec_21_10_a_6_a_7) {
    const JitResult r = runAotChecked(kCatchArmLocalRecordFullBody);
    expectClean(r, 0, std::string("1400\n"));
}
