// Codegen — a compound assignment through a BUILT-IN collection's writable
// indexer evaluates the INDEX EXPRESSION TWICE (#11493).
//
// §6.6 (v0.377), *Compound assignments*, QUOTED: "the statement `x op= e` is
// equivalent to `x := x op e` with the target evaluated once: every
// constituent of the left-hand side's lvalue chain (grammar A.6 `LValue`) is
// evaluated exactly once, left to right: the base identifier or `this`, each
// mid-chain member hop (a property hop's getter is invoked once as part of
// locating the target), and every index expression in the chain".
//
// THE DEFECT (measured on the base, dded908d0). The dictionary arm of
// `lowerCollectionIndexerCompound` handed the whole target to
// `lowerCollectionIndexerGet` and `lowerCollectionIndexerSet`, and EACH of
// those re-lowers the receiver and the index from the AST — so the index
// expression ran TWICE and a property hop's getter ran TWICE. The stored
// VALUE was right, so the defect was silent: `d[Key()] += 5` printed `2,15`
// where §6.6 requires `1,15`.
//
// THE FIX. The arm now evaluates the receiver and the index ONCE, left to
// right (§6.6's order), and PINS them in `exprValueOverride_` so the getter's
// read and the setter's store share those values — the same shape the array
// arm, the user-indexer path (`lowerIndexerCompoundCore`) and the `??=` form
// (fix #2929) already use.
//
// ORACLE. Every row prints the number of times the index expression ran and
// the stored value, and asserts BOTH: the count is the §6.6 rule, the value is
// the §6.6 read-modify-write result. The ASan leg (row (f)) runs the string
// KEY compound 200 times under `runAotChecked` and asserts neither a leak nor
// an over-release: the key is now produced ONCE, so its single +1 reference
// is discharged once, by the compound path, after the store.
//
// FAIL-WITHOUT: rows (a)-(e) are red on the base (the count is 2 where §6.6
// requires 1; the property hop's getter is invoked twice). Row (f) is the
// suite's ONE boundary control: it is green on the base (the pre-fix path
// evaluated the key twice and discharged both references) and is red under a
// wrong fix that evaluates the key once but discharges its +1 twice — a
// double release — or not at all — a leak. The neighbouring shapes that are
// green on the base (the `??=` form, the plain store, the array family, the
// user indexer, the throwing right operand) are in the lane's
// `corpus-candidates/` directory, not here.

#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT harness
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

// The same, for a result the harness already has (the ASan leg): strip the
// single trailing line-ending `Console.WriteLine` appends.
std::string trimmed(const std::string& text) {
    std::string t = text;
    if (!t.empty() && t.back() == '\n') {
        t.pop_back();
        if (!t.empty() && t.back() == '\r') t.pop_back();
    }
    return t;
}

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
           "  static method Key(): int\n"
           "    N := N + 1;\n"
           "    return 1;\n"
           "  end Key;\n"
           "end Program;\n";
}

}  // namespace

// ---------------------------------------------------------------------------
// (a) PRIMARY REPRO — §6.6: the index expression of a dictionary compound
//     assignment runs ONCE.
// ---------------------------------------------------------------------------

// §6.6: `d[Key()] += 5` evaluates `Key()` exactly once. The stored value is
// `10 + 5` = 15 (the read-modify-write result §6.6 states).
//
// RED on the base: the counter reached 2 (the index expression ran twice),
// while the stored value was already the right 15 — a silent defect.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_int_index_evaluated_once_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[Key()] += 5;\n"
        "    Console.WriteLine($\"{N},{d[1]}\");\n")),
        "1,15");
}

// ---------------------------------------------------------------------------
// (b) The other §6.6 operators over the same shape — each counts the index.
// ---------------------------------------------------------------------------

// §6.6: `-=` is the same desugaring; the index expression still runs once.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_int_minus_index_evaluated_once_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[Key()] -= 3;\n"
        "    Console.WriteLine($\"{N},{d[1]}\");\n")),
        "1,7");
}

// §6.6: `*=` is the same desugaring; the index expression still runs once.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_int_times_index_evaluated_once_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[Key()] *= 2;\n"
        "    Console.WriteLine($\"{N},{d[1]}\");\n")),
        "1,20");
}

// ---------------------------------------------------------------------------
// (c) The key's TYPE — §6.6's rule is about the index EXPRESSION, whatever it
//     produces.
// ---------------------------------------------------------------------------

// §6.6: a STRING key expression is evaluated once too (`SKey()` returns
// "a", the one the dictionary already holds).
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_string_key_index_evaluated_once_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<string, int>();\n"
        "    d[\"a\"] := 10;\n"
        "    d[SKey()] += 5;\n"
        "    Console.WriteLine($\"{N},{d[\"a\"]}\");\n",
        "",
        "  static method SKey(): string\n"
        "    N := N + 1;\n"
        "    return \"a\";\n"
        "  end SKey;\n")),
        "1,15");
}

// §6.6: a RECORD key expression is evaluated once too.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_record_key_index_evaluated_once_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new Dictionary<Rec, int>();\n"
        "    d[new Rec(1)] := 10;\n"
        "    d[RKey()] += 5;\n"
        "    Console.WriteLine($\"{N},{d[new Rec(1)]}\");\n",
        "public record Rec(X: int);\n",
        "  static method RKey(): Rec\n"
        "    N := N + 1;\n"
        "    return new Rec(1);\n"
        "  end RKey;\n")),
        "1,15");
}

// §6.6: the sorted dictionary is the same built-in family (§4.17) and its
// index expression is evaluated once too.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_sorted_index_evaluated_once_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var d := new SortedDictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[Key()] += 5;\n"
        "    Console.WriteLine($\"{N},{d[1]}\");\n")),
        "1,15");
}

// ---------------------------------------------------------------------------
// (d) The CHAIN — §6.6's "each mid-chain member hop" and "every index
//     expression in the chain".
// ---------------------------------------------------------------------------

// §6.6: a property hop's getter is invoked ONCE as part of locating the
// target. The counter the getter maintains must reach 2 — the program's own
// setup reads the property once, before the compound, and the compound's own
// hop is the second.
//
// RED on the base: the getter was invoked twice for the compound (the
// receiver was re-evaluated by the write-back), so the count reached 3.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_property_hop_getter_invoked_once_6_6) {
    BEZEL_EXPECT_EQ(out(program(
        "    var s := new Src();\n"
        "    s.D[1] := 10;\n"
        "    s.D[Key()] += 5;\n"
        "    Console.WriteLine($\"{N},{Src.Cnt},{s.D[1]}\");\n",
        kSrc)),
        "1,2,15");
}

// §6.6: EVERY index expression in the chain is evaluated exactly once — the
// chain here is a member hop, an index, a member hop and an index.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_chain_indices_evaluated_once_6_6) {
    const char* const kMid =
        "public class Mid\n"
        "  public owned E: Dictionary<int, int>;\n"
        "  public constructor() this.E := new Dictionary<int, int>(); end constructor;\n"
        "end Mid;\n"
        "public class Outer\n"
        "  public owned D: OwningDictionary<int, Mid>;\n"
        "  public constructor() this.D := new OwningDictionary<int, Mid>(); end constructor;\n"
        "end Outer;\n";
    BEZEL_EXPECT_EQ(out(program(
        "    var o := new Outer();\n"
        "    o.D[1] := new Mid();\n"
        "    o.D[1].E[1] := 10;\n"
        "    o.D[Key1()].E[Key2()] += 5;\n"
        "    Console.WriteLine($\"{N},{o.D[1].E[1]}\");\n",
        kMid,
        "  static method Key1(): int\n"
        "    N := N + 1;\n"
        "    return 1;\n"
        "  end Key1;\n"
        "  static method Key2(): int\n"
        "    N := N + 1;\n"
        "    return 1;\n"
        "  end Key2;\n")),
        "2,15");
}

// ---------------------------------------------------------------------------
// (e) The right operand — §6.6's order is "the LHS chain's constituent
//     expressions, then the final segment's getter ..., then `e`".
// ---------------------------------------------------------------------------

// §6.6: an `await` in the right operand does not change the LHS's evaluation
// count: the index expression still ran exactly once.
BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_await_right_operand_index_once_6_6) {
    JitResult r = runAot(
        "module M;\nimport System;\n"
        "public class Program\n"
        "  public static N: int := 0;\n"
        "  public static async method Main(): Task<int>\n"
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[Key()] += await V();\n"
        "    Console.WriteLine($\"{N},{d[1]}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "  static async method V(): Task<int>\n"
        "    await Task.Delay(0);\n"
        "    return 5;\n"
        "  end V;\n"
        "  static method Key(): int\n"
        "    N := N + 1;\n"
        "    return 1;\n"
        "  end Key;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), std::string("1,15"));
}

// ---------------------------------------------------------------------------
// (f) The ASan leg — the key's single +1 reference is discharged exactly
//     once (§37.8 / §36.1). 200 iterations of a STRING-key compound.
//
//     This row is the suite's boundary control for the MEMORY axis: it is
//     green on the base (the pre-fix path produced the key twice and
//     discharged both references) and red under a wrong fix that produces
//     the key once but discharges its +1 twice (a double release) or not at
//     all (a leak).
// ---------------------------------------------------------------------------

BEZEL_TEST(builtin_collection_compound_index_once_11493,
           dict_string_key_compound_no_leak_37_8) {
    JitResult r = runAotChecked(
        "module M;\nimport System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int>();\n"
        "    d[\"a\"] := 10;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      d[SKey()] += 1;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine($\"{d[\"a\"]}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "  static method SKey(): string\n"
        "    return \"a\";\n"
        "  end SKey;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), std::string("210"));
}

// ---------------------------------------------------------------------------
// (g), (h) The right operand replaces the place that the key was read from. The
//     store still uses the key as it was read (§6.6), so the statement holds
//     the key's string, and the strings of a record key (§28.9). Red on the
//     base (the second read of the key adds a second entry: 100 entries), and
//     red when the key is read once but not held (a use after free).
// ---------------------------------------------------------------------------

BEZEL_TEST(builtin_collection_compound_index_once_11493,
           string_key_place_replaced_by_the_right_operand_6_6) {
    JitResult r = runAotChecked(
        "module M;\nimport System;\nimport System.Collections.Generic;\n"
        "public class St\n"
        "  public K: string := \"a\";\n"
        "  public J: int := 0;\n"
        "  public method Change(): int\n"
        "    J := J + 1;\n"
        "    K := \"key\" + J.ToString();\n"
        "    var junk := \"junkjunk\" + J.ToString();\n"
        "    return junk.Length;\n"
        "  end Change;\n"
        "end St;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var st := new St();\n"
        "    var d := new Dictionary<string, int>();\n"
        "    var sum := 0;\n"
        "    for var i in 0..<50 do\n"
        "      st.K := \"k\" + i.ToString();\n"
        "      d[st.K] := 1;\n"
        "      d[st.K] += st.Change();\n"
        "    end for;\n"
        "    for var e in d do sum := sum + e.Value; end for;\n"
        "    Console.WriteLine($\"{d.Count} {sum}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    assertNoLeak(r);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), std::string("50 541"));
}

BEZEL_TEST(builtin_collection_compound_index_once_11493,
           record_key_place_replaced_by_the_right_operand_6_6_28_9) {
    JitResult r = runAot(
        "module M;\nimport System;\nimport System.Collections.Generic;\n"
        "public record RK(S: string, N: int);\n"
        "public class St\n"
        "  public K: RK := new RK(\"z\", 0);\n"
        "  public J: int := 0;\n"
        "  public method Change(): int\n"
        "    J := J + 1;\n"
        "    K := new RK(\"key\" + J.ToString(), J);\n"
        "    var junk := \"junkjunk\" + J.ToString();\n"
        "    return junk.Length;\n"
        "  end Change;\n"
        "end St;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var st := new St();\n"
        "    var d := new Dictionary<RK, int>();\n"
        "    var sum := 0;\n"
        "    for var i in 0..<50 do\n"
        "      st.K := new RK(\"k\" + i.ToString(), i);\n"
        "      d[st.K] := 1;\n"
        "      d[st.K] += st.Change();\n"
        "    end for;\n"
        "    for var e in d do sum := sum + e.Value; end for;\n"
        "    Console.WriteLine($\"{d.Count} {sum}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(trimmed(r.stdoutText), std::string("50 541"));
}
