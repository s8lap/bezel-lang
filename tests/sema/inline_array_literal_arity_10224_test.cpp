// fix #10224 / spec §15.4 *Collection literals* (v0.361).
//
// §15.4, verbatim: "The list must contain exactly N elements; mismatch is a
// compile error." An INLINE-ARRAY target (`[N]T`) has a FIXED extent, so a
// sequence literal bound to it must carry exactly N elements — too FEW leaves
// the tail slots undefined (a garbage read), too MANY writes past the
// aggregate at codegen (ASan stack-buffer-overflow, #10223).
//
// THE DEFECT (#950's residual). The rule was enforced ONLY at the
// local-declaration position — the one #950 fixed. Every OTHER position that
// binds a collection literal to an inline-array target admitted a mismatched
// literal: the CALL-ARGUMENT position, the DEFAULT-PARAMETER-VALUE position,
// the RETURN position, the field/property INITIALIZER position, the
// ASSIGNMENT position and the CONSTRUCTOR-ARGUMENT position (the named
// argument is the same call-argument position). The issue's own repro
// compiled and RAN on the base:
//
//     n=10 len=3 e0=1 e2=0
//     r=13
//
// — the third element was the zero default, so the program was legal-looking
// and meant something else than §15.4 says it means.
//
// THE FIX. `ExprTC::checkCollectionLiteralElementAssignability`
// (src/sema/ExprTypecheck.cpp) is the ONE funnel every collection-literal
// position already runs — LocalDecl / FieldDecl / PropertyDecl / ReturnStmt /
// default-param-value / call-argument / assignment / constructor-argument /
// expression-body / lambda-body. The §15.4 arity rule now lives there (the
// local-declaration arm's own copy is gone, so the rule is decided once and
// applies uniformly). The diagnostic text is #950's, unchanged:
//
//     inline-array initializer has N element(s) but the type requires
//     exactly M (`[M]…`) (§15.4)
//
// Every row below asserts the diagnostic AT THE LITERAL'S OWN LOCATION (the
// line the literal is written on), because a rejection reported at some other
// place would not pin the rule this lane fixes.
//
// The ORACLE is `runAot` (the strict AOT path). A rejected program never
// runs, so `ran` stays false and there is no stdout / exit code to assert;
// the control row at the end is the admitting twin, and it DOES run — under
// the checked oracle with the ASan/LSan net, over 200 iterations.

#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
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

// The 1-based line of the first occurrence of `needle` in `src`, or -1.
int lineOf(const std::string& src, const std::string& needle) {
    const std::size_t pos = src.find(needle);
    if (pos == std::string::npos) return -1;
    int line = 1;
    for (std::size_t i = 0; i < pos; ++i)
        if (src[i] == '\n') ++line;
    return line;
}

// True iff the result carries #950's §15.4 arity diagnostic, reporting the
// counts the rule names AND sitting on the line the literal is written on.
//
// The harness renders a genuine compile-time rejection as the driver's
// captured stderr, one `<path>:<line>:<col>: <message>` line per
// diagnostic; the regular expression below matches that shape, so the
// captured line number IS the diagnostic's own location.
bool reportsArityMismatchAt(const JitResult& r, int line, int got, int want) {
    const std::string text = diagnosticText(r);
    static const std::regex kRe(
        R"(:(\d+):(\d+): inline-array initializer has (\d+) element\(s\) but the type requires exactly (\d+))");
    std::smatch m;
    if (!std::regex_search(text, m, kRe)) return false;
    return std::stoi(m[1].str()) == line && std::stoi(m[3].str()) == got &&
           std::stoi(m[4].str()) == want;
}

// The shared assertion for every REJECT row: the program is rejected at
// COMPILE TIME (not by a crash, not by a timeout, not by an ASan report) at
// the literal's own line, with the counts §15.4 names.
void expectArityRejected(const JitResult& r, const std::string& source,
                         const std::string& marker, int got, int want) {
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    const int line = lineOf(source, marker);
    BEZEL_EXPECT_TRUE(line > 0);
    BEZEL_EXPECT_TRUE(reportsArityMismatchAt(r, line, got, want));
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

}  // namespace

// ============================================================================
// REJECT ROWS — one per position that admitted a mismatched literal.
// ============================================================================

// Row (1) — the issue's literal repro: the CALL-ARGUMENT position.
//
// `AW(10, [1, 2])` against `xs: [3]int`. On the base the program compiled
// and ran (`n=10 len=3 e0=1 e2=0` / `r=13`): the explicit-argument arm
// zero-fills the aggregate first, so the read was defined but the value was
// not what §15.4 says the program means.
//
// RED on the base: the diagnostic is absent (the program compiles clean).
BEZEL_TEST(inline_array_literal_arity_10224,
           call_argument_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class C
  public static method AW(n: int, xs: [3]int): int
    return xs.Length + n;
  end AW;
  public static method Main(): int
    var r := AW(10, [1, 2]);
    return r;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "AW(10, [1, 2])", /*got=*/2, /*want=*/3);
}

// Row (2) — the NAMED-ARGUMENT position (the same call-argument position,
// §22.5's named spelling).
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           named_argument_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class C
  public static method AW(n: int, xs: [3]int): int
    return xs.Length + n;
  end AW;
  public static method Main(): int
    var r := AW(n := 10, xs := [1, 2]);
    return r;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "AW(n := 10, xs := [1, 2])", /*got=*/2, /*want=*/3);
}

// Row (3) — the CONSTRUCTOR-ARGUMENT position (`new Box([1, 2])` against a
// `[3]int` parameter).
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           constructor_argument_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class Box
  public xs: [3]int;
  public constructor(v: [3]int)
    xs := v;
  end constructor;
end Box;
class C
  public static method Main(): int
    var b := new Box([1, 2]);
    return b.xs.Length;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "new Box([1, 2])", /*got=*/2, /*want=*/3);
}

// Row (4) — the DEFAULT-PARAMETER-VALUE position, TOO FEW.
//
// `xs: [3]int := [1, 2]`. On the base the method compiled clean; the
// default's materialisation helper (`lowerReturnCollectionLiteral`)
// `alloca`s the aggregate and stores only the literal's own elements, so the
// tail slot was UNINITIALISED STACK MEMORY — a call that routes through that
// helper read uninitialised memory (the issue's "Why it matters" half).
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           default_param_value_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class C
  public static method AW(n: int, xs: [3]int := [1, 2]): int
    return xs.Length + n;
  end AW;
  public static method Main(): int
    return AW(10);
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "xs: [3]int := [1, 2]", /*got=*/2, /*want=*/3);
}

// Row (5) — the DEFAULT-PARAMETER-VALUE position, TOO MANY.
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           default_param_value_too_many_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class C
  public static method AW(n: int, xs: [3]int := [1, 2, 3, 4]): int
    return xs.Length + n;
  end AW;
  public static method Main(): int
    return AW(10);
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "xs: [3]int := [1, 2, 3, 4]", /*got=*/4, /*want=*/3);
}

// Row (6) — the RETURN position, TOO FEW.
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           return_statement_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class C
  public static method Make(): [3]int
    return [1, 2];
  end Make;
  public static method Main(): int
    var xs := Make();
    return xs.Length;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "return [1, 2];", /*got=*/2, /*want=*/3);
}

// Row (7) — the RETURN position, TOO MANY: the memory-safety half of the
// issue (#10223's repro). On the base this compiled clean and, at runtime,
// `lowerReturnCollectionLiteral`'s element loop wrote PAST the aggregate (ASan
// stack-buffer-overflow). After the fix it is a compile error, so the
// overflowing program never exists.
//
// RED on the base: the diagnostic is absent (the program compiles clean and
// runs).
BEZEL_TEST(inline_array_literal_arity_10224,
           return_statement_too_many_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class C
  public static method Make(): [3]int
    return [1, 2, 3, 4];
  end Make;
  public static method Main(): int
    var xs := Make();
    return xs.Length;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "return [1, 2, 3, 4];", /*got=*/4, /*want=*/3);
}

// Row (8) — the FIELD INITIALIZER position.
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           field_initializer_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class Holder
  public xs: [3]int := [1, 2];
end Holder;
class C
  public static method Main(): int
    var h := new Holder();
    return h.xs.Length;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "public xs: [3]int := [1, 2];", /*got=*/2, /*want=*/3);
}

// Row (9) — the ASSIGNMENT position, on a FIELD.
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           field_assignment_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class Holder
  public xs: [3]int;
  public constructor()
    xs := [0, 0, 0];
  end constructor;
end Holder;
class C
  public static method Main(): int
    var h := new Holder();
    h.xs := [1, 2];
    return h.xs.Length;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "h.xs := [1, 2];", /*got=*/2, /*want=*/3);
}

// Row (10) — the ASSIGNMENT position, on a LOCAL.
//
// RED on the base: the diagnostic is absent.
BEZEL_TEST(inline_array_literal_arity_10224,
           local_assignment_too_few_rejected_spec_15_4) {
    const std::string src =
        R"BZ(module M;
class C
  public static method Main(): int
    var xs: [3]int := [1, 2, 3];
    xs := [4, 5];
    return xs.Length;
  end Main;
end C;
)BZ";
    auto r = runAot(src);
    expectArityRejected(r, src, "xs := [4, 5];", /*got=*/2, /*want=*/3);
}

// ============================================================================
// CONTROL ROW — the admitting twin (the suite's one boundary control).
// ============================================================================

// The EXACT-COUNT twin of row (10): the same local, the same assignment
// position, the same inline-array target — with the count §15.4 demands.
// It must still COMPILE and RUN, under the checked oracle with the ASan/LSan
// net, over 200 iterations.
//
// This is the suite's boundary control (lane contract §7: at most two gtest
// boundary controls per suite, and only where a corpus case cannot express
// the check — the 200-iteration leak/ASan leg is exactly that). It is RED
// under a plausible wrong fix: one that rejects the exact count too, or one
// that mis-counts the literal's elements.
//
// The other exact-count shapes (one per position) are spec-decided and live
// in the lane's `corpus-candidates/` directory.
BEZEL_TEST(inline_array_literal_arity_10224,
           exact_count_inline_array_runs_200x_control_spec_15_4) {
    auto r = runAotChecked(
        R"BZ(module M;
class C
  public static method Main(): int
    for var i in 0..<200 do
      var xs: [3]int := [1, 2, 3];
      Console.WriteLine($"{xs[0]} {xs[1]} {xs[2]}");
    end for;
    return 0;
  end Main;
end C;
)BZ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "1 2 3\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
