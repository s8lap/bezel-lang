// Codegen - #9867 / §27.5 + §28.9 + §8.4 + §23.4 + §28.4 (v0.360).
//
// THE ISSUE. #694 treats a capturing lambda stored into a field EXACTLY ONCE
// in a method (`F := lambda() => x + 10;`) as a definite escape: the lambda's
// envdtor frees the capture cell it alone holds, and the frame does not.
// #9855 keeps the cell the frame's when a body the frame can make run stores
// F again, but it reached a body that runs with NO call naming it only once
// something opaque ran. Three such bodies are run by the frame's own syntax,
// from a frame with nothing opaque in it: a user indexer's getter or setter
// (`this[0]`, §23.4), a class `Equals` (`me = o`, §8.4: "For classes, `=`
// always invokes `Equals`"), and a destructor (`_ := k;`, `Sink(move k)`, the
// end of a `using` block: §28.4, it runs at the release point). When that
// body stores F, the first lambda is dropped, its envdtor frees `x`'s cell,
// and `Use`'s next `x := x + 1` reads freed memory (heap-use-after-free).
//
// THE RULE. §27.5: a captured variable is one variable, shared by the frame
// and the closure. §28.9: the closure is released when its last holder lets
// go. So the frame's cell may be handed to the field's lambda only when
// nothing the frame can make run stores the field again. Every row loops 200x
// (a one-shot UAF can read a still-intact freed block) and runs under ASan
// (runAotChecked). The frame reads the captured `x` directly and calls no
// function value, so nothing in it is opaque.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use` stores F once, runs `stmt`, then reads `x`'s cell again. `members`
// declares the implicitly-run unit. With `withK`, a class K whose destructor
// stores `tgt.F` is declared and `Use` takes an `owned k: K`. `param` /
// `setup` / `arg` add one more parameter, built in Main before the loop;
// `classes` declares further classes ahead of Box.
std::string program(const std::string& stmt, const std::string& members,
                    bool withK, const std::string& param = "",
                    const std::string& setup = "",
                    const std::string& arg = "",
                    const std::string& classes = "") {
    std::string k = classes + (withK ? "public class K\n"
                            "  public tgt: Box;\n"
                            "  public constructor(t: Box)\n"
                            "    tgt := t;\n"
                            "  end constructor;\n"
                            "  destructor\n"
                            "    tgt.F := lambda() => 7;\n"
                            "  end destructor;\n"
                            "end K;\n"
                          : "");
    return
        "module M;\n"
        "import System;\n" + k +
        "public class Box\n"
        "  public F: () -> int := lambda() => 0;\n" +
        members +
        "  public method Use(n: int, o: Box" +
        (withK ? std::string(", owned k: K") : std::string()) + param +
        "): int\n"
        "    var x := n;\n"
        "    x := x + 1;\n"
        "    F := lambda() => x + 10;\n"
        "    " + stmt + "\n"
        "    x := x + 1;\n"
        "    return x;\n"
        "  end Use;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    var b := new Box();\n"
        "    var c := new Box();\n" + setup +
        "    for var j in 0 ..< 200 do\n"
        "      total := total + b.Use(j mod 4, c" +
        (withK ? std::string(", new K(b)") : std::string()) + arg + ");\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// LeakSanitizer's byte count (0 when it printed no summary); prints it.
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

void expectNoUaf(const std::string& src, const std::string& out,
                 unsigned long long maxLeakBytes) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// Use(n) = n + 2, summed over 200 calls with n = j mod 4.
const char* kUse = "700\n";

const char* kIndexerSetter =
    "  public property [i: int]: int\n"
    "    get => 0;\n"
    "    set => do\n"
    "      F := lambda() => 7;\n"
    "    end;\n"
    "  end;\n";

const char* kIndexerGetter =
    "  public property [i: int]: int\n"
    "    get => do\n"
    "      F := lambda() => 7;\n"
    "      return 0;\n"
    "    end;\n"
    "  end;\n";

const char* kEqualsStores =
    "  public override method Equals(other: Object?): bool\n"
    "    F := lambda() => 7;\n"
    "    return false;\n"
    "  end Equals;\n"
    "  public override method GetHashCode(): int\n"
    "    return 1;\n"
    "  end GetHashCode;\n";

const char* kHashStores =
    "  public override method Equals(other: Object?): bool\n"
    "    return Object.ReferenceEquals(this, other);\n"
    "  end Equals;\n"
    "  public override method GetHashCode(): int\n"
    "    F := lambda() => 7;\n"
    "    return 1;\n"
    "  end GetHashCode;\n";

// §15.4.1: a user sequence-literal target whose factory stores the first
// element's F.
const char* kBag =
    "public class Bag: ICollectionLiteralTarget<Bag, Box>\n"
    "  public n: int;\n"
    "  public constructor()\n"
    "    n := 0;\n"
    "  end constructor;\n"
    "  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<Box>): owned Bag\n"
    "    elements[0].F := lambda() => 7;\n"
    "    return new Bag();\n"
    "  end FromCollectionLiteral;\n"
    "end Bag;\n";

}  // namespace

// §23.4: `this[0] := 1;` runs the indexer's setter, which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           indexer_setter_stores_the_field_spec_23_4_27_5) {
    expectNoUaf(program("this[0] := 1;", kIndexerSetter, false), kUse, 0ull);
}

// §23.4: `this[0]` read runs the indexer's getter, which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           indexer_getter_stores_the_field_spec_23_4_27_5) {
    expectNoUaf(program("x := x + this[0];", kIndexerGetter, false), kUse, 0ull);
}

// §8.4: `me = o` on a class invokes the `Equals` override, which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           equals_run_by_eq_stores_the_field_spec_8_4_27_5) {
    expectNoUaf(program("var me := this; if me = o then x := x + 100; end;",
                        kEqualsStores, false),
                kUse, 0ull);
}

// §8.4: `<>` is the negation of `=`, so it invokes `Equals` too. Equals
// answers false, so each call adds 1: 700 + 200.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           equals_run_by_ne_stores_the_field_spec_8_4_27_5) {
    expectNoUaf(program("var me := this; if me <> o then x := x + 1; end;",
                        kEqualsStores, false),
                "900\n", 0ull);
}

// §28.4: `_ := k;` releases the owned parameter, running K's destructor,
// which stores `tgt.F` (tgt is the receiver).
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           destructor_run_by_discard_stores_the_field_spec_28_4_27_5) {
    expectNoUaf(program("_ := k;", "", true), kUse, 0ull);
}

// §28.4: the callee `Sink` releases the moved argument; the destructor runs
// inside a named callee that stores no field itself.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           destructor_run_by_a_named_sink_stores_the_field_spec_28_4_27_5) {
    expectNoUaf(program("Sink(move k);",
                        "  public method Sink(owned q: K)\n"
                        "    _ := q;\n"
                        "  end Sink;\n",
                        true),
                kUse, 0ull);
}

// §28.4 / §28.2: the `using` block's end disposes `q`, running K's
// destructor.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           destructor_run_at_a_using_block_end_stores_the_field_spec_28_4_27_5) {
    expectNoUaf(program("do using var q := move k; end;", "", true), kUse, 0ull);
}

// §28.4 / §28.2: the end of the `do` block releases the local `q` the
// owned parameter was moved into, running K's destructor.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           destructor_run_at_a_block_end_stores_the_field_spec_28_4_27_5) {
    expectNoUaf(program("do var q := move k; end;", "", true), kUse, 0ull);
}

// §28.4: overwriting an `owned` field releases its old value, running K's
// destructor.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           destructor_run_by_an_owned_field_overwrite_stores_the_field_spec_28_4_27_5) {
    expectNoUaf(program("kf := k; kf := null;",
                        "  public owned kf: K? := null;\n", true),
                kUse, 0ull);
}

// §17.5: `1 in me` is the call `me.Contains(1)`, which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           contains_run_by_in_stores_the_field_spec_17_5_27_5) {
    expectNoUaf(program("var me := this; if 1 in me then x := x + 100; end;",
                        "  public method Contains(v: int): bool\n"
                        "    F := lambda() => 7;\n"
                        "    return false;\n"
                        "  end Contains;\n",
                        false),
                kUse, 0ull);
}

// §17.5 / stdlib §4: `me in lst` over a standard-library Array compares
// through the elements' `Equals` (b is an element), which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           equals_run_by_in_over_an_array_stores_the_field_spec_17_5_27_5) {
    expectNoUaf(program("var me := this; if me in lst then x := x + 100; end;",
                        kEqualsStores, false, ", lst: Array<Box>",
                        "    var lst: Array<Box> := [c, b];\n", ", lst"),
                kUse, 0ull);
}

// stdlib §4: `d[me]` on a Dictionary hashes the key through its
// `GetHashCode`, which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           gethashcode_run_by_a_dictionary_index_stores_the_field_spec_27_5_28_9) {
    expectNoUaf(program("var me := this; x := x + d[me];", kHashStores,
                        false, ", d: Dictionary<Box, int>",
                        "    var d: Dictionary<Box, int> := [];\n"
                        "    d[b] := 0;\n",
                        ", d"),
                kUse, 0ull);
}

// §23.4: the compound assignment `this[0] += 1;` runs the indexer's getter
// and then its setter, which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           indexer_setter_run_by_a_compound_assignment_stores_the_field_spec_23_4_27_5) {
    expectNoUaf(program("this[0] += 1;", kIndexerSetter, false), kUse, 0ull);
}

// §15.4 / stdlib §4: a dictionary literal hashes each key through its
// `GetHashCode` (no call names it), which stores F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           gethashcode_run_by_a_dictionary_literal_stores_the_field_spec_15_4_27_5) {
    expectNoUaf(program("var me := this; var d: Dictionary<Box, int> := [me: 1, o: 2]; "
                        "x := x + d.Count - 2;",
                        kHashStores, false),
                kUse, 0ull);
}

// §15.4.1: `[me]` aimed at the user class Bag lowers to the static
// `Bag.FromCollectionLiteral(span)`, which stores the element's F.
BEZEL_TEST(field_lambda_implicit_unit_store_9867,
           from_collection_literal_run_by_a_sequence_literal_stores_the_field_spec_15_4_1_27_5) {
    expectNoUaf(program("var me := this; var bag: Bag := [me];", "", false, "",
                        "", "", kBag),
                kUse, 3200ull);
}
