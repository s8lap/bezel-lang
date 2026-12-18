// §12.8 / §22.10 / §9.1 / §9.3 (issue #10786, v0.363): a GENERIC RECORD's
// declared body constructor that chains `this(...)` to ITSELF is REFUSED —
// the same self-chain in a generic CLASS is already refused.
//
// THE GOVERNING TEXT. §12.8 (v0.363) "Constructor chaining":
//
//   "`this(...)` chains to another constructor in the same type, and the
//   chain must end: following each constructor's `this(...)` to the
//   constructor it resolves to (§22.6) — resolved at the declaration, not
//   per instantiation — must reach a constructor that does not chain with
//   `this(...)`. A constructor that reaches itself — directly or through
//   other constructors of the type — is a compile error at its declaration,
//   reported naming the participating constructors, as for an inheritance
//   cycle (§12.10)."
//
// The rule is stated for "the same TYPE" (a record is a type), it is
// resolved AT THE DECLARATION, and a constructor that reaches ITSELF is a
// compile error at its declaration.
//
// WHAT THE DEFECT WAS (MEASURED on the base r30-c1 @ 7c2bb4211). The
// resolver's #3793 arity heuristic (`Resolver::checkTypeConstructorChains`,
// TypeResolution_Checks.cpp) reports a DIRECT self-chain for a type WITHOUT
// a primary constructor. It cannot report it for a type WITH one: the
// primary carries no ConstructorSymbol, so an arity match would read a
// LEGAL chain to the primary as a self-chain whenever the arities coincide
// (#4999) — and the heuristic therefore EXEMPTS every primary-having type,
// class or record, outright.
//
// So a direct self-chain in a primary-having type reached NO check at all:
// the #3793 heuristic is exempt, the #4791 deferral's domain is the NAMED
// chains (`deferredNamedThisChain` returns null for a primary-having type),
// and the #5151 chain-cycle walk resolves a chain over "another constructor"
// (§12.8), so it finds only a cycle THROUGH other constructors — never the
// direct one.
//
// The issue's repro:
//
//   record R<T>(X: T)
//     public constructor(x: int?)
//       this((x ?? 0) + 1000);
//     end constructor;
//   end R;
//
// compiled CLEAN on the base (no diagnostic at any severity). At the
// declaration `int` does not convert to the open `T` (§3.6 rule 2), so the
// primary `(X: T)` is NOT applicable and the chain resolves to the declared
// constructor itself. The SAME chain in `class K<T>` was refused on the
// base, with "`this(...)` constructor chain call in `K` chains to the
// constructor itself; a constructor cannot chain to its own constructor
// (§22.10)" — a silent-acceptance inconsistency between a class and a
// record.
//
// WHAT THE FIX DOES. `ExprTC::checkConstructorChainCycles`
// (ExprTypecheck_Calls.cpp) decides the DIRECT self-chain for a type WITH a
// primary, where the chain's ARGUMENT types are in hand: a `this(...)`
// chain that reaches NO other constructor of the type — no sibling, and not
// the primary — but does reach the constructor that contains it is a
// self-chain, and §12.8 refuses it at its declaration. The diagnostic is
// the resolver's own #3793 text, so a record and a class read the same.
//
// THE ADMITTING SIDE. Three shapes must stay admitted, and they are the
// ones a plausible wrong fix would break: a fix that refuses a `this(...)`
// chain in a primary-having type whenever the chain's arity matches the
// containing constructor's — without asking whether the PRIMARY accepts the
// chain's arguments (§5.1 at the declaration) — would reject the non-generic
// twin, the generic record whose chain reaches a DIFFERENT constructor, and
// the generic record whose chain reaches the PRIMARY. They are the boundary
// controls below; the admitting shapes a corpus case can express are also
// left in the lane's probe directory under `corpus-candidates/`.

#include <cstdio>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasError(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

void dumpDiagnostics(const JitResult& r) {
    std::fprintf(stderr, "  diagnostics (count=%zu):\n",
                 r.diagnostics.diagnostics().size());
    for (const auto& d : r.diagnostics.diagnostics())
        std::fprintf(stderr, "    [%s]\n", d.message.c_str());
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The §22.10 self-chain diagnostic's two stable fragments — the same text
// the generic CLASS twin gets, so the two read alike. Pin both separately:
// the "cannot chain to its own constructor" phrase names the rule, and the
// "§22.10" citation pins the section.
constexpr const char* kSelfChainDiag =
    "chains to the constructor itself; a constructor cannot chain to its own "
    "constructor";
constexpr const char* kSection22_10 = "§22.10";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — REJECT: the issue's repro, verbatim. A GENERIC record's declared
// body constructor whose `this(...)` chain's argument (`int`) does not
// convert to the open `T` reaches no other constructor — the primary
// `(X: T)` is not applicable at the declaration and there is no sibling —
// so the chain resolves to the constructor that contains it, and §12.8
// refuses it AT THE DECLARATION.
//
// On the base this program COMPILES CLEAN and RUNS: the row is RED without
// the fix.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_this_chain_self_10786,
           rejects_generic_record_self_chain_spec_12_8) {
    auto r = runAot(R"(
module M;
record R<T>(X: T)
  public constructor(x: int?)
    this((x ?? 0) + 1000);
  end constructor;
end R;
class Program
  public static method Main(): int
    Console.WriteLine(new R<int>(5).ToString());
    return 0;
  end Main;
end Program;
)");
    if (!hasError(r, kSelfChainDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasError(r, kSelfChainDiag));
    BEZEL_EXPECT_TRUE(hasError(r, kSection22_10));
    // The rejection is a COMPILE-TIME refusal at a real source location, not
    // a crash and not a runtime diagnostic.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // Belt-and-braces: the program MUST NOT have run.
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// Row 2 — ACCEPT: the NON-GENERIC twin of the issue's repro. `record R(X:
// int)`'s primary `(X: int)` DOES accept the chain's `int` argument, so the
// chain reaches the primary and §12.8's rule is satisfied. The row also
// pins the VALUE the chain produces (the chain's `int` argument reaches the
// field) and runs 200 rounds under ASan/LSan.
//
// This row is GREEN on the base and on the fix; it is a boundary control,
// and it is RED under the plausible wrong fix named above (one that refuses
// the chain without asking whether the primary accepts it).
// ---------------------------------------------------------------------------
BEZEL_TEST(record_this_chain_self_10786,
           non_generic_twin_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module M;
record R(X: int)
  public constructor(x: int?)
    this((x ?? 0) + 1000);
  end constructor;
end R;
class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      total := total + new R(x := i).X;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)");
    if (!r.ran) dumpDiagnostics(r);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 rounds x (i + 1000) for i in 0..<200 = 19 900 + 200 000.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("219900\n"));
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 3 — ACCEPT: the two GENERIC shapes that must stay admitted.
//
//  * `RA<T>`'s body constructor chains to a DIFFERENT constructor (`this(v,
//    7)` reaches the sibling `(v: T, n: int)`), and
//  * `RB<T>`'s body constructor chains to the PRIMARY (`this(v)` reaches
//    `(X: T)`, because the chain's argument is itself a `T`).
//
// Both run 200 rounds under ASan/LSan and print the field's value. This row
// is GREEN on the base and on the fix; it is a boundary control, and it is
// RED under the plausible wrong fix named above.
// ---------------------------------------------------------------------------
BEZEL_TEST(record_this_chain_self_10786,
           generic_record_chain_to_other_ctor_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module M;
record RA<T>(X: T)
  public constructor(v: T, k: int?, e: int?)
    this(v, 7);
  end constructor;
  public constructor(v: T, n: int)
    X := v;
  end constructor;
end RA;
record RB<T>(X: T)
  public constructor(v: T, k: int?)
    this(v);
  end constructor;
end RB;
class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      total := total + new RA<int>(i).X;
      total := total + new RA<int>(i, 3).X;
      total := total + new RB<int>(i).X;
      total := total + new RB<int>(i, 7).X;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)");
    if (!r.ran) dumpDiagnostics(r);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 rounds x 4 fields, each holding i = 19 900 in all.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("79600\n"));
    assertNoLeak(r);
}
