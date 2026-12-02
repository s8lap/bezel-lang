// Regression tests for issue #10072 — inside a generic EXTENSION block, a
// value of the EXTENDED TYPE's type parameter at one argument position was
// accepted where the BLOCK's own type parameter at a DIFFERENT position was
// required.
//
// THE DEFECT. §26.4 *Type-parameter binding* (v0.361): "In the extended
// type's argument positions, each bare single-segment non-nullable
// identifier introduces a fresh block-level type parameter — always,
// shadowing any same-named type in scope". So inside `extension Pair<P, Q>`
// over `class Pair<K, V>` the block's `P` is the type at argument position 0
// and the block's `Q` the type at argument position 1 — and the extended
// type's own `K` (position 0) and `V` (position 1) are THE SAME two types,
// under two different names. The compiler keeps BOTH vocabularies: the
// block's own signatures use the block's name, while the member-access
// substitution keeps the EXTENDED type's name (`this.a` reads as `K`), and
// that name is not even in scope inside the block (`x: K` there is
// "unresolved type name `K`").
//
// §5.1 (v0.361) lists no conversion between two type parameters: the
// identity row ("every type converts to itself") covers a type parameter
// only at itself, and the type-parameter row covers a parameter at the
// CLASS or INTERFACE its constraints guarantee — not at a sibling
// parameter. §14.2 *Type-parameter bounds* (`where T: U`) is the ONE
// relation §5.1 admits between two type parameters, and §3.6 rule 2 checks
// the body under the weakest assumption its constraints establish. So
// `this.a` (the extended type's `K`, position 0) at a `Q` (the block's
// parameter at position 1) is a compile error AT THE DECLARATION.
//
// WHAT WAS BROKEN. #8808 (the `r30-c1` tip's predecessor) added this
// refusal for classes and DELIBERATELY left extension blocks out: inside
// one, the two vocabularies make a NAME-keyed comparison unable to decide
// "the same type", so the arm EXCLUDED the extended type's parameter names
// and a pair that MIXED the two vocabularies was left alone rather than
// rejected. The exclusion was coarser than the question: it excluded every
// pair, not only the pairs that name the SAME argument position.
//
// MEASURED on the base (`r30-c1` = `e47324105`): the issue's repro compiled
// clean (no diagnostic at all); the same shape over `Pair<int, Box<int>>`
// compiled with only the `internal:` codegen-degradation notes ("codegen
// cannot read member 'v' on receiver of type 'Box'", "return-value
// expression failed to lower to a value … — #2491") and the returned slot
// was read as a `Box<int>` while it held an `int`; and with
// `Pair<int, string>` the same shape ABORTED the IR verifier ("GEP base
// pointer is not a vector or a vector of pointers" / "Load operand must be
// a pointer" → "codegen error: IR verification failed (malformed IR
// emitted; see report above)"). The value reached the use at the wrong
// type.
//
// ORACLE. Every reject row asserts rejection AND the arm's own wording AND
// the diagnostic's COUNT and line:column — the pre-fix failure was itself a
// compile failure (the IR-verifier abort) for one shape, so a bare `!ran`
// would pass on both arms. The one control row RUNS and asserts the exact
// stdout, the exit code and a clean sanitizer leg.
//
// Cite: spec §26.4 *Type-parameter binding*, §5.1, §14.2 *Type-parameter
// bounds*, §3.6 rule 2, v0.361.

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
// line:column — ONE diagnostic.
//
// The AOT harness packs the driver's whole stderr into ONE `Diagnostic` at
// `SourceLocation{}` (see support/aot_support.hpp), so each real diagnostic's
// `<path>:<line>:<col>: ` prefix lives in the MESSAGE TEXT — it is parsed
// there, one output line at a time.
//
// The wording names the two type parameters in the BLOCK's vocabulary — the
// block's `P` (the extended type's `K` at argument position 0) and the
// block's `Q` — because those are the two type parameters OF THE BLOCK, and
// §5.1's row is about two type parameters of one declaration.
void expectRejected(const std::string& program, const char* fromParam,
                    const char* toParam, std::uint32_t line,
                    std::uint32_t column) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+):(\d+): (.*)$)");
    const std::string needle =
        std::string("the type parameter `") + fromParam +
        "` is not implicitly convertible to the type parameter `" + toParam +
        "`";
    std::size_t n = 0;
    std::uint32_t gotLine = 0, gotColumn = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream in(d.message);
        std::string text;
        while (std::getline(in, text)) {
            std::smatch m;
            if (!std::regex_match(text, m, kLoc)) continue;
            if (m[3].str().find(needle) == std::string::npos) continue;
            if (n++ == 0) {
                gotLine = static_cast<std::uint32_t>(std::stoul(m[1].str()));
                gotColumn = static_cast<std::uint32_t>(std::stoul(m[2].str()));
            }
        }
    }
    BEZEL_EXPECT_EQ(n, std::size_t(1));
    BEZEL_EXPECT_EQ(gotLine, line);
    BEZEL_EXPECT_EQ(gotColumn, column);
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

// ── THE ISSUE'S REPRO — an EXPRESSION BODY AT THE WRONG POSITION ───────────
// §26.4 + §5.1: `this.a` (the extended type's `K`, argument position 0) at
// the block's `Q` (argument position 1) is not a conversion. Pre-fix: the
// program compiled CLEAN — no diagnostic at all.
BEZEL_TEST(type_param_to_type_param_10072,
           extension_block_expression_body_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<P, Q>
  public method F(): Q => this.a;   // this.a : Pair's K (position 0) at a Q (position 1) slot
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "P", "Q", 8, 27);
}

// ── THE SAME PAIR AT A `return` STATEMENT ─────────────────────────────────
// The block-bodied form (`{ return this.a; }`), the position the issue's
// `=>` spelling stands for (§22.2: an expression body is spec-equivalent to
// `{ return E; }`).
BEZEL_TEST(type_param_to_type_param_10072,
           extension_block_return_statement_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<P, Q>
  public method F(): Q
    return this.a;
  end F;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "P", "Q", 9, 12);
}

// ── THE SAME PAIR AT A LOCAL INITIALIZER ──────────────────────────────────
// `var q: Q := this.a;` — the local's declared type is the block's `Q`.
BEZEL_TEST(type_param_to_type_param_10072,
           extension_block_local_initializer_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<P, Q>
  public method F(): int
    var q: Q := this.a;
    return 1;
  end F;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "P", "Q", 9, 17);
}

// ── THE SAME PAIR AT A CALL ARGUMENT ──────────────────────────────────────
// `s.Take(this.a)` where `Take`'s parameter is the block's `Q` — the value
// would reach the callee at the wrong type.
BEZEL_TEST(type_param_to_type_param_10072,
           extension_block_argument_rejected_spec_5_1) {
    expectRejected(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
class Sink<T>
  public method Take(x: T): int => 1;
end Sink;
extension Pair<P, Q>
  public method F(): int
    var s := new Sink<Q>();
    return s.Take(this.a);
  end F;
end;
class C
  public static method Main(): int
    using var p := new Pair<int, string>(1, "s");
    return 1;
  end Main;
end C;
)BZ",
        "P", "Q", 13, 19);
}

// ═════════ BOUNDARY CONTROL ═════════════════════════════════════════════════
// §26.4 *Type-parameter binding*: the block's parameter at argument position
// `i` and the EXTENDED TYPE's own parameter at argument position `i` are ONE
// type — the extended type's `K` at position 0 IS the block's `P`, and the
// extended type's `V` at position 1 IS the block's `Q`. §5.1's identity row
// ("every type converts to itself") admits each at itself, so both of these
// members are well-typed and must still compile.
//
// This control is RED under a plausible wrong fix: a fix that compares the
// two vocabularies by NAME (rather than by argument position) would reject
// `this.a` at `P` — the extended type's `K` against the block's `P` — and
// the row would fail. The 200× loop exercises the pair under the sanitizer;
// the program is a RUNNING one (it prints), so its stdout and exit code are
// asserted too.
//
// The other admitting shapes — an extension over a NON-generic type, a
// generic extension METHOD with its own type parameter, and the identity
// pair inside a generic class — are spec-decided and live in the lane's
// `corpus-candidates/` directory, not here (lane contract §7).
BEZEL_TEST(type_param_to_type_param_10072,
           extension_block_same_position_admitting_twin_runs_200x_control) {
    auto r = runAotChecked(
        R"BZ(module M;
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<P, Q>
  public method First(): P => this.a;
  public method Second(): Q => this.b;
end;
class C
  public static method Main(): int
    for var i in 0..<200 do
      using var p := new Pair<int, string>(7, "s");
      Console.WriteLine($"{p.First()} {p.Second()}");
    end for;
    return 0;
  end Main;
end C;
)BZ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "7 s\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}
