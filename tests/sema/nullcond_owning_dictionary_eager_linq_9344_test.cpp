// Regression for #9344 — the `?.` spelling of stdlib §5's EAGER
// element-access tier on an `OwningDictionary<K, V>` receiver was ADMITTED,
// while the `.` spelling REFUSED it.
//
// THE ISSUE (silent acceptance, §26.5 rule 2, stdlib §4.9 / §5, v0.359).
// stdlib §4.9 (v0.359) is explicit that `OwningDictionary<K, V>`'s
// conformance is `IDisposable` ONLY — "not
// `IOwningCollection<DictionaryEntry<K, V>>` … Default `for var entry in
// ownedDict do` iteration is not provided on `OwningDictionary<K, V>` … a
// borrowing look-don't-take entry view over an owning dictionary is a
// separate decision deliberately not taken here" — so stdlib §5's
// `extension IEnumerable<T>` block has NO applicable member on it, and
// `First` / `Last` / `Single` / `ElementAt` and their `*OrNull` siblings
// name no member.
//
// The `.` spelling says exactly that (since #3716, and for the `*OrNull`
// tier since #9262 / #8232):
//
//     `OwningDictionary<K, V>` does not expose `First` — its interface
//     conformance is `IDisposable` only":
//
// (stdlib §4.9): …
//
// The `?.` spelling said NOTHING: the `?.` CALL is typed by the SPECULATIVE
// `.` twin `typeCall` builds for it (the #6529 arm), and that twin's
// DISCARDED report carried the `.` spelling's §4.9 refusal away with it —
// so the `?.` spelling COMPILED, the call lowered to nothing, and the local
// it initialised degraded to a zero/null initializer behind #2434's warning.
//
// §26.5 rule 2 (v0.359) forbids the two spellings of ONE member from
// disagreeing: "Where neither rule 1 nor this search supplies the name,
// nothing supplies it: the access names no member and is a compile error at
// the name, the diagnostic naming the receiver's static type. The outcome
// is the same for every member access on a value, not only a call … with a
// `?.` or postfix-`!` receiver read at its underlying non-nullable type
// (§7.5, §7.8)."
//
// THE FIX. The `?.` spelling's OwningDictionary refusal arm now reads §5's
// EAGER element-access tier from the ONE predicate the `.` spelling's own
// §4.9 gate reads (`isStdlibLinqEagerTierOperatorName`), so the two
// spellings cannot disagree about which names §4.9's `IDisposable`-only
// conformance leaves with no applicable stdlib member.
//
// THE ROWS. Every row below is RED on the base and GREEN on the tip. The
// rows are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>
#include <utility>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's own program, verbatim (§ "Symptom" of the issue), with the
// operator's name as a parameter so the eight names of the tier share one
// body.
std::string program(const std::string& name, const std::string& args,
                    bool nullCond) {
    return "module P; import System;\n"
           "public class Box\n"
           "  public V: int := 1;\n"
           "end Box;\n"
           "public class Program\n"
           "  public static method Main()\n"
           "    using var od := new OwningDictionary<string, Box>();\n"
           "    od[\"a\"] := new Box();\n"
           "    var od2: OwningDictionary<string, Box>? := null;\n" +
           (nullCond ? "    var v := od2?." + name + args + ";\n"
                     : "    var v := od." + name + args + ";\n") +
           "    Console.WriteLine(\"compiled\");\n"
           "  end Main;\n"
           "end Program;\n";
}

// Every diagnostic the harness produced, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The FIRST error the compiler reported, with the `<path>:<line>:<col>: `
// prefix the driver adds stripped — the two spellings' messages are compared
// on that text, so the comparison is about the SENTENCE and not about where
// each spelling happened to point.
std::string firstErrorText(const JitResult& r) {
    const std::string all = diagnosticText(r);
    const std::size_t nl = all.find('\n');
    std::string first = (nl == std::string::npos) ? all : all.substr(0, nl);
    const std::size_t c1 = first.find(':');
    if (c1 != std::string::npos) {
        const std::size_t c2 = first.find(':', c1 + 1);
        if (c2 != std::string::npos) {
            const std::size_t c3 = first.find(':', c2 + 1);
            if (c3 != std::string::npos) first = first.substr(c3 + 1);
        }
    }
    const std::size_t sp = first.find_first_not_of(" \t");
    return (sp == std::string::npos) ? first : first.substr(sp);
}

// The §4.9 sentence's own opening, with the operator's name — the wording
// both spellings must quote.
std::string stdlib49Sentence(const std::string& name) {
    return "`OwningDictionary<K, V>` does not expose `" + name +
           "` — its interface conformance is `IDisposable` only (stdlib "
           "§4.9)";
}

}  // namespace

// ===========================================================================
// THE FAIL-WITHOUT BLOCK — every row RED on the base, GREEN on the tip.
// ===========================================================================

// THE ISSUE'S OWN PROGRAM, VERBATIM.
//
// Base: the program COMPILED (exit 0) with only codegen's #2434
// zero-initialized-slot warning — the `?.` spelling ADMITTED a member the
// stdlib does not declare on the receiver.
BEZEL_TEST(sema_nullcond_owning_dictionary_eager_linq_9344,
           the_qmark_eager_element_access_is_refused_spec_4_9) {
    auto r = runAot(program("First", "()", /*nullCond=*/true));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, stdlib49Sentence("First").c_str()));
}

// THE SAME NAME, IN THE `.` SPELLING — the reference the `?.` spelling must
// agree with (§26.5 rule 2). The two sentences are compared byte for byte,
// so the two spellings of ONE member cannot drift apart.
//
// Base: the `.` spelling refused it (since #3716) and the `?.` spelling did
// not — the disagreement this issue is about.
BEZEL_TEST(sema_nullcond_owning_dictionary_eager_linq_9344,
           the_qmark_eager_element_access_refusal_matches_the_dot_spelling_spec_26_5) {
    auto q = runAot(program("First", "()", /*nullCond=*/true));
    auto dot = runAot(program("First", "()", /*nullCond=*/false));
    BEZEL_EXPECT_FALSE(q.ran);
    BEZEL_EXPECT_TRUE(q.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        q, stdlib49Sentence("First").c_str()));
    BEZEL_EXPECT_FALSE(dot.ran);
    BEZEL_EXPECT_TRUE(dot.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        dot, stdlib49Sentence("First").c_str()));
    BEZEL_EXPECT_EQ(firstErrorText(q), firstErrorText(dot));
}

// THE REST OF THE EAGER TIER. §5's `extension IEnumerable<T>` block declares
// `First` / `Last` / `Single` / `ElementAt` and the `T?`-returning siblings
// `FirstOrNull` / `LastOrNull` / `SingleOrNull` / `ElementAtOrNull` — none
// of them has an applicable stdlib member on an `OwningDictionary<K, V>`
// (§4.9's conformance is `IDisposable` only), so the `?.` spelling must
// refuse each of them exactly as the `.` spelling does.
//
// Base: each of the seven COMPILED (exit 0) with only codegen's #2434
// zero-initialized-slot warning.
BEZEL_TEST(sema_nullcond_owning_dictionary_eager_linq_9344,
           the_qmark_eager_element_access_tier_is_refused_spec_4_9) {
    const std::pair<const char*, const char*> kTier[] = {
        {"Last", "()"},
        {"Single", "()"},
        {"ElementAt", "(0)"},
        {"FirstOrNull", "()"},
        {"LastOrNull", "()"},
        {"SingleOrNull", "()"},
        {"ElementAtOrNull", "(0)"},
    };
    for (const auto& entry : kTier) {
        const std::string name = entry.first;
        const std::string args = entry.second;
        auto q = runAot(program(name, args, /*nullCond=*/true));
        BEZEL_EXPECT_FALSE(q.ran);
        BEZEL_EXPECT_TRUE(q.diagnostics.hasErrors());
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
            q, stdlib49Sentence(name).c_str()));
        auto dot = runAot(program(name, args, /*nullCond=*/false));
        BEZEL_EXPECT_FALSE(dot.ran);
        BEZEL_EXPECT_TRUE(dot.diagnostics.hasErrors());
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
            dot, stdlib49Sentence(name).c_str()));
        BEZEL_EXPECT_EQ(firstErrorText(q), firstErrorText(dot));
    }
}
