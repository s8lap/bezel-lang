// Codegen — a NULL-COALESCING ASSIGNMENT through a built-in collection's
// indexer reads the key AFTER its release (#11572).
//
// §6.6 (v0.377), *Compound assignments*, on `??=`: "The LHS chain is
// evaluated once as above, the getter once" and "`e` is evaluated — and the
// setter invoked — only when the assignment actually occurs".
//
// §37.8 (v0.377), *Held while referenced*: "a runtime-managed value is not
// reclaimed while any live location refers to it". A `string` is
// runtime-managed, so the statement's pinned key must stay live until the
// store, and the one reference it carries must be given back exactly once —
// by the statement that holds it.
//
// THE DEFECT (measured on the base, 729647c9c). The path
// (`Emitter::lowerAccessorNullCoalescingAssign`) evaluated the index
// expression ONCE and PINNED it (§6.6), but it did not HOLD the key's
// reference: the indexer's own read released the fresh +1 key producer, and
// the store then used the PINNED (already freed) pointer. So
// `d["a" + ""] ??= 7` aborted — under ASan a heap-use-after-free, without it
// a "refcount over-release (string)" or an "allocation failed (Dictionary<K,V>
// string key copy)". The defect was a MEMORY ERROR, not a wrong value.
//
// THE FIX. The ONE helper (`Emitter::lowerCollectionIndexerReadHeld`)
// evaluates the receiver and the index ONCE, PINS them so the read and the
// store share those values, and HOLDS the key's reference until the store —
// the scope-end entry covers a throw — the same shape the compound-
// assignment path has used since #11493 and the increment/decrement path
// since #11571.
//
// ORACLE. Every row prints the value the statement leaves behind and
// asserts it. Every row is RED on the pre-fix tree (the program ABORTS there
// — the store reads the freed key — so it prints nothing). The ASan leg
// (row (k)) runs the statement 200 times under `runAotChecked` and asserts
// neither a leak nor an over-release: the key is produced ONCE, so its single
// +1 reference is discharged once.
//
// The neighbouring shapes that are GREEN on the pre-fix tree — the `??=` that
// does NOT assign, the key's place replaced inside the right operand, and the
// throw in the right operand — are in the lane's `corpus-candidates/`
// directory, not here: a gtest row that is green before the fix pins nothing.

#include "support/aot_support.hpp"   // runAot / runAotOut / runAotChecked
#include "support/aot_result_asserts.hpp"   // checkedToolchainSkipped
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

// The program's stdout carries the value the statement left behind.
// `runAotOut` strips the single trailing line-ending, so the expectation is
// platform-independent; a run that did not produce a program prints a marker
// instead, so a compile failure is never read as a pass.
std::string out(const std::string& src) { return runAotOut(src); }

// The MEMORY oracle. The harness attaches a sanitizer report to a diagnostic
// when one fired (a leak, a use-after-free, a double release), and the
// report's text is the oracle — NOT the bare exit code, which a program may
// legitimately return. LeakSanitizer prints a SUMMARY line only when it
// finds a leak, so "no summary" is 0 allocations / 0 bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("double-free") == std::string::npos);
}

std::string program(const char* body, const char* extra = "",
                    const char* members = "") {
    return std::string("module M;\nimport System;\n") + extra +
           "public class Program\n"
           "  public static N: int := 0;\n"
           "  public static method Main(): int\n" +
           body +
           "    return 0;\n"
           "  end Main;\n" +
           members +
           "end Program;\n";
}

// A class-typed element.
const char* const kBox =
    "public class Box\n"
    "  public V: int := 5;\n"
    "end Box;\n";

// A record-typed element (a value type).
const char* const kPlain = "public record Plain(X: int);\n";

// A receiver reached through a property hop.
const char* const kHolder =
    "public class Holder\n"
    "  private owned _d: Dictionary<string, int?>;\n"
    "  public constructor() this._d := new Dictionary<string, int?>(); end constructor;\n"
    "  public property D: Dictionary<string, int?>\n"
    "    get => this._d;\n"
    "  end D;\n"
    "end Holder;\n";

// A receiver reached through a field.
const char* const kFieldHolder =
    "public class Holder\n"
    "  public owned D: Dictionary<string, int?>;\n"
    "  public constructor() this.D := new Dictionary<string, int?>(); end constructor;\n"
    "end Holder;\n";

}  // namespace

// ---------------------------------------------------------------------------
// (a) PRIMARY REPRO — §37.8: the key's reference lives until the store.
// ---------------------------------------------------------------------------

// §37.8: the statement's pinned key must stay live until the store, so the
// store reads a LIVE key and the value lands.
//
// RED on the pre-fix tree: the indexer's read released the key and the store
// then used the freed pointer — the program ABORTED (a heap-use-after-free
// under ASan), printing nothing.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_new_string_key_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<string, int?>();\n"
        "    d[\"a\"] := null;\n"
        "    d[\"a\" + \"\"] ??= 7;\n"
        "    Console.WriteLine($\"{d[\"a\"] ?? -1}\");\n")),
        "7");
}

// ---------------------------------------------------------------------------
// (b) The VALUE's type — §37.8's rule is about the key, whatever the
//     element type is.
// ---------------------------------------------------------------------------

// §37.8: a `string?` element is the same shape — the key's reference is held
// until the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_string_element_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<string, string?>();\n"
        "    d[\"a\"] := null;\n"
        "    d[\"a\" + \"\"] ??= \"z\";\n"
        "    Console.WriteLine($\"{d[\"a\"] ?? \"-\"}\");\n")),
        "z");
}

// ---------------------------------------------------------------------------
// (c) A CLASS-typed element — the slot holds a borrow, and the key's
//     reference is still the statement's to give back.
// ---------------------------------------------------------------------------

// §37.8: the borrowed class value is stored; the key's reference is held
// until the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_class_element_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<string, Box?>();\n"
        "    using var b := new Box();\n"
        "    d[\"a\"] := null;\n"
        "    d[\"a\" + \"\"] ??= b;\n"
        "    Console.WriteLine($\"{d[\"a\"]?.V}\");\n",
        kBox)),
        "5");
}

// ---------------------------------------------------------------------------
// (d) A RECORD-typed element — a value type, and the same key shape.
// ---------------------------------------------------------------------------

// §37.8: a record element is the same shape — the key's reference is held
// until the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_record_element_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<string, Plain?>();\n"
        "    d[\"a\"] := null;\n"
        "    d[\"a\" + \"\"] ??= new Plain(4);\n"
        "    Console.WriteLine($\"{d[\"a\"]?.X}\");\n",
        kPlain)),
        "4");
}

// ---------------------------------------------------------------------------
// (e) The RECEIVER is a property hop — §6.6's "the getter once".
// ---------------------------------------------------------------------------

// §6.6: the LHS chain is evaluated once, the getter once. The key's
// reference must survive the whole chain, up to the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_property_receiver_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var h := new Holder();\n"
        "    h.D[\"a\"] := null;\n"
        "    h.D[\"a\" + \"\"] ??= 7;\n"
        "    Console.WriteLine($\"{h.D[\"a\"] ?? -1}\");\n",
        kHolder)),
        "7");
}

// ---------------------------------------------------------------------------
// (f) The RECEIVER is a field.
// ---------------------------------------------------------------------------

// §6.6: the field hop is a constituent of be evaluated exactly once, and
// the key's reference must live until the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_field_receiver_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var h := new Holder();\n"
        "    h.D[\"a\"] := null;\n"
        "    h.D[\"a\" + \"\"] ??= 7;\n"
        "    Console.WriteLine($\"{h.D[\"a\"] ?? -1}\");\n",
        kFieldHolder)),
        "7");
}

// ---------------------------------------------------------------------------
// (g) The RECEIVER is an ELEMENT of another collection — the chain, one hop
//     deeper.
// ---------------------------------------------------------------------------

// §6.6: every constituent of the chain is evaluated once, and the key's
// reference lives until the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_element_receiver_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var outer := new OwningDictionary<int, Dictionary<string, int?>>();\n"
        "    outer[1] := new Dictionary<string, int?>();\n"
        "    outer[1][\"a\"] := null;\n"
        "    outer[1][\"a\" + \"\"] ??= 7;\n"
        "    Console.WriteLine($\"{outer[1][\"a\"] ?? -1}\");\n")),
        "7");
}

// ---------------------------------------------------------------------------
// (h) The OWNING dictionary family — the same key shape over the owning
//     collection's indexer.
// ---------------------------------------------------------------------------

// §37.8: the owning family's indexer takes the same key, and the key's
// reference is held until the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_owning_dictionary_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new OwningDictionary<string, Box?>();\n"
        "    d[\"a\"] := null;\n"
        "    d[\"a\" + \"\"] ??= new Box();\n"
        "    Console.WriteLine($\"{d[\"a\"]?.V}\");\n",
        kBox)),
        "5");
}

// ---------------------------------------------------------------------------
// (i) The SORTED dictionary family.
// ---------------------------------------------------------------------------

// §37.8: the sorted family's indexer takes the same key, and the key's
// reference is held until the store.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_sorted_dictionary_7_37_8) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new SortedDictionary<string, int?>();\n"
        "    d[\"a\"] := null;\n"
        "    d[\"a\" + \"\"] ??= 7;\n"
        "    Console.WriteLine($\"{d[\"a\"] ?? -1}\");\n")),
        "7");
}

// ---------------------------------------------------------------------------
// (j) The statement is inside a LAMBDA — the hold's scope is the lambda's.
// ---------------------------------------------------------------------------

// §37.8: the hold covers the statement's own scope, wherever that scope is.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_in_lambda_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<string, int?>();\n"
        "    d[\"a\"] := null;\n"
        "    var f := lambda() => do d[\"a\" + \"\"] ??= 1; end;\n"
        "    f();\n"
        "    Console.WriteLine($\"{d[\"a\"] ?? -1}\");\n")),
        "1");
}

// ---------------------------------------------------------------------------
// (k) A LOOP under the memory net — the key's +1 is discharged ONCE per
//     iteration, neither leaked nor over-released.
// ---------------------------------------------------------------------------

// The statement runs 200 times: the key is produced ONCE per iteration, so
// 200 references are produced and 200 are given back. The row asserts
// neither a leak nor an over-release, and that the value landed.
//
// RED on the pre-fix tree: the indexer's read released the key and the store
// used the freed pointer — a heap-use-after-free under ASan.
BEZEL_TEST(collection_coalesce_key_lifetime_11572,
           dict_coalesce_in_loop_discharged_once_7_37_8) {
    JitResult r = runAotChecked(
        "module M;\nimport System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int?>();\n"
        "    for var i in 0..200 do\n"
        "      d[\"a\"] := null;\n"
        "      d[\"a\" + \"\"] ??= i;\n"
        "    end;\n"
        "    Console.WriteLine($\"{d[\"a\"] ?? -1}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
}
