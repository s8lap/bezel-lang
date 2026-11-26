// Spec-derived regression tests for issue #9519 — an EXTENSION method that
// declares a DEFAULT parameter value is not found at the call site when the
// argument is OMITTED (a false arity refusal, §26.5 / §22.5).
//
// THE RULE. §22.5 *Optional parameters and named arguments* (v0.360): "Every
// parameter that declares no default must be bound, positionally or by name;
// leaving one unbound is the opposite disposition from binding one twice —
// it makes the candidate inapplicable (§22.6), so at an overloaded name an
// applicable sibling still resolves and the error is reported only where no
// candidate survives." So a formal the call does NOT supply takes its
// declared default, and a call that omits a trailing defaulted parameter is
// a LEGAL call.
//
// §26.5 *Resolution* rule 2 (v0.360) sends a call whose name is not an
// instance member to the extension blocks; §26.5.1 *Specificity ordering*
// (v0.360) ranks "the applicable candidates: extension members of the called
// name that match the call's arity and argument types". "Match the call's
// arity" is §22.5's question — does the call's argument list BIND to the
// member's parameter list — not "does the supplied count equal the formal
// count".
//
// WHAT WAS BROKEN. `ExprTC::lookupExtensionMember` (src/sema/ExprTypecheck.cpp)
// filtered a name-matched extension member by comparing the member's FORMAL
// count with the call's SUPPLIED count:
//
//     if (ms && ms->params.size() != static_cast<std::size_t>(arity))
//         continue;
//
// `ms->params.size()` is the formal count (1 for `M(a: int := 0)`) and
// `arity` is the number of arguments SUPPLIED at the call site (0 when the
// default is taken), so the member was dropped from the candidate set and the
// call was refused with "no extension method `M` on type `K` takes 0
// argument(s) (§26.5)" — for a member declared exactly as written. The
// ordinary member path does NOT have this shape: §22.6's defaulted-arity
// tie-break counts a DEFAULTED parameter as optional, so the class-method
// twin of the same declaration compiles and runs.
//
// MEASURED on r30-c1 (the base of this branch), with the real `bezelc`:
//   the issue's repro (`k.M()`, 0 arguments) -> REJECTED, "no extension
//     method `M` on type `K` takes 0 argument(s) (§26.5)"
//   the same program with `k.M(7)`         -> compiles and prints `7`
//   the same member declared in a CLASS    -> compiles; `k.M()` prints `0`
//
// The rows below are RED on that base: the extension-only programs are
// REJECTED there, so the "it ran and printed this" assertions fail.
//
// The last two rows are the suite's BOUNDARY CONTROLS, green on the base
// and each RED under a plausible wrong fix (named in the commit body):
//   * a call with TOO FEW arguments for a member that declares NO default is
//     still refused, with §26.5's arity wording;
//   * §26.5 rule 1 — an INSTANCE member wins BY NAME over a same-named
//     extension, whatever the extension's arity.
//
// The first row is on the CHECKED AOT path, looped 200 times, and asserts the
// stdout, the exit code and a zero-leak assertion: it is the one check a
// conformance-corpus case cannot express (a per-call leak over 200
// iterations, under ASan).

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

// §26.5's arity refusal, in the wording the lookup's own caller emits: "no
// extension method `M` on type `K` takes N argument(s) (§26.5)". It is the
// diagnostic a call that supplies TOO FEW arguments for a member that
// declares no default must still get (§22.5: an unbound REQUIRED parameter
// makes the candidate inapplicable).
bool reportsExtensionArityMismatch(const JitResult& r, const char* member,
                                    const char* type, const char* arity) {
    const std::string text = diagnosticText(r);
    return text.find(std::string("no extension method `") + member + "`") !=
               std::string::npos &&
           text.find(std::string("on type `") + type + "`") !=
               std::string::npos &&
           text.find(std::string("takes ") + arity + " argument(s)") !=
               std::string::npos &&
           text.find("(§26.5)") != std::string::npos;
}

}  // namespace

// THE ISSUE'S REPRO, VERBATIM — the extension member declares a default and
// the call site OMITS the argument, so the default is taken (§22.5). The
// program runs 200 times on the checked AOT path (ASan over the generated
// module plus LeakSanitizer at exit) and prints the default's value (`0`) and
// the supplied argument's value (`7`).
//
// On the base compiler this program was REJECTED ("no extension method `M`
// on type `K` takes 0 argument(s) (§26.5)"), so the row was red there.
BEZEL_TEST(sema_extension_default_param_9519,
           issue_repro_omitted_default_argument_runs) {
    auto r = runAotChecked(R"bzl(module M;
class K
  public V: int := 3;
end K;
extension K
  public method M(a: int := 0): int => a;
end;
class C
  public static method Main(): int
    var k := new K();
    var total := 0;
    for var i in 0..<200 do
      total := total + k.M();
    end for;
    Console.WriteLine(total);
    Console.WriteLine(k.M(7));
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n7\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// A GENERIC extension block (§26.4): the block's own type parameter is bound
// by the receiver, and the member's defaulted parameter is taken when the
// call omits it (§22.5). The class-method twin of this shape is admitted
// today; the extension twin was refused with §26.5's arity wording.
//
// RED on the base: "no extension method `Describe` on type `Box` takes 0
// argument(s) (§26.5)".
BEZEL_TEST(sema_extension_default_param_9519,
           generic_extension_omitted_default_argument_runs) {
    auto r = runAot(R"bzl(module M;
class Box<T>
  public V: T;
  public constructor(v: T)
    V := v;
  end constructor;
end Box;
extension Box<T>
  public method Describe(prefix: string := "v"): string => prefix;
end;
class C
  public static method Main(): int
    var b := new Box<int>(42);
    Console.WriteLine(b.Describe());
    Console.WriteLine(b.Describe("x"));
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("v\nx\n"));
}

// TWO defaulted parameters: the call omits BOTH (both take their defaults)
// and omits ONE (the other is supplied). §22.5's binding admits each — the
// unbound formals are defaulted ones.
//
// RED on the base: the 0-argument call was refused with "no extension method
// `M` on type `K` takes 0 argument(s) (§26.5)" and the 1-argument call with
// "… takes 1 argument(s) (§26.5)".
BEZEL_TEST(sema_extension_default_param_9519,
           two_defaults_omitting_one_and_both_runs) {
    auto r = runAot(R"bzl(module M;
class K
  public V: int := 3;
end K;
extension K
  public method M(a: int := 1, b: int := 2): int => a * 10 + b;
end;
class C
  public static method Main(): int
    var k := new K();
    Console.WriteLine(k.M());
    Console.WriteLine(k.M(5));
    Console.WriteLine(k.M(5, 6));
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("12\n52\n56\n"));
}

// A BUILT-IN head: the extension is declared over `string` (stdlib §9.6's
// type) and the call omits the defaulted parameter, so the default is taken
// (§22.5). The extension's name is one `string` does NOT declare — §26.5
// rule 1 blocks an extension only for a name the receiver's own type
// declares, and `string` declares `Length` / `Substring` / `ToUpper`, not
// `Shout`.
//
// RED on the base: the 0-argument call was refused with "string member
// `.Shout` is not yet supported in codegen" (§26.5's string-receiver
// catch-all, reached because the arity filter had dropped the member).
BEZEL_TEST(sema_extension_default_param_9519,
           string_head_extension_omitted_default_argument_runs) {
    auto r = runAot(R"bzl(module M;
extension string
  public method Shout(suffix: string := "!"): string => this + suffix;
end;
class C
  public static method Main(): int
    var s: string := "hi";
    Console.WriteLine(s.Shout());
    Console.WriteLine(s.Shout("?"));
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("hi!\nhi?\n"));
}

// BOUNDARY CONTROL 1 — a call with TOO FEW arguments for a member that
// declares NO default is still refused, with §26.5's arity wording. §22.5:
// "Every parameter that declares no default must be bound" — `b` is unbound
// and has no default, so the candidate is inapplicable and the call names
// the arity that no form of the member takes.
//
// GREEN on the base (the arity filter refused it there too) and RED under a
// plausible wrong fix — one that admits any arity below the formal count, or
// one that drops §26.5's arity-specific wording for "no member".
BEZEL_TEST(sema_extension_default_param_9519,
           too_few_arguments_without_default_still_rejected) {
    auto r = runAot(R"bzl(module M;
class K
  public V: int := 3;
end K;
extension K
  public method M(a: int, b: int): int => a + b;
end;
class C
  public static method Main(): int
    var k := new K();
    Console.WriteLine(k.M(1));
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reportsExtensionArityMismatch(r, "M", "K", "1"));
}

// BOUNDARY CONTROL 2 — §26.5 rule 1 (v0.360): "Instance members win — by
// name. If `x`'s declared type (or any base type) *declares* any instance
// member named `Foo` — of any arity, applicability, or accessibility —
// instance resolution is committed and extension blocks are **never
// consulted** for that name on that receiver." The class declares `M` (no
// parameters) and an extension block declares a same-named `M` with a
// DEFAULTED parameter; the call omits the argument, so the extension is
// applicable — and the rule still commits to the instance member. The program
// prints the INSTANCE member's value (`1`), never the extension's (`2`).
//
// GREEN on the base (the instance member won there too) and RED under a
// plausible wrong fix — one that consults the extension blocks before the
// instance lookup, or one that lets the default-aware arity test bypass
// §26.5 rule 1.
BEZEL_TEST(sema_extension_default_param_9519,
           instance_member_wins_over_defaulted_extension) {
    auto r = runAot(R"bzl(module M;
class K
  public method M(): int => 1;
end K;
extension K
  public method M(a: int := 0): int => 2;
end;
class C
  public static method Main(): int
    var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1\n"));
}
