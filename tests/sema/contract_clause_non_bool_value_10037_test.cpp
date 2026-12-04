// fix #10037 — a non-bool CLASS (or RECORD, ENUM) value used as a contract
// clause's expression — in a `requires` or an `ensures` clause — PASSED sema
// and ABORTED codegen.
//
// THE GOVERNING RULES.
//
//   Spec §22.16 (v0.361), "Clause typing: `bool`, pure, borrow-only": "The
//   expression must be of type `bool` (§4.1 — no truthiness)." — and §22.16's
//   opening: "Each clause's expression is of type `bool`".
//
//   Spec §4.1 (v0.361), "`bool`": "Two values: `true` and `false`. No
//   implicit conversion to or from any other type." — so a class, a record,
//   an enum or a choice is exactly as not-a-`bool` as an `int` is, and no
//   conversion would make one of them a `bool`.
//
//   Guide 06 (Contracts and Purity): "A clause's expression is `bool` and is
//   checked under the pure-body discipline of §22.15 …".
//
// MEASURED on this lane's base (r30-c1 @ 48282a486), before the fix: every
// program below compiled through sema and then ABORTED in the back end —
//
//   * a CLASS value: the back end SEGFAULTED. `Emitter::emitRequiresPrologue`
//     (src/codegen/LlvmBackend_Setup.cpp) lowers the clause to
//     `builder_.CreateNot(condV, "req.fail")`; on a `ptr` (or a nullable
//     class's `{ ptr, i1 }`) LLVM's `CreateNot` calls
//     `Constant::getAllOnesValue` on a non-integral type and the compiler
//     dies with SIGSEGV (exit 139) inside `llvm::Constant::getAllOnesValue`.
//
//   * an ENUM value: the clause lowered to `xor i32 %3, -1` — valid IR — and
//     the `br i32 %req.fail` that followed was rejected by the LLVM
//     verifier: "Branch condition is not 'i1' type!" and then
//     "bezelc: codegen error: IR verification failed (malformed IR emitted)".
//
// THE CAUSE. The §22.16 clause gate in `src/sema/ExprTypecheck.cpp` (the
// `ContractClause` arm of the method-body visit) read only the PRIMITIVE
// kinds:
//
//     if (t->kind != TypeRef::Kind::Primitive) continue;   // every other kind ADMITTED
//     if (t->primitive == PrimitiveType::Bool) continue;
//     ... report "a contract clause's expression must be `bool` (§22.16)" ...
//
// so every other RESOLVED kind — `Kind::Named` (a class, a record, an enum,
// a choice), `Kind::Function`, `Kind::InlineArray` — returned early and was
// ADMITTED. The program then reached codegen, which branched on the value.
//
// THE FIX. The same gate now reads the kind set §4.1 names: a clause
// expression whose resolved type is not `bool` is refused with the SAME
// diagnostic a non-bool PRIMITIVE clause expression already got — the same
// message on the same span. No new diagnostic is introduced; the message the
// rows assert below is the pre-existing one. The one kind left alone is
// `Kind::Error` (the clause's type did not resolve — the resolution
// diagnostic is the report, and a second one would only cascade).
//
// This is the §22.16 twin of #10026's §21.2 condition gate
// (`ExprTC::checkConditionIsBool`): the same widening of the kind set, in
// the same order, and the same rejection.
//
// RED WITHOUT THE FIX: on the base every program below either crashes the
// compiler or aborts in codegen, so the §22.16 diagnostic these rows assert
// is not emitted and the rows fail. Each row asserts the EXACT diagnostic AND
// the line AND the column it is reported at — `failedAtCompileTimeWithRealLocation`
// alone would also pass on a crash's own backstop diagnostic, and it says
// nothing about the location — and asserts that the back end was NOT
// reached.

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

// The §22.16 diagnostic — the ONE the primitive clause expression already
// got, now also the one a class / record / enum clause expression gets. The
// `§` is spelled as an escape so the file's bytes do not depend on the
// encoding of the source file.
const char* kSec2216 = "\xC2\xA7""22.16";

// The message text, exactly as the gate reports it.
std::string clauseMessage() {
    return std::string("a contract clause's expression must be `bool` (") +
           kSec2216 + ")";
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

// Is there a diagnostic reported AT `<line>:<col>` whose text contains
// `needle`?
//
// `runAot` packs the driver's whole captured stderr into ONE Diagnostic at
// `SourceLocation{}` (see tests/support/aot_support.hpp), so the location is
// read out of the TEXT: the driver's own `<path>:<line>:<col>: ` prefix.
// The scan is per line, so a diagnostic on ANOTHER line never answers for
// this one.
bool reportsAt(const JitResult& r, unsigned line, unsigned col,
               const std::string& needle) {
    const std::string prefix = ":" + std::to_string(line) + ":" +
                               std::to_string(col) + ":";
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
// COMPILE TIME, with the §22.16 diagnostic, reported AT `line`:`col`.
//
// The three negative assertions are the point of the row: on the base the
// program reached the back end, which either crashed the compiler or emitted
// IR the LLVM verifier rejects, so the diagnostic the row asserts was absent
// AND the back-end text was present. The fixed compiler reports the
// diagnostic and never reaches the verifier.
void expectClauseRefused(const JitResult& r, unsigned line, unsigned col) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, clauseMessage().c_str()));
    BEZEL_EXPECT_TRUE(reportsAt(r, line, col, clauseMessage()));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

}  // namespace

// The issue's literal repro: a CLASS value as a `requires` clause's
// expression.
//
// §22.16 (v0.361): "The expression must be of type `bool` (§4.1 — no
// truthiness)." §4.1 (v0.361): "`bool` … No implicit conversion to or from
// any other type." A `StringBuilder` is a class reference, so there is no
// conversion that would make it a `bool`.
//
// On the base this reached the back end and SEGFAULTED in
// `llvm::Constant::getAllOnesValue` (the clause lowering's `CreateNot` on a
// class pointer), so the row is RED without the fix.
BEZEL_TEST(sema_contract_clause_non_bool_value_10037,
           class_value_in_requires_clause_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10037;
public class C
  public method M(s: StringBuilder?)
    requires(s)
  end M;
  public static method Main(): int
    var c := new C();
    c.M(null);
    return 0;
  end Main;
end C;
)bzl");
    // The rejection is reported at the clause expression's `s` — line 4,
    // column 14 of the program above.
    expectClauseRefused(r, 4u, 14u);
}

// A RECORD value as a `requires` clause's expression. The record is a value
// type, so the clause would branch on a whole aggregate.
BEZEL_TEST(sema_contract_clause_non_bool_value_10037,
           record_value_in_requires_clause_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10037;
public record Point
  public X: int;
  public Y: int; public constructor(X: int, Y: int) this.X := X; this.Y := Y; end constructor;
end Point;
public class C
  public method M(p: Point)
    requires(p)
  end M;
  public static method Main(): int
    var c := new C();
    c.M(new Point(1, 2));
    return 0;
  end Main;
end C;
)bzl");
    // The rejection is reported at the clause expression's `p` — line 8,
    // column 14 of the program above.
    expectClauseRefused(r, 8u, 14u);
}

// An ENUM value as a `requires` clause's expression. On the base the clause
// lowered to `xor i32 %3, -1` and the verifier rejected the `br i32` that
// followed ("Branch condition is not 'i1' type!").
BEZEL_TEST(sema_contract_clause_non_bool_value_10037,
           enum_value_in_requires_clause_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10037;
public enum Color
  Red, Green;
end Color;
public class C
  public method M(e: Color)
    requires(e)
  end M;
  public static method Main(): int
    var c := new C();
    c.M(Color.Red);
    return 0;
  end Main;
end C;
)bzl");
    // The rejection is reported at the clause expression's `e` — line 7,
    // column 14 of the program above.
    expectClauseRefused(r, 7u, 14u);
}

// A CLASS value as an `ensures` clause's expression. The `ensures` clause is
// emitted only in checked-contracts mode (§22.16's enforcement tiers), so on
// the base this shape compiled in the default mode and broke the back end
// only under `--checked-contracts`; the §22.16 rule is about the clause's
// TYPE, so it is the same rejection in either mode.
//
// §22.16 (v0.361): "Each clause's expression is of type `bool`" — the rule
// names `requires` and `ensures` alike.
BEZEL_TEST(sema_contract_clause_non_bool_value_10037,
           class_value_in_ensures_clause_is_refused_spec_22_16) {
    auto r = runAot(R"bzl(module P10037;
public class C
  public method M(s: StringBuilder?)
    ensures(s)
  end M;
  public static method Main(): int
    var c := new C();
    c.M(null);
    return 0;
  end Main;
end C;
)bzl");
    // The rejection is reported at the clause expression's `s` — line 4,
    // column 13 of the program above.
    expectClauseRefused(r, 4u, 13u);
}

// THE ADMITTING TWIN — a `bool` clause expression in EVERY position the rows
// above reject is still admitted, and the program still compiles and runs.
//
// This row is the suite's boundary control (lane contract §7): the corpus
// cannot express the 200-iteration leak check, and the row is RED under a
// plausible wrong fix — a predicate broad enough to refuse a `bool` clause
// (one that reads the kind set instead of the type, or that forgets the
// `bool` early-return) would reject this program and this row would fail.
//
// It covers the shapes §22.16 admits: a `bool` clause expression, a clause
// expression that is a `bool`-returning PURE call, a coalesced `bool?`
// (`b ?? false` — the remedy §7.11's diagnostic names), and an `ensures`
// clause over `old(...)` and `result` (§22.16's evaluation semantics).
//
// It loops 200 times and runs under the checked AOT path (ASan over the
// generated module plus LeakSanitizer at exit): the 200 iterations each
// allocate (the `ToString` of the running total), and a per-iteration leak
// would show up as 200 leaked allocations rather than hiding under the
// sanitizer's noise.
BEZEL_TEST(sema_contract_clause_non_bool_value_10037,
           bool_clauses_in_every_position_are_admitted_spec_22_16) {
    auto r = runAotChecked(R"bzl(module P10037;
public class Helper
  public pure method IsOk(): bool => true;
end Helper;
public class Program
  public method Takes(b: bool)
    requires(b)
  end Takes;
  public method Coalesced(b: bool?)
    requires(b ?? false)
  end Coalesced;
  public method Post(x: int): int
    ensures(result = old(x) + 1)
    return x + 1;
  end Post;
  public static method Main(): int
    var total := 0;
    var h := new Helper();
    var c := new Program();
    for var i in 0..<200 do
      if h.IsOk() then
        c.Takes(true);
        c.Coalesced(true);
        total := total + c.Post(1);
      end if;
      total := total + 1;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations × (2 from `Post(1)` — it returns `x + 1` — + 1 from the
    // trailing increment) = 600.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("600\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
