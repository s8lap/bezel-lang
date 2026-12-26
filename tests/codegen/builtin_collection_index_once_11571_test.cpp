// Codegen — a built-in collection's INCREMENT/DECREMENT through a writable
// indexer evaluates the INDEX EXPRESSION TWICE (#11571).
//
// §17.6 (v0.377), *Increment/decrement on indexer slots*: "Each subexpression
// in the LHS — the collection expression and every index expression — is
// evaluated exactly once."
//
// THE DEFECT (measured on the base, 729647c9c). The dictionary arm of
// `lowerCollectionIndexerIncrDecr` read through `lowerCollectionIndexerGet`
// and wrote back through `lowerCollectionIndexerSet`, and EACH of those
// re-lowers the receiver and the index from the AST — so `d[Key()]++` ran
// `Key()` TWICE and a property hop's getter TWICE. The stored VALUE was
// right, so the defect was silent: `d[Key()]++` printed "2 11" where §17.6
// requires "1 11".
//
// THE FIX. The ONE helper (`Emitter::lowerCollectionIndexerReadHeld`)
// evaluates the receiver and the index ONCE, left to right (§6.6's order),
// PINS them so the read and the store share those values, and HOLDS the
// key's reference until the store (§37.8: the key must live until the
// store, and the right operand may replace the place it was read from) —
// the same shape the compound-assignment path has used since #11493.
//
// ORACLE. Every row prints the number of times the index expression ran and
// the stored value, and asserts BOTH: the count is the §17.6 rule, the value
// is the read-modify-write result. The ASan leg (row (g)) runs the STRING KEY
// increment 200 times under `runAotChecked` and asserts neither a leak nor
// an over-release: the key is now produced ONCE, so its single +1 reference
// is discharged once, by the increment path, after the store.
//
// FAIL-WITHOUT: rows (a)-(f) are red on the base (the index ran twice; the
// property hop's getter ran twice). Row (g) is the suite's ONE boundary
// control: it is green on the base (the pre-fix path evaluated the key twice
// and discharged both references) and is red under a wrong fix that
// discharges the key's +1 twice — a double release — or not at all — a
// leak. The neighbouring shapes that are green on the base (the compound
// assignment, the plain store, the array family, the user indexer) are in the
// lane's `corpus-candidates/` directory, not here.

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

// The program's stdout carries the index-expression count and the stored
// value. `runAotOut` strips the single trailing line-ending, so the
// expectation is platform-independent; a run that did not produce a program
// prints a marker instead, so a compile failure is never read as a pass.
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

// The class whose `D` property's getter counts its own calls — the
// "mid-chain member hop" §6.6 names ("a property hop's getter is invoked
// once as part of locating the target").
const char* const kSrc =
    "public class Src\n"
    "  public static Cnt: int := 0;\n"
    "  private owned _d: Dictionary<int, int>;\n"
    "  public constructor() this._d := new Dictionary<int, int>(); end constructor;\n"
    "  public property D: Dictionary<int, int>\n"
    "    get => do Src.Cnt := Src.Cnt + 1; return this._d; end;\n"
    "  end D;\n"
    "end Src;\n";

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

// The counting index expression: it counts its own calls and returns the key.
const char* const kKeyI =
    "  static method Key(): int\n"
    "    N := N + 1;\n"
    "    return 1;\n"
    "  end Key;\n";

// The counting index expression over a STRING key.
const char* const kKeyS =
    "  static method SKey(): string\n"
    "    N := N + 1;\n"
    "    return \"a\";\n"
    "  end SKey;\n";

}  // namespace

// ---------------------------------------------------------------------------
// (a) PRIMARY REPRO — §17.6: the index expression of `d[k()]++` runs ONCE.
// ---------------------------------------------------------------------------

// §17.6: `d[Key()]++` evaluates `Key()` exactly once. The stored value is
// `10 + 1` = 11 (the read-modify-write result §17.6 states).
//
// RED on the base: the counter reached 2 (the index expression ran twice),
// while the stored value was already the right 11 — a silent defect.
BEZEL_TEST(builtin_collection_index_once_11571,
           dict_incr_index_evaluated_once_17_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[Key()]++;\n"
        "    Console.WriteLine($\"{N},{d[1]}\");\n",
        "", kKeyI)),
        "1,11");
}

// ---------------------------------------------------------------------------
// (b) The other §17.6 operator — the decrement.
// ---------------------------------------------------------------------------

// §17.6: `d[Key()]--` is the same rule; the index expression still runs once.
BEZEL_TEST(builtin_collection_index_once_11571,
           dict_decr_index_evaluated_once_17_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[Key()]--;\n"
        "    Console.WriteLine($\"{N},{d[1]}\");\n",
        "", kKeyI)),
        "1,9");
}

// ---------------------------------------------------------------------------
// (c) The key's TYPE — §17.6's rule is about the index EXPRESSION, whatever
//     it produces.
// ---------------------------------------------------------------------------

// §17.6: a STRING key expression is evaluated once too (`SKey()` returns
// "a", the one the dictionary already holds).
BEZEL_TEST(builtin_collection_index_once_11571,
           dict_incr_string_key_evaluated_once_17_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<string, int>();\n"
        "    d[\"a\"] := 10;\n"
        "    d[SKey()]++;\n"
        "    Console.WriteLine($\"{N},{d[\"a\"]}\");\n",
        "", kKeyS)),
        "1,11");
}

// ---------------------------------------------------------------------------
// (d) The CHAIN — §6.6's "each mid-chain member hop": a property hop's
//     getter is invoked ONCE as part of locating the target.
// ---------------------------------------------------------------------------

// §6.6: a property hop's getter is invoked ONCE as part of locating the
// target. The counter the getter maintains must reach 2 — the program's own
// setup reads the property once, before the increment, and the increment's
// own hop is the second.
//
// RED on the base: the getter was invoked twice for the increment (the
// receiver was re-evaluated by the write-back), so the count reached 3.
BEZEL_TEST(builtin_collection_index_once_11571,
           dict_incr_property_hop_getter_invoked_once_17_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var s := new Src();\n"
        "    s.D[1] := 10;\n"
        "    s.D[Key()]++;\n"
        "    Console.WriteLine($\"{N},{Src.Cnt},{s.D[1]}\");\n",
        kSrc, kKeyI)),
        "1,2,11");
}

// ---------------------------------------------------------------------------
// (e) The receiver is an ELEMENT of another collection — the same chain,
//     one hop deeper.
// ---------------------------------------------------------------------------

// §17.6: the collection expression of the LHS is evaluated once too.
BEZEL_TEST(builtin_collection_index_once_11571,
           dict_incr_element_receiver_evaluated_once_17_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var outer := new OwningDictionary<int, Dictionary<int, int>>();\n"
        "    outer[1] := new Dictionary<int, int>();\n"
        "    outer[1][1] := 10;\n"
        "    outer[1][Key()]++;\n"
        "    Console.WriteLine($\"{N},{outer[1][1]}\");\n",
        "", kKeyI)),
        "1,11");
}

// ---------------------------------------------------------------------------
// (f) A LOOP — the index expression runs once per iteration, not twice.
// ---------------------------------------------------------------------------

// §17.6: inside a loop the index expression still runs exactly once per
// iteration — 201 iterations of `0..200` give 201 calls.
//
// RED on the base: the counter reached 402 (twice per iteration).
BEZEL_TEST(builtin_collection_index_once_11571,
           dict_incr_in_loop_index_evaluated_once_17_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<int, int>();\n"
        "    for var i in 0..200 do\n"
        "      d[1] := i;\n"
        "      d[Key()]++;\n"
        "    end;\n"
        "    Console.WriteLine($\"{N}\");\n",
        "", kKeyI)),
        "201");
}

// ---------------------------------------------------------------------------
// (g) THE BOUNDARY CONTROL — the string key's reference is discharged ONCE.
// ---------------------------------------------------------------------------

// The string key is produced ONCE, so its single +1 reference is discharged
// once, by the increment path, after the store (§37.8). The row runs the
// increment 200 times under `runAotChecked` and asserts neither a leak nor
// an over-release.
//
// This is the suite's ONE boundary control: it is GREEN on the base (the
// pre-fix path evaluated the key twice and discharged both references) and
// RED under a wrong fix that discharges the key's +1 twice (a double
// release — an over-release the runtime aborts on) or not at all (a leak).
// Its oracle is the SUMMARY census the harness attaches to a diagnostic when
// a sanitizer report fired (0 allocations / 0 bytes, and no "ERROR:
// LeakSanitizer"), not the program's exit code — so the row is RED under a
// wrong fix that leaks rather than silently green.
BEZEL_TEST(builtin_collection_index_once_11571,
           dict_incr_string_key_discharged_once_37_8) {
    JitResult r = runAotChecked(
        "module M;\nimport System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int>();\n"
        "    for var i in 0..200 do\n"
        "      d[\"a\"] := i;\n"
        "      d[\"a\" + \"\"]++;\n"
        "    end;\n"
        "    Console.WriteLine($\"{d[\"a\"]}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
}
