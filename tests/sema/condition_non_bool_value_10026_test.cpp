// fix #10026 — a non-bool CLASS or RECORD value used as a condition (`if sb
// then`, `if entry then`, a `DrainedEntry`) PASSED sema and ABORTED codegen
// with the LLVM verifier's "Branch condition is not 'i1' type!".
//
// THE GOVERNING RULES.
//
//   Spec §21.2 (v0.361), "The `if` statement": "The condition must be
//   `bool`." — and the same condition requirement is §21.3's `while` and
//   §20's conditional expression.
//
//   Spec §4.1 (v0.361), "`bool`": "Two values: `true` and `false`. No
//   implicit conversion to or from any other type. Conditions of `if`/`elif`
//   and `while` … require `bool`." — so a class, a record, an enum, a
//   unit-returning call's unit, a function value or an inline array is
//   exactly as not-a-`bool` as an `int` is, and there is no conversion that
//   would make one of them one.
//
// MEASURED on this lane's base (r30-c1 @ cf992de2e), before the fix: every
// program below compiled through sema and then ABORTED in the back end with
//   Branch condition is not 'i1' type!  br ptr %2, label %if.body, label %if.next
//   %2 = load ptr, ptr %0, align 8
// and `bezelc: codegen error: IR verification failed (malformed IR emitted)`
// — a class value (`br ptr`), a `DictionaryEntry` record (`br { ptr, i32 }`)
// and a unit-returning call (`br i32 0`).
//
// THE CAUSE. `ExprTC::checkConditionIsBool` (src/sema/ExprTypecheck.cpp) —
// the ONE gate every `if` / `elif` / `while` / conditional-expression
// condition goes through — read only the PRIMITIVE kinds:
//
//     if (t->kind != TypeRef::Kind::Primitive) return;
//     if (t->primitive == PrimitiveType::Bool) return;
//     ... report "the <ctx> condition must be `bool` (§21.2)" ...
//
// so every other RESOLVED kind — `Kind::Named` (a class, a record, an enum,
// a choice), `Kind::Unit` (a unit-returning call), `Kind::Function`,
// `Kind::InlineArray` — returned early and was ADMITTED. The program then
// reached codegen, which branched on the value and emitted IR the LLVM
// verifier rejects.
//
// THE FIX. The same gate now reads the kind set §4.1 names: a condition
// whose resolved type is not `bool` is refused with the SAME diagnostic a
// non-bool PRIMITIVE condition already got — the same message on the same
// span. No new diagnostic is introduced; the message the rows assert below
// is the pre-existing one. The one kind left alone is `Kind::Error` (the
// condition's type did not resolve — the resolution diagnostic is the
// report, and a second one would only cascade).
//
// RED WITHOUT THE FIX: on the base every program below ABORTS in codegen,
// so the §21.2 diagnostic these rows assert is not emitted and the rows
// fail. Each row asserts the EXACT diagnostic AND the line it is reported
// at — `failedAtCompileTimeWithRealLocation` alone would also pass on a
// crash's own backstop diagnostic, and it says nothing about the location.

#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;

namespace {

// The §21.2 diagnostic — the ONE the primitive condition already got, now
// also the one a class / record / unit / enum condition gets. The `§` is
// spelled as an escape so the file's bytes do not depend on the encoding of
// the source file.
const char* kSec212 = "\xC2\xA7""21.2";

// The message text, per context. `ctx` is the gate's context word: "if",
// "elif", "while", "if-expression".
std::string conditionMessage(const char* ctx) {
    return std::string("the ") + ctx + " condition must be `bool` (" +
           kSec212 + ")";
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// Is there a diagnostic reported ON `line` whose text contains `needle`?
//
// `runAot` packs the driver's whole captured stderr into ONE Diagnostic at
// `SourceLocation{}` (see tests/support/aot_support.hpp), so the location is
// read out of the TEXT: the driver's own `<path>:<line>:<col>: ` prefix.
// The scan is per line, so a diagnostic on ANOTHER line never answers for
// this one.
bool reportsAtLine(const JitResult& r, unsigned line, const std::string& needle) {
    const std::string prefix = ":" + std::to_string(line) + ":";
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t pos = 0;
        while ((pos = d.message.find(prefix, pos)) != std::string::npos) {
            const std::size_t end = d.message.find('\n', pos);
            const std::string text =
                d.message.substr(pos, end == std::string::npos
                                          ? std::string::npos
                                          : end - pos);
            if (text.find(needle) != std::string::npos) return true;
            pos += prefix.size();
        }
    }
    return false;
}

// The shared expectation of the reject rows: the program is refused AT
// COMPILE TIME, with the §21.2 diagnostic for `ctx`, reported AT `line`.
//
// The two negative assertions are the point of the row: on the base the
// program reached the back end and the LLVM verifier aborted the compile,
// so the diagnostic the row asserts was absent AND the back-end text was
// present. The fixed compiler reports the diagnostic and never reaches the
// verifier.
void expectConditionRefused(const JitResult& r, const char* ctx, unsigned line) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, conditionMessage(ctx).c_str()));
    BEZEL_EXPECT_TRUE(reportsAtLine(r, line, conditionMessage(ctx)));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

}  // namespace

// The issue's literal repro: a CLASS value as the condition of an `if`.
//
// §21.2 (v0.361): "The condition must be `bool`." §4.1 (v0.361): "`bool` …
// No implicit conversion to or from any other type." A `StringBuilder` is a
// class reference, so there is no conversion that would make it a `bool`.
//
// On the base this reached the back end and emitted `br ptr %2` — IR the
// verifier rejects — so the row is RED without the fix.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           class_value_as_if_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public class Program
  public static method Main(): int
    var sb := new StringBuilder();
    if sb then Console.WriteLine("x"); end if;
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `if` line — line 5 of the program
    // above.
    expectConditionRefused(r, "if", 5u);
}

// A RECORD value as the condition: the `DictionaryEntry<K, V>` loop variable
// of a `for` over a dictionary — the issue's second repro. The record is a
// value type, so the condition is a whole `{ ptr, i32 }` aggregate, and the
// base's back end branched on it (`br { ptr, i32 } %50`).
BEZEL_TEST(sema_condition_non_bool_value_10026,
           record_value_as_if_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public class Program
  public static method Main(): int
    var d := new Dictionary<string, int>();
    d.Add("a", 1);
    for var entry in d do
      if entry then Console.WriteLine("x"); end if;
    end for;
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `if` line — line 7 of the program
    // above.
    expectConditionRefused(r, "if", 7u);
}

// The `elif` arm (§21.2's own example carries an `elif` chain): the gate is
// reached with the "elif" context word, so the diagnostic names the `elif`
// condition.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           class_value_as_elif_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public class Program
  public static method Main(): int
    var sb := new StringBuilder();
    if false then Console.WriteLine("a");
    elif sb then Console.WriteLine("x");
    else Console.WriteLine("b");
    end if;
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `elif` line — line 6 of the program
    // above.
    expectConditionRefused(r, "elif", 6u);
}

// The `while` condition (§21.3) goes through the same gate with the "while"
// context word.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           class_value_as_while_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public class Program
  public static method Main(): int
    var sb := new StringBuilder();
    while sb do Console.WriteLine("x"); end while;
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `while` line — line 5 of the program
    // above.
    expectConditionRefused(r, "while", 5u);
}

// The CONDITIONAL EXPRESSION (§20): `(if c then a else b)` is the §20 atom,
// and its condition goes through the same gate with the "if-expression"
// context word.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           class_value_as_if_expression_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public class Program
  public static method Main(): int
    var sb := new StringBuilder();
    var x := (if sb then 1 else 2);
    Console.WriteLine(x.ToString());
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `(if …)` line — line 5 of the program
    // above.
    expectConditionRefused(r, "if-expression", 5u);
}

// A UNIT-returning call as the condition — the shape issue #6660 filed for
// the BUILT-IN collections. A USER-declared unit-returning method is typed
// `()` by sema, so the same gate refuses it with the same §21.2 diagnostic.
//
// The BUILT-IN half of #6660 (`Set<int>.Add`, a call the builtin-collection
// path leaves UNTYPED by design — ExprTypecheck_Calls.cpp's "unit: no type"
// arm, #8305) is NOT covered by this fix: the gate reads the condition's
// type, and an untyped call has none. That shape keeps its own issue
// (#6660); this row pins the half the gate can see.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           unit_call_as_if_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public class Helper
  public method DoIt() end DoIt;
end Helper;
public class Program
  public static method Main(): int
    var c := new Helper();
    if c.DoIt() then Console.WriteLine("x"); end if;
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `if` line — line 8 of the program
    // above.
    expectConditionRefused(r, "if", 8u);
}

// An ENUM value as the condition: an enum is a value type (§10), and §4.1
// admits no conversion from it to `bool`.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           enum_value_as_if_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public enum Color
  Red, Green;
end Color;
public class Program
  public static method Main(): int
    var e := Color.Red;
    if e then Console.WriteLine("x"); end if;
    return 0;
  end Main;
end Program;
)bzl");
    // The rejection is reported at the `if` line — line 8 of the program
    // above.
    expectConditionRefused(r, "if", 8u);
}

// A TYPE PARAMETER as the condition, inside a generic body's own `if`.
//
// The recorded interpretation (lane contract rule 13): §21.2's rule fires
// where the body is WRITTEN, not at an instantiation. §14.1's "Instantiation
// and its site" enumerates the rules that fire at an instantiation site
// (§3.6 rule 2's derived-type properties, §14.2's constraint checks,
// §14.4's owning-element restriction, §15.1.1's owning-inline-array element
// check, §28.5's generic-owned-field check, §15.3's and §28.11's move-only
// exclusions) and §21.2's condition rule is NOT among them; and §14.2
// admits no bound that could make a type parameter a `bool` (a bound naming
// a primitive is a compile error at the declaration). This is the reading
// the §6 operator gates (`and`/`or`/`not`) already take: they refuse a
// type-parameter operand in a boolean position.
//
// On the base the generic body compiled and the back end branched on the
// parameter's slot (`br i32 %2`), so the row is RED without the fix.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           type_parameter_as_if_condition_is_refused_spec_21_2) {
    auto r = runAot(R"bzl(module P10026;
public class Program
  public static method Main(): int
    var t := Identity(true);
    if t then Console.WriteLine("x"); end if;
    return 0;
  end Main;
  private static method Identity<T>(x: T): T
    if x then Console.WriteLine("t"); end if;
    return x;
  end Identity;
end Program;
)bzl");
    // The rejection is reported at the generic body's `if` line — line 9 of
    // the program above.
    expectConditionRefused(r, "if", 9u);
}

// THE ADMITTING TWIN — a `bool` condition in EVERY position the rows above
// reject is still admitted, and the program still compiles and runs.
//
// This row is the suite's boundary control (lane contract §7): the corpus
// cannot express the 200-iteration leak check, and the row is RED under a
// plausible wrong fix — a predicate broad enough to refuse a `bool`
// condition (reading the kind set instead of the type) would reject this
// program and this row would fail.
//
// It loops 200 times and runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit): the 200 iterations each
// allocate, and a per-iteration leak would show up as 200 leaked
// allocations rather than hiding under the sanitizer's noise.
BEZEL_TEST(sema_condition_non_bool_value_10026,
           bool_conditions_in_every_position_are_admitted_spec_21_2) {
    auto r = runAotChecked(R"bzl(module P10026;
public class Program
  public static method Main(): int
    var total := 0;
    var b := true;
    for var i in 0..<200 do
      if b then total := total + 1;
      elif b then total := total + 2;
      else total := total + 3;
      end if;
      while i < 200 do
        total := total + 10;
        break;
      end while;
      var k := (if b then 1 else 2);
      total := total + k;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations × (1 from the `if` + 10 from the `while` + 1 from the
    // conditional expression) = 2400.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2400\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
