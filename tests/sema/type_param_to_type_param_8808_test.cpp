// Regression tests for issue #8808 — in a generic body a value of ONE type
// parameter was accepted where a DIFFERENT, unrelated type parameter was
// required.
//
// THE DEFECT. §5.1's implicit reference conversions are a CLOSED list —
// identity, class to base class, any type to `Object`, a type to an interface
// it implements, interface to extended interface, "a type parameter to an
// interface or class its constraints guarantee conformance to" (§14.2), and
// §12.9's variance-induced conversions. TWO type parameters of the same
// declaration are NONE of those rows: the identity row ("every type converts
// to itself") covers `T` at a `T`, and the type-parameter row covers a
// parameter at the CLASS or INTERFACE its constraints guarantee — not at a
// sibling parameter. §14.2 *Type-parameter bounds* gives `where T: U` SUBTYPE
// semantics, so a `T`-typed value IS a `U`-typed value under that clause —
// and only under it.
//
// The pair is a declaration-less Named on BOTH sides, so every
// declaration-keyed arm in `checkAssignable` skips it and the function's
// final "Mixed / generic-parameter / null-literal cases: skip" catch-all
// ACCEPTED it. MEASURED on the base (`r30-c1` = 48282a486):
//
//   * `var x: U := a;` (a: T) compiled with only the `internal:` note
//     "lowerLocalDecl's initializer expression failed to lower … (degraded to
//     a zero-initialized value) — #2434" and printed `1`;
//   * `i.Put(a, b)` over `i: IM<U, T>` compiled and SEGVed under ASan in
//     `bz$M.Impl$Put` — the arguments reach the witness at the WRONG types.
//
// WHAT THE DOCUMENTS REQUIRE. §3.6 rule 2 (v0.361): "A generic body
// type-checks under the weakest assumption its constraints establish". Under
// NO constraint, `T` and `U` are distinct types with no conversion between
// them, so each program below is a compile error AT THE DECLARATION (the body
// is checked once, against the parameters abstract — not per substitution).
// §14.2 *Type-parameter bounds* (v0.361): "a substitution S for `T` satisfies
// `where T: U` exactly when S is non-nullable and is a *subtype of* the
// substitution for `U` — identical to it, a class derived from a class
// substitution (§12), or a type conforming to an interface substitution — and
// by these three relations only".
//
// ORACLE. Every reject row asserts rejection AND the arm's own wording AND
// the diagnostic's COUNT and line:column — the pre-fix failure was itself a
// compile failure (the IR-verifier abort) for one shape, so a bare `!ran`
// would pass on both sides. The one control row RUNS and asserts the exact
// stdout, the exit code and a clean sanitizer leg.
//
// Cite: spec §5.1, §14.2 *Type-parameter bounds*, §3.6 rule 2, v0.361.

#include "support/aot_support.hpp"  // runAot, runAotChecked
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <cstdint>
#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The arm's own wording — unique in src/ — is matched literally in
// `expectRejected` below, so a row cannot pass on some other diagnostic that
// happens to reject the program.

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program is rejected, with the arm's wording, at exactly the expected
// line:column positions — once per expected rejection.
//
// The AOT harness packs the driver's whole stderr into ONE `Diagnostic` at
// `SourceLocation{}` (see support/aot_support.hpp), so each real diagnostic's
// `<path>:<line>:<col>: ` prefix lives in the MESSAGE TEXT — it is parsed
// there, one output line at a time.
struct Rejection {
    const char* fromParam;
    const char* toParam;
    std::uint32_t line;
    std::uint32_t column;
};

void expectRejected(const std::string& program,
                    const std::vector<Rejection>& expected) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+):(\d+): (.*)$)");
    // One bucket per expected rejection: the positions at which the arm's
    // wording for THAT parameter pair was reported.
    std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> found(
        expected.size());
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream in(d.message);
        std::string text;
        while (std::getline(in, text)) {
            std::smatch m;
            if (!std::regex_match(text, m, kLoc)) continue;
            for (std::size_t i = 0; i < expected.size(); ++i) {
                const std::string needle =
                    std::string("the type parameter `") +
                    expected[i].fromParam +
                    "` is not implicitly convertible to the type parameter `" +
                    expected[i].toParam + "`";
                if (m[3].str().find(needle) == std::string::npos) continue;
                found[i].emplace_back(
                    static_cast<std::uint32_t>(std::stoul(m[1].str())),
                    static_cast<std::uint32_t>(std::stoul(m[2].str())));
            }
        }
    }
    for (std::size_t i = 0; i < expected.size(); ++i) {
        BEZEL_EXPECT_EQ(found[i].size(), std::size_t(1));
        if (found[i].empty()) continue;
        BEZEL_EXPECT_EQ(found[i][0].first, expected[i].line);
        BEZEL_EXPECT_EQ(found[i][0].second, expected[i].column);
    }
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const bezel::test::JitResult& r) {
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

}  // namespace

// ── THE ISSUE'S REPRO 1 — a LOCAL INITIALIZER ───────────────────────────────
// §3.6 rule 2 + §5.1: `a: T` at a `U` slot is not a conversion. Pre-fix:
// compiled, printed `1`, and the slot was ZERO-INITIALIZED (the `internal:`
// #2434 note).
BEZEL_TEST(type_param_to_type_param_8808,
           local_initializer_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
public class Program
  public static method F<T, U>(a: T, b: U): int
    var x: U := a;
    return 1;
  end F;
  public static method Main()
    Console.WriteLine(Program.F<int, string>(3, "s"));
  end Main;
end Program;
)BZ",
        {{"T", "U", 4, 17}});
}

// ── AN ASSIGNMENT ───────────────────────────────────────────────────────────
// The same pair at an assignment position (`x := a;` with `x: U`).
BEZEL_TEST(type_param_to_type_param_8808, assignment_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
public class Program
  public static method F<T, U>(a: T, b: U): int
    var x: U;
    x := a;
    return 1;
  end F;
  public static method Main()
    Console.WriteLine(Program.F<int, string>(3, "s"));
  end Main;
end Program;
)BZ",
        {{"T", "U", 5, 10}});
}

// ── AN ARGUMENT ─────────────────────────────────────────────────────────────
// The argument position of a call whose parameter is declared at the
// enclosing body's `U` (through a generic class receiver, so the parameter
// type is the enclosing body's own `U`).
BEZEL_TEST(type_param_to_type_param_8808, argument_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
public class Sink<T, U>
  public method Take(x: U): int => 1;
end Sink;
public class Program
  public static method F<T, U>(s: Sink<T, U>, a: T): int
    return s.Take(a);
  end F;
  public static method Main()
    Console.WriteLine(Program.F<int, string>(new Sink<int, string>(), 3));
  end Main;
end Program;
)BZ",
        {{"T", "U", 7, 19}});
}

// ── A RETURN ────────────────────────────────────────────────────────────────
// The same pair at a return position (`return a;` with the result type `U`).
// Pre-fix this reached codegen and aborted the IR verifier ("Function return
// type does not match operand type of return inst!").
BEZEL_TEST(type_param_to_type_param_8808, return_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
public class Program
  public static method F<T, U>(a: T, b: U): U
    return a;
  end F;
  public static method Main()
    Console.WriteLine(Program.F<int, string>(3, "s"));
  end Main;
end Program;
)BZ",
        {{"T", "U", 4, 12}});
}

// ── THE ISSUE'S REPRO 2 — an ARGUMENT THROUGH A GENERIC-INTERFACE RECEIVER ─
// `i.Put` wants `(U, T)` and is handed `(T, U)`. Pre-fix: compiled, then
// SEGVed under ASan in `bz$M.Impl$Put` (the witness ran with the arguments
// at the wrong types). TWO diagnostics — one per argument — at the two
// argument positions of the call.
BEZEL_TEST(type_param_to_type_param_8808,
           generic_interface_receiver_argument_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
public interface IM<T, U>
  method Put(a: T, b: U): string;
end IM;
public class Impl: IM<int, string>, IM<string, int>
  public constructor() end constructor;
  public method Put(a: int, b: string): string => $"IS {a + 1} {b.Length}";
  public method Put(a: string, b: int): string => $"SI {a.Length} {b + 1}";
end Impl;
public class Program
  public static method Use<U, T>(i: IM<U, T>, a: T, b: U): string => i.Put(a, b);
  public static method Main()
    var t := new Impl();
    Console.WriteLine(Program.Use<int, string>(t, "ss", 4));
  end Main;
end Program;
)BZ",
        {{"T", "U", 11, 76}, {"U", "T", 11, 79}});
}

// ═════════ BOUNDARY CONTROL ═════════════════════════════════════════════════
// §14.2 *Type-parameter bounds*: `where T: U` gives the clause SUBTYPE
// semantics, so a `T`-typed value IS a `U`-typed value INSIDE the body — the
// one relation §5.1's type-parameter row admits between two type parameters.
// The instantiation `F<Dog, Animal>` satisfies the clause (`Dog` is derived
// from `Animal`, §12), so the constraint holds there.
//
// This control is RED under a plausible wrong fix: a fix that rejects every
// two-type-parameter pair (i.e. one that ignores the `where` chain) makes this
// program fail to compile, so the row fails. The 200× loop exercises the
// conversion under the sanitizer; the program is a RUNNING one (it prints),
// so its stdout and exit code are asserted too.
//
// The other admitting twins — `T` at `T` (§5.1's identity row), `T` at
// `Object` ("any type to `Object`"), and `T` at `T?` (§5.1's "Nullable
// conversions") — are spec-decided and live in the lane's
// `corpus-candidates/` directory, not here (lane contract §7).
BEZEL_TEST(type_param_to_type_param_8808,
           where_bound_admitting_twin_runs_200x_control) {
    auto r = runAotChecked(
        R"BZ(module M;
public class Animal
end Animal;
public class Dog: Animal
end Dog;
public class Program
  public static method F<T, U>(a: T, b: U): int where T: U
    var x: U := a;
    return 1;
  end F;
  public static method Main()
    for var i in 0..<200 do
      Console.WriteLine(Program.F<Dog, Animal>(new Dog(), new Animal()));
    end for;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "1\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}
