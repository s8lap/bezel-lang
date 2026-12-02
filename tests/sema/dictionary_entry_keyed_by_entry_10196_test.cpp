// Spec-derived regression test for issue #10196 — a `Dictionary` whose KEY
// type is ITSELF an entry (`Dictionary<DictionaryEntry<K2, V2>, V>`) refused
// the TRUE entry form, and admitted a one-argument `Add` of a KEY.
//
// THE SPEC.
//
// stdlib §4.8 (v0.361, verbatim):
//
//   "public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>
//      public constructor();
//      public method Add(key: K, value: V);
//      public method Contains(key: K): bool;
//      public method Remove(key: K): bool;
//      …
//    end Dictionary;
//
// and stdlib §4.8's entry-shaped paragraph:
//
//   "The entry-shaped `ICollection<DictionaryEntry<K, V>>` forms (reachable
//    per §1's elision rule) behave as follows: `Add(entry)` is
//    `Add(entry.Key, entry.Value)` — `ArgumentException` on a present key;
//    `Contains(entry)` is `true` iff the key is present **and** the stored
//    value equals `entry.Value` under the type's standard equality;
//    `Remove(entry)` removes only when both match, else returns `false` with
//    no change."
//
// So the receiver has TWO surfaces at ONE argument count:
//
//   * the class's own KEYED members — `Contains(key: K)`, `Remove(key: K)`,
//     `Add(key: K, value: V)` — whose parameter is the KEY `K`; and
//   * the elided `ICollection<DictionaryEntry<K, V>>` members (stdlib §1's
//     elision rule) — `Add(item)`, `Contains(item)`, `Remove(item)` — whose
//     parameter is the RECEIVER'S OWN ELEMENT TYPE `DictionaryEntry<K, V>`.
//
// A `Dictionary<DictionaryEntry<K2, V2>, V>` receiver makes the two surfaces
// collide: its KEY is a RECORD, so the entry-shaped operand is a record too,
// and §5.1's CLOSED implicit-conversion table has no record→primitive row
// (so the operand is not the keyed form's argument) and no record→other-
// record row (so it is not the entry form's argument either) — UNLESS the
// operand IS the receiver's own element type, which §5.1 admits as an
// IDENTITY.
//
// THE DEFECTS (issue #10196, MEASURED on the base `r30-c1` = f7812890a).
//
//   1. OVER-REJECTION. The one-argument position was typed against the KEY
//      `K` and the entry was admitted only by #9975's
//      `allowDictionaryEntrySource` exemption, which BYPASSES §5.1's
//      record→PRIMITIVE row — the only row a record source reaches when the
//      KEY is a PRIMITIVE. When the KEY is itself a RECORD the operand
//      reaches §5.1's record→OTHER-RECORD row instead (§12.9's invariance),
//      and the exemption does not cover that row. So the TRUE entry form was
//      refused:
//
//        var k := new Dictionary<DictionaryEntry<int, int>, string>();
//        for var e2 in k do
//          Console.WriteLine($"{k.Contains(e2)} {e2 in k} {k.Remove(e2)}");
//        end for;
//
//      → "the argument to `Dictionary<T>.Contains` has a type that is not
//      implicitly convertible to the target type (§5.1)" and "the left
//      operand of `in` over `Dictionary` has a type that is not implicitly
//      convertible to the target type (§5.1)".
//
//   2. UNDER-REJECTION. `k.Add(key)` — the ONE-argument `Add` whose operand
//      is the KEY — was ADMITTED by sema and refused only by codegen ("not
//      yet implemented: codegen for this `Dictionary` call form"). At arity 1
//      the only candidate is the entry-shaped `Add(item)`, whose parameter is
//      the receiver's OWN element type `DictionaryEntry<K, V>`; a KEY is not
//      that, so §5.1 refuses it.
//
// THE FIX (`src/sema/DictionaryElem.hpp` + its two call sites). The
// position is typed against the parameter the position DECLARES: the entry
// form takes the ELEMENT TYPE, the keyed form takes the KEY. An operand that
// IS the element type is therefore checked against the element type (a §5.1
// identity — admitted), and an operand that is NOT (a KEY, or a MISMATCHED
// entry) is checked against the KEY exactly as before, so every #10045 /
// #10023 rejection keeps its diagnostic BYTE-IDENTICAL.
//
// ⚠ WHY THE SECOND DEFECT'S DIAGNOSTIC IS §5.1's, NOT AN ARITY MESSAGE. The
// issue asks for "an arity diagnostic", but arity 1 is a LEGAL arity for
// `Add` at a `Dictionary` receiver: stdlib §4.8 declares `Add(key: K, value:
// V)` (two parameters) AND the entry-shaped `Add(item)` (one parameter,
// reachable per stdlib §1's elision rule). An arity refusal at arity 1 would
// therefore refuse the TRUE entry form as well — breaking #8169's pinned
// `d.Add(entry)` row and the conformance corpus cases `l4_8_0903` /
// `l4_8_9980`. The correct refusal is the TYPE one: the operand is not the
// parameter the one-argument form declares. §5.1's ordinary record-to-record
// diagnostic is that refusal.
//
// ORACLE. This suite drives the FRONT END ONLY (lex + parse + symbol
// collection + type resolution + expression typechecking — the same staged
// gate the real driver uses, `support/sema_support.hpp`), so the diagnostics
// asserted below are the SEMANTIC ones, byte for byte, with no codegen in
// the way.
//
// Cite: spec §5.1, §17.5, stdlib §4.8, stdlib §4.1, stdlib §1, stdlib §4.20,
// v0.361.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "sema/ExprTypecheck.hpp"
#include "sema/TypeResolution.hpp"
#include "support/sema_support.hpp"
#include "test_harness.hpp"

namespace {

// The gated front-end pipeline: lex + parse + collectSymbols + resolveTypes
// + typecheckExpressions, with the SAME staging gate the real driver uses
// (a parse error stops the later stages — support/sema_support.hpp).
bezel::test::SemaResult semaAll(std::string_view src) {
    return bezel::test::parseAndTypecheckGated(src);
}

// Every ERROR diagnostic the front end reported, in order.
std::vector<std::string> errorMessages(
    const bezel::test::SemaResult& r) {
    std::vector<std::string> out;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) out.push_back(d.message);
    return out;
}

bool hasError(const bezel::test::SemaResult& r) {
    return !errorMessages(r).empty();
}

// The §5.1 refusal of the one-argument `Add` of a KEY, VERBATIM. The `§` is
// the UTF-8 section sign (U+00A7) — spelled as bytes so the file's encoding
// cannot change the needle.
const char kAddKeyDiagnostic[] =
    "the argument to `Dictionary<T>.Add` has a type that is not implicitly "
    "convertible to the target type (\xC2\xA7""5.1)";

// The receiver of the issue's repro: a dictionary whose KEY type is itself an
// entry. `d` supplies the entries that become `k`'s keys.
constexpr const char* kEntryKeyedReceiver =
    "    var d := new Dictionary<int, int>(); d.Add(1, 2); "
    "    var k := new Dictionary<DictionaryEntry<int, int>, string>(); "
    "    for var e in d do k.Add(e, \"v\"); end for; ";

}  // namespace

// ── DEFECT 1 (over-rejection): the TRUE entry form is ADMITTED ──────────────
// stdlib §4.8's entry-shaped `Contains(entry)` / `Remove(entry)` and spec
// §17.5's `e in k` (which IS `k.Contains(e)`) all take the receiver's OWN
// element type `DictionaryEntry<K, V>`. Over a
// `Dictionary<DictionaryEntry<int, int>, string>` that element type is
// `DictionaryEntry<DictionaryEntry<int, int>, string>` — a RECORD, so the
// operand reaches §5.1's record→other-record row, which the base's
// `allowDictionaryEntrySource` exemption did not cover.
//
// MEASURED on the base: this program drew TWO §5.1 refusals — "the argument
// to `Dictionary<T>.Contains` …" and "the left operand of `in` over
// `Dictionary` …" — so this row is RED there.
BEZEL_TEST(sema_dictionary_entry_keyed_by_entry_10196,
           the_true_entry_forms_are_admitted_stdlib_4_8) {
    auto r = semaAll(
        "module M; "
        "class C "
        "  public static method Main(): int "
        + std::string(kEntryKeyedReceiver) +
        "    for var e2 in k do "
        "      Console.WriteLine($\"{k.Contains(e2)} {e2 in k} {k.Remove(e2)}\"); "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(!hasError(r));
}

// ── DEFECT 2 (under-rejection): the one-argument `Add` of a KEY is REFUSED ──
// stdlib §4.8 declares `Add(key: K, value: V)` — TWO parameters — and the
// entry-shaped `Add(item)` takes the receiver's OWN element type. At arity 1
// the operand `key` is the KEY `DictionaryEntry<int, int>`, which is not the
// element type `DictionaryEntry<DictionaryEntry<int, int>, string>`: §5.1's
// closed table has no record→other-record row, so the call is a COMPILE
// ERROR — and it is a SEMANTIC error, not a codegen one.
//
// MEASURED on the base: the front end drew NO diagnostic at all (codegen
// refused it later with "not yet implemented: codegen for this `Dictionary`
// call form"), so this row is RED there.
//
// The EXACT text is pinned: one error, and that one error's message, byte for
// byte.
BEZEL_TEST(sema_dictionary_entry_keyed_by_entry_10196,
           the_one_argument_add_of_a_key_is_refused_stdlib_4_8) {
    auto r = semaAll(
        "module M; "
        "class C "
        "  public static method Main(): int "
        + std::string(kEntryKeyedReceiver) +
        "    for var key in d do k.Add(key); end for; "
        "    return 0; "
        "  end Main; "
        "end C;");
    auto errors = errorMessages(r);
    BEZEL_EXPECT_EQ(errors.size(), std::size_t(1));
    if (errors.size() == 1)
        BEZEL_EXPECT_TRUE(errors[0] == kAddKeyDiagnostic);
}

// ── CONTROL (boundary): the KEYED two-argument `Add` is untouched ──────────
// stdlib §4.8's own `Add(key: K, value: V)` — the ADMITTING TWIN of the row
// above — must keep compiling over the same receiver. This is the positive
// control that shows the shape above is refused for the RIGHT reason (the
// operand's TYPE), not because the receiver itself became unusable.
//
// GREEN on the base and on this tip: only the raise row is red on base.
BEZEL_TEST(sema_dictionary_entry_keyed_by_entry_10196,
           the_keyed_two_argument_add_is_still_admitted_stdlib_4_8) {
    auto r = semaAll(
        "module M; "
        "class C "
        "  public static method Main(): int "
        + std::string(kEntryKeyedReceiver) +
        "    for var key in d do k.Add(key, \"w\"); end for; "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(!hasError(r));
}
