// fix #9599 — the BARE parenthesized function type `((int) -> bool)`.
//
// THE DEFECT. A.5 (spec v0.360) lists, among `TypeNoNullable`'s alternatives:
//
//     TypeNoNullable ::= ... | FunctionType
//                      | "(" FunctionType ")"   /* parenthesized function type,
//                                                    required before the `?`
//                                                    nullable marker (§27.2) */
//
// so `((int) -> bool)` is a TYPE the spec admits, and §12.7 *Function-typed
// targets* spells a type test with that very form: "A test whose target is a
// function type (§27.1) — `o is (Animal) -> ()`, `o as ((int) -> int)` —".
//
// The compiler admitted the parenthesized form ONLY before the `?` marker
// (`((int) -> bool)?` — #584, closed 2026-06-09). `Parser::parseType` parsed
// the outer parens as a function-type PARAMETER LIST and then demanded `->`
// after the closing paren, and the one escape — the #584 special case —
// fired only when a `?` followed. Every other position rejected the bare
// form with
//
//     expected '->' after function-type parameter list
//
// — as a local's declared type, as a type-test target and as a method
// parameter's type (the three positions the issue names).
//
// THE FIX is in the parser's type rule only (`Parser::parseType`,
// src/parser/Parser_Decls.cpp): when the `->` is missing and the content of
// the outer parens is exactly one un-named, un-modified parameter whose type
// is a function type, the outer parens are A.5's GROUPING operator and the
// type is that function type. `src/sema` is untouched: the parenthesized
// spelling yields the very same `ast::Type` node the unparenthesized
// spelling yields, so the type's identity (§27.1) and its nullability are
// unchanged.
//
// THE ORACLE is `runAotChecked` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec) with the GENERATED code
// under AddressSanitizer. Each row loops 200 times inside the program, so a
// leak of the function value is not a one-shot accident the sanitizer's noise
// can hide (CLAUDE.md, *Test and oracle rules*), and each row asserts
// LeakSanitizer counted nothing. Each row also asserts the program's own
// output and exit code, so a row whose program silently did the wrong thing
// fails rather than passing on "it ran".
//
// PRE-FIX, EVERY ROW BELOW IS RED: the program does not parse, so it never
// runs (`r.ran` is false and the exit code is not 0).
//
// THE `?` FORM IS UNCHANGED BY THIS FIX, and it is a DIFFERENT type:
// `((int) -> bool)?` is a NULLABLE function type (§27.2), while
// `(int) -> bool?` is a non-null function returning a nullable bool. The
// lit row `tests/lit/parenthesized_function_type_9599__nullable_form_still_parses.bzl`
// pins the `?` form; the admitting twins and the must-still-admit shapes go
// to the conformance corpus through the harvest lane.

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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The 200 iterations every row runs. The count is the leak-repro window
// (CLAUDE.md: "one-shot leak repros (loop 50–500×)").
constexpr int kIterations = 200;

}  // namespace

// ── POSITION 1: a local's declared type ─────────────────────────────────────
//
// The issue's own repro:
//
//     var x: ((int) -> bool) := lambda(a: int) => a > 0;
//
// Pre-fix: "expected '->' after function-type parameter list" at that line.
//
// A.5's `"(" FunctionType ")"` alternative makes the declared type the
// function type `(int) -> bool` — the same type the unparenthesized spelling
// declares — so the lambda is admitted and the local is callable (§27.7).
// The row calls it, so a fix that admitted the SPELLING without giving the
// local the function type would fail here.
BEZEL_TEST(parenthesized_function_type_9599,
           local_declared_type_is_the_parenthesized_function_type_a_5) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var i: int := 0; "
        "    while i < 200 do "
        "      var x: ((int) -> bool) := lambda(a: int) => a > 0; "
        "      if not x(1) then return 1; end if; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(\"p4\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    const JitResult r = runAotChecked(src);
    expectClean(r, 0, std::string("p4\n"));
}

// ── POSITION 2: a type-test target ──────────────────────────────────────────
//
// The issue's own repro:
//
//     var o: Object := lambda(a: int) => a;
//     if o is ((int) -> int) then
//       Console.WriteLine("p5");
//     end if;
//
// Pre-fix: "expected '->' after function-type parameter list" at the `is`.
//
// §12.7 *Function-typed targets* (v0.360): "A test whose target is a function
// type (§27.1) — `o is (Animal) -> ()`, `o as ((int) -> int)` — is decided by
// identity of the function type … it succeeds exactly when the operand holds a
// function value whose own function type is identical to the target's". The
// lambda's own type is `(int) -> int`, and the grouped spelling denotes that
// same type, so the test SUCCEEDS — the row prints "p5" on every iteration,
// and the expected output is 200 lines: a test that failed would print none.
BEZEL_TEST(parenthesized_function_type_9599,
           type_test_target_is_the_parenthesized_function_type_12_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var i: int := 0; "
        "    while i < 200 do "
        "      var o: Object := lambda(a: int) => a; "
        "      if o is ((int) -> int) then "
        "        Console.WriteLine(\"p5\"); "
        "      end if; "
        "      i := i + 1; "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    std::string expected;
    for (int i = 0; i < kIterations; ++i) expected += "p5\n";
    const JitResult r = runAotChecked(src);
    expectClean(r, 0, expected);
}

// ── POSITION 2 (its `as` sibling): a cast target ────────────────────────────
//
// §12.7 *Function-typed targets* spells the CAST form with the parenthesized
// spelling: "A test whose target is a function type (§27.1) — `o is (Animal)
// -> ()`, `o as ((int) -> int)` —". The `as` form is the same type-test
// target reached through the same `parseType` rule, so it is pinned here too.
//
// The cast yields the NULLABLE form of the target (§7.4), so the row reads
// the value through the null check and the `!` assertion: the function value
// held at `Object` is the operand, and the cast projects it back to the
// function type.
BEZEL_TEST(parenthesized_function_type_9599,
           cast_target_is_the_parenthesized_function_type_12_7) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var i: int := 0; "
        "    while i < 200 do "
        "      var o: Object := lambda(a: int) => a + 1; "
        "      var g := o as ((int) -> int); "
        "      if g = null then return 1; end if; "
        "      if g!(2) <> 3 then return 1; end if; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(\"p7\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    const JitResult r = runAotChecked(src);
    expectClean(r, 0, std::string("p7\n"));
}

// ── POSITION 3: a method parameter's type ───────────────────────────────────
//
// The issue's own repro:
//
//     public static method M(f: ((int) -> int)): int
//       return f(1);
//     end M;
//
// Pre-fix: "expected '->' after function-type parameter list" at the
// parameter's type.
//
// The parameter's declared type is the function type `(int) -> int`, so the
// lambda is admitted at the CALL (the parameter is a function-typed slot,
// §22.3) and the call returns 2. The row checks that value, so a fix that
// admitted the SPELLING without giving the parameter the function type would
// fail here.
BEZEL_TEST(parenthesized_function_type_9599,
           method_parameter_type_is_the_parenthesized_function_type_a_5) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var i: int := 0; "
        "    while i < 200 do "
        "      var r: int := Program.M(lambda(a: int) => a + 1); "
        "      if r <> 2 then return 1; end if; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(\"p6\"); "
        "    return 0; "
        "  end Main; "
        "  public static method M(f: ((int) -> int)): int "
        "    return f(1); "
        "  end M; "
        "end Program; ";
    const JitResult r = runAotChecked(src);
    expectClean(r, 0, std::string("p6\n"));
}
