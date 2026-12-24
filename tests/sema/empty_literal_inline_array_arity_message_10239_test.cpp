// fix #10239 / spec §15.4 *Collection literals* (v0.376).
//
// THE DEFECT — a DIAGNOSTIC-QUALITY defect, not an admission defect. The
// EMPTY literal `[]` at an INLINE-ARRAY target is correctly REFUSED: §15.4
// admits the empty literal "for every collection target listed above … but
// is always rejected for inline arrays (a literal must supply exactly N ≥ 1
// elements, §15.1)". But the refusal carried the GENERIC "the target is not
// on §15.4's list" message, which contradicts itself at an inline array —
// the message's own list of admissible targets NAMES an inline array FIRST
// ("an inline array `[N]T`, `Array<T>`/`OwningArray<T>`, …"), and the
// remedy it offers ("name one of those as the target type and assign that")
// is already satisfied:
//
//     a.bzl:4:22: a collection literal `[...]` cannot target the type `[3]int`
//     — §15.4 admits only a concrete collection target (an inline array
//     `[N]T`, `Array<T>`/`OwningArray<T>`, `Set`, `Stack`, `Queue`,
//     `LinkedList`, `Dictionary`, or a type declaring the `FromCollectionLiteral`
//     static factory); name one of those as the target type and assign that
//     (§15.4)
//
// The rule that applies is §15.4's ARITY rule, and the tree ALREADY has its
// wording (the inline-array arity report in
// `checkCollectionLiteralElementAssignability`, #950's):
//
//     inline-array initializer has 0 element(s) but the type requires
//     exactly 3 (`[3]…`) (§15.4)
//
// THE FIX. `reportCollectionLiteralBadTarget` (src/sema/ExprTypecheck_Calls.cpp)
// reports that ONE wording at an inline-array target, so one rule has one
// wording and every position that binds a literal to an inline array says
// what is actually wrong — the literal supplies 0 elements and the type
// requires N. The generic wording is UNCHANGED for every other target (a
// `string`, an `int`, a `SortedDictionary`, an imported generic user type):
// only the inline-array arm is new.
//
// Every row below is RED on the base (the base reports the generic wording)
// and GREEN with the fix. Each row asserts BOTH halves: the arity wording
// IS present, and the generic wording is NOT.
//
// The ORACLE is `runAot` (the strict AOT path). A rejected program never
// runs, so the rows assert the compile-time refusal and its location — the
// line the literal is written on, because a refusal reported at some other
// place would not pin the rule.

#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated.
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

// §15.4's arity wording, as the tree spells it (#950's).
constexpr const char* kArity =
    "inline-array initializer has 0 element(s) but the type requires "
    "exactly 3";

// The generic "the target is not on §15.4's list" wording — the one this
// fix replaces AT AN INLINE-ARRAY TARGET, and the one it leaves alone
// everywhere else.
constexpr const char* kBadTarget =
    "a collection literal `[...]` cannot target the type";

// True iff the result carries the arity diagnostic, reporting it at `line`
// — the line the literal is written on.
bool reportsArityAt(const JitResult& r, int line) {
    const std::string text = diagnosticText(r);
    static const std::regex kRe(
        R"(:(\d+):(\d+): inline-array initializer has (\d+) element\(s\) but the type requires exactly (\d+))");
    std::smatch m;
    if (!std::regex_search(text, m, kRe)) return false;
    return std::stoi(m[1].str()) == line && std::stoi(m[3].str()) == 0 &&
           std::stoi(m[4].str()) == 3;
}

// How many diagnostics carry `needle`.
int countWith(const JitResult& r, const std::string& needle) {
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            ++n;
    return n;
}

// The shared assertion for every row: the program is rejected at COMPILE
// TIME (not by a crash, not by a timeout) at the literal's own line, with
// §15.4's arity wording — and NOT with the generic wording, which
// contradicts itself at an inline-array target.
void expectArityWording(const JitResult& r, const std::string& source,
                        const std::string& marker) {
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    const int line = lineOf(source, marker);
    BEZEL_EXPECT_TRUE(line > 0);
    BEZEL_EXPECT_TRUE(reportsArityAt(r, line));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find(kBadTarget) == std::string::npos);
}

}  // namespace

// ============================================================================
// The positions that bind a literal to an inline-array target.
// ============================================================================

// The issue's own repro: the LOCAL-DECLARATION position.
BEZEL_TEST(empty_literal_inline_array_arity_message_10239,
           local_declaration_reports_arity_spec_15_4) {
    const std::string src =
        "module M; public class Program "
        "public static method Main(): int "
        "var a: [3]int := []; "
        "return 0; end Main; end Program;";
    JitResult r = runAot(src);
    expectArityWording(r, src, "var a: [3]int := [];");
    // ONE diagnostic for the one rule (§15.4's arity) — the generic wording
    // is gone, and the arity wording is not repeated.
    BEZEL_EXPECT_EQ(countWith(r, kArity), 1);
}

// The CALL-ARGUMENT position.
BEZEL_TEST(empty_literal_inline_array_arity_message_10239,
           call_argument_reports_arity_spec_15_4) {
    const std::string src =
        "module M; public class Program "
        "public static method Take(a: [3]int): int "
        "return a[0]; end Take; "
        "public static method Main(): int "
        "Console.WriteLine(Take([])); "
        "return 0; end Main; end Program;";
    JitResult r = runAot(src);
    expectArityWording(r, src, "Take([])");
    BEZEL_EXPECT_EQ(countWith(r, kArity), 1);
}

// The RETURN position.
BEZEL_TEST(empty_literal_inline_array_arity_message_10239,
           return_reports_arity_spec_15_4) {
    const std::string src =
        "module M; public class Program "
        "public static method Make(): [3]int "
        "return []; end Make; "
        "public static method Main(): int "
        "return 0; end Main; end Program;";
    JitResult r = runAot(src);
    expectArityWording(r, src, "return [];");
    BEZEL_EXPECT_EQ(countWith(r, kArity), 1);
}

// The FIELD-INITIALIZER position.
BEZEL_TEST(empty_literal_inline_array_arity_message_10239,
           field_initializer_reports_arity_spec_15_4) {
    const std::string src =
        "module M; public class Holder "
        "public Xs: [3]int := []; "
        "public constructor() end constructor; end Holder; "
        "public class Program "
        "public static method Main(): int "
        "return 0; end Main; end Program;";
    JitResult r = runAot(src);
    expectArityWording(r, src, "public Xs: [3]int := [];");
    BEZEL_EXPECT_EQ(countWith(r, kArity), 1);
}

// The DEFAULT-PARAMETER-VALUE position — the one that reported BOTH
// wordings on the base (the generic one and the arity one). One rule has one
// wording: exactly ONE diagnostic, and it is the arity one.
BEZEL_TEST(empty_literal_inline_array_arity_message_10239,
           default_parameter_value_reports_arity_spec_15_4) {
    const std::string src =
        "module M; public class Program "
        "public static method Take(a: [3]int := []): int "
        "return a[0]; end Take; "
        "public static method Main(): int "
        "Console.WriteLine(Take()); "
        "return 0; end Main; end Program;";
    JitResult r = runAot(src);
    expectArityWording(r, src, "a: [3]int := []");
    BEZEL_EXPECT_EQ(countWith(r, kArity), 1);
}

// The LAMBDA-BODY position.
BEZEL_TEST(empty_literal_inline_array_arity_message_10239,
           lambda_body_reports_arity_spec_15_4) {
    const std::string src =
        "module M; public class Program "
        "public static method Main(): int "
        "var f: (() -> [3]int) := lambda() => []; "
        "return 0; end Main; end Program;";
    JitResult r = runAot(src);
    expectArityWording(r, src, "lambda() => []");
    BEZEL_EXPECT_EQ(countWith(r, kArity), 1);
}
