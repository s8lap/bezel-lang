// fix #10114 (§14.5 / Appendix A.7 / §27.4 / §22.6, v0.361): an explicit
// type-argument list on a CALL binds the callee's own type parameters for
// EVERY callee spelling, not only for the member access.
//
// THE RULE. Spec §14.5 *Explicit lists are all-or-nothing* (v0.361): "An
// explicit type-argument list (`obj.Method<int>(args)`, §22.12/A.7) binds the
// declared type parameters in declaration order and must supply exactly as many
// arguments as the method declares type parameters. … When a full explicit
// list is supplied, no inference runs." Appendix A.7 gives all three callee
// spellings the SAME `GenericArgs?` slot — `PrimaryAtom ::= … | Identifier
// GenericArgs?` and `PrimarySuffix ::= "." Identifier GenericArgs? | "?."
// Identifier GenericArgs?` — so the list is a property of the CALL, and
// `Apply<int>(…)` and `b?.Apply<int>(…)` bind `U := int` exactly as
// `Program.Apply<int>(…)` does.
//
// WHAT WAS BROKEN. The compiler read the list off the callee for the
// member-access spelling only (`src/sema/ExprTypecheck_Exprs.cpp`'s #5117
// `methodSubst` map, built from a `dynamic_cast<const
// ast::MemberAccessExpr*>(ce->callee.get())`). For the bare identifier and the
// null-conditional member the map stayed empty, so the formal kept the
// UNSUBSTITUTED `Array<U>` / `Dictionary<string, U>`, the `mentionsOwnGeneric`
// walk bailed, and the lambda's parameter was left untyped — `y.Count` then
// read 0 (an array of unknown length) instead of the real count, with no
// diagnostic, no rejection and no crash.
//
// MEASURED on the base `r30-c1` (`c0026ffee`), all four programs below were
// ACCEPTED, ran and printed `<0>`; the same programs with the member-access
// spelling printed the right count. The fix reads the list for all three
// spellings through one shared helper.
//
// Every row is on the AOT oracle (`runAot`) and asserts the program's own
// stdout and exit code. The rows LOOP 200 times, so a reference the fix might
// mint per call and never discharge cannot hide under the sanitizer's noise,
// and the last row runs the identifier shape under the CHECKED AOT path
// (AddressSanitizer over the generated module plus LeakSanitizer at exit) and
// asserts zero leaked allocations.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// THE IDENTIFIER SPELLING, `Array<U>`. `Apply<int>(a, lambda(y) => y.Count)`
// names the callee with a bare identifier, so the explicit list `int` must
// bind the method's `U`, the formal `(Array<U>) -> int` becomes
// `(Array<int>) -> int`, and §27.4 *Parameter type inference* types the
// lambda's parameter `y : Array<int>` — `y.Count` is 3, and the 200 iterations
// print `<600>`.
//
// Pre-fix the formal kept `Array<U>`, the parameter was left untyped and
// `y.Count` read 0: the program printed `<0>`.
BEZEL_TEST(sema_10114, identifier_spelling_substitutes_array_own_generic) {
    auto r = runAot(R"bzl(module M;
public class Program
  public static method Apply<U>(arr: Array<U>, f: (Array<U>) -> int): int
    return f(arr);
  end Apply;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(1); a.Add(2); a.Add(3);
    var total := 0;
    for var i in 0..<200 do
      total := total + Apply<int>(a, lambda(y) => y.Count);
    end for;
    Console.WriteLine($"<{total}>");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("<600>\n"));
}

// THE IDENTIFIER SPELLING, `Dictionary<string, U>` — the method's own generic
// in the VALUE position of a Named type's generic-argument list. Same
// spelling, same defect: pre-fix the program printed `<0>`.
BEZEL_TEST(sema_10114,
           identifier_spelling_substitutes_dictionary_own_generic) {
    auto r = runAot(R"bzl(module M;
public class Program
  public static method Apply<U>(d: Dictionary<string, U>, f: (Dictionary<string, U>) -> int): int
    return f(d);
  end Apply;
  public static method Main(): int
    var d := new Dictionary<string, int>();
    d["a"] := 1; d["b"] := 2; d["c"] := 3; d["d"] := 4;
    var total := 0;
    for var i in 0..<200 do
      total := total + Apply<int>(d, lambda(y) => y.Count);
    end for;
    Console.WriteLine($"<{total}>");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("<800>\n"));
}

// THE NULL-CONDITIONAL SPELLING, `Array<U>` — `b?.Apply<int>(a, lambda(y) =>
// y.Count)`. One token away from the member-access spelling `b!.Apply<int>(…)`
// (which printed the right count even pre-fix): the `?.` is the ONLY
// difference, and the receiver is non-null at run time. Pre-fix this program
// printed `<0>`.
BEZEL_TEST(sema_10114,
           null_conditional_spelling_substitutes_array_own_generic) {
    auto r = runAot(R"bzl(module M;
public class Box<T>
  public method Apply<U>(arr: Array<U>, f: (Array<U>) -> int): int
    return f(arr);
  end Apply;
end Box;
public class Program
  public static method Main(): int
    var b: Box<string>? := new Box<string>();
    var a := new Array<int>();
    a.Add(1); a.Add(2);
    var total := 0;
    for var i in 0..<200 do
      total := total + (b?.Apply<int>(a, lambda(y) => y.Count) ?? 0);
    end for;
    Console.WriteLine($"<{total}>");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("<400>\n"));
}

// THE NULL-CONDITIONAL SPELLING, `Dictionary<string, U>`. Pre-fix the program
// printed `<0>`.
BEZEL_TEST(sema_10114,
           null_conditional_spelling_substitutes_dictionary_own_generic) {
    auto r = runAot(R"bzl(module M;
public class Box<T>
  public method Apply<U>(d: Dictionary<string, U>, f: (Dictionary<string, U>) -> int): int
    return f(d);
  end Apply;
end Box;
public class Program
  public static method Main(): int
    var b: Box<string>? := new Box<string>();
    var d := new Dictionary<string, int>();
    d["a"] := 1; d["b"] := 2; d["c"] := 3; d["d"] := 4; d["e"] := 5;
    var total := 0;
    for var i in 0..<200 do
      total := total + (b?.Apply<int>(d, lambda(y) => y.Count) ?? 0);
    end for;
    Console.WriteLine($"<{total}>");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("<1000>\n"));
}

// THE LEAK NET — the identifier spelling under the CHECKED AOT path
// (AddressSanitizer over the generated module plus LeakSanitizer at exit).
// 200 calls, so a reference the substitution minted per call and never
// discharged would show up as 200 leaked allocations rather than one.
//
// This is the suite's boundary control: it is the only row whose check a
// conformance-corpus case cannot express (the corpus judges a program's
// VERDICT, not its allocation count).
BEZEL_TEST(sema_10114, identifier_spelling_leaks_nothing_over_200_calls) {
    auto r = runAotChecked(R"bzl(module M;
public class Program
  public static method Apply<U>(arr: Array<U>, f: (Array<U>) -> int): int
    return f(arr);
  end Apply;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(1); a.Add(2); a.Add(3);
    var total := 0;
    for var i in 0..<200 do
      total := total + Apply<int>(a, lambda(y) => y.Count);
    end for;
    Console.WriteLine($"<{total}>");
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("<600>\n"));
    assertNoLeak(r);
}
