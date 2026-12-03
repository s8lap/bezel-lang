// #8643 — the #8627 return-face retain missed FOUR sibling spellings of the
// same copy-out-at-return, and each of them handed the caller a
// `DictionaryEntry<string, V>` whose `Key` the dying snapshot gave back.
//
// THE RULE (spec §28.11 *The element slot policy*, indexer-get row, v0.361):
// "copy out (a runtime-managed reference the copy holds — a
// `DictionaryEntry<string, V>`'s `Key` — keeps §28.9's unbounded lifetime
// through every later mutation or disposal of the collection)". `string` is
// runtime-managed (§28.9, v0.361). `First()` / `ElementAt` return the element by
// the same copy-out, so the same rule governs them.
//
// THE DEFECT. #8627's fix (`retainCoOwnedArrayCopyOutForReturn`) retains the
// copied-out `Key` only when the returned expression IS the #6566 hand-off's
// own `IndexExpr` (`return arr[i];`), in a body that is not a state machine.
// Four sibling spellings of the same copy-out missed it, each for its own
// reason, and each was a heap-use-after-free on the CALLER's read of the
// returned Key:
//   1. the if-expression — `return (if n > -1 then arr[0] else arr[1]);`
//   2. the element terminal — `return arr.First();`
//   3. the element terminal — `return arr.ElementAt(0);`
//   4. an async body — `return arr[0];` in a `Task<T>` method
// MEASURED on r30-c1 (@ `230d0e1be`): every row below dies with
// `ERROR: AddressSanitizer: heap-use-after-free` (plain run: rc=70
// `Unhandled exception: System.OverflowException` from the garbage Key length).
//
// THE FIX. The return face's TRIGGER is extended to those spellings, reusing
// #8627's mechanism unchanged: one reference per embedded string, taken on
// behalf of the returned copy through `bz_array_coown_copy_out` on a scratch
// copy of the value, before the return's scope-end disposals give the array's
// own reference back.
//
// ORACLE. `runAot` — the real AOT path; under `BEZEL_AOT_FORCE_SANITIZE=address`
// the use-after-free is a sanitizer finding. NOT `runAotChecked`: no caller
// releases a by-value result's strings (the same safe-direction leak as an
// unbound `d.First()` entry, #8267), so the fix leaves one retained Key per
// call, which strict LeakSanitizer would report. Every row loops 100 times
// inside the program and reads every returned Key, so a dangling one cannot
// hide: a freed Key's length is garbage and the read raises
// `System.OverflowException` (exit 70) instead of printing the sum.
//
// The sum is 290: the Key is `a{i}` (`a0`..`a9` are 2 chars, `a10`..`a99` are
// 3), so 10*2 + 90*3 = 290.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's shared scaffold: `P.MakeEntry(n)` returns a
// `DictionaryEntry<string, int>` copied out of a `ToArray()` snapshot that
// DIES at the return, and `C.Main` reads the returned Key 100 times.
std::string program(const std::string& entryBody) {
    return
        "module M; "
        "class P "
        "  public static method MakeDict(n: int): owned Dictionary<string, int> "
        "    var d := new Dictionary<string, int>(); "
        "    d.Add($\"a{n}\", 1); d.Add($\"bb{n}\", 2); "
        "    return d; "
        "  end MakeDict; "
        "  public static method MakeEntry(n: int): owned DictionaryEntry<string, int> "
        "    var arr := MakeDict(n).ToArray(); "
        + entryBody + " "
        "  end MakeEntry; "
        "end P; "
        "class C "
        "  public static method Main(): int "
        "    var i := 0; var t := 0; "
        "    while i < 100 do "
        "      t := t + P.MakeEntry(i).Key.Length; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end C; ";
}

// The async sibling: the snapshot is taken AFTER an await, so the returned
// copy leaves a state-machine body.
std::string asyncProgram() {
    return
        "module M; "
        "import System; "
        "class P "
        "  public static method MakeDict(n: int): owned Dictionary<string, int> "
        "    var d := new Dictionary<string, int>(); "
        "    d.Add($\"a{n}\", 1); d.Add($\"bb{n}\", 2); "
        "    return d; "
        "  end MakeDict; "
        "  public static async method MakeEntryA(n: int): Task<DictionaryEntry<string, int>> "
        "    await Task.Delay(0); "
        "    var arr := MakeDict(n).ToArray(); "
        "    return arr[0]; "
        "  end MakeEntryA; "
        "end P; "
        "class C "
        "  public static async method Main(): Task<int> "
        "    var i := 0; var t := 0; "
        "    while i < 100 do "
        "      t := t + (await P.MakeEntryA(i)).Key.Length; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end C; ";
}

void expectRuns(const std::string& prog, const char* expected) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(expected));
}

}  // namespace

// Sibling 1: the IF-EXPRESSION. The returned value is the copy-out of ONE of
// two elements, chosen at run time; the snapshot dies at the same return.
BEZEL_TEST(array_copy_out_return_sibling_8643,
           if_expression_returned_entry_spec_28_11) {
    expectRuns(program("return (if n > -1 then arr[0] else arr[1]);"), "290\n");
}

// Sibling 2: the `First()` element terminal (stdlib §5) returns the element by
// the same copy-out.
BEZEL_TEST(array_copy_out_return_sibling_8643,
           first_terminal_returned_entry_spec_28_11) {
    expectRuns(program("return arr.First();"), "290\n");
}

// Sibling 3: the `ElementAt(index)` element terminal (stdlib §5).
BEZEL_TEST(array_copy_out_return_sibling_8643,
           element_at_terminal_returned_entry_spec_28_11) {
    expectRuns(program("return arr.ElementAt(0);"), "290\n");
}

// Sibling 4: the ASYNC body. The snapshot is taken after an `await`, so the
// copy-out leaves a state-machine body, whose scope-end disposal gives the
// Key back before the awaiter's read.
BEZEL_TEST(array_copy_out_return_sibling_8643,
           async_body_returned_entry_spec_28_11) {
    expectRuns(asyncProgram(), "290\n");
}

// Regression of the #8643 pick (review rev-m134): `isCollectionTypeName` also
// accepts Set/OwningSet/SortedSet, which are bz_dict_t-backed, so the widened
// First()/Last()/Single()/ElementAt arm called `bz_array_coown_copy_out` with a
// dict handle. The outcome depends on code layout (the 24 `Pad` methods place
// the crash: SIGSEGV on the unfixed tip, 41-variant fuzz hit k=24 and k=29), so
// this row keeps the s24 layout verbatim. Catches the wrong fix "accept every
// isCollectionTypeName head" (pre-fix tip 5f7a7a6a4). 10*2 + 10*3 = 50.
BEZEL_TEST(array_copy_out_return_sibling_8643,
           set_first_terminal_is_not_an_array_copy_out_spec_28_11) {
    expectRuns(
        "module M;\n"
        "import System;\n"
        "record R(N: long, Name: string);\n"
        "class Q\n"
        "  public static method Pad0(x: int): int\n"
        "    return x * 3 + 0;\n"
        "  end Pad0;\n"
        "  public static method Pad1(x: int): int\n"
        "    return x * 4 + 1;\n"
        "  end Pad1;\n"
        "  public static method Pad2(x: int): int\n"
        "    return x * 5 + 2;\n"
        "  end Pad2;\n"
        "  public static method Pad3(x: int): int\n"
        "    return x * 6 + 3;\n"
        "  end Pad3;\n"
        "  public static method Pad4(x: int): int\n"
        "    return x * 7 + 4;\n"
        "  end Pad4;\n"
        "  public static method Pad5(x: int): int\n"
        "    return x * 8 + 5;\n"
        "  end Pad5;\n"
        "  public static method Pad6(x: int): int\n"
        "    return x * 9 + 6;\n"
        "  end Pad6;\n"
        "  public static method Pad7(x: int): int\n"
        "    return x * 10 + 7;\n"
        "  end Pad7;\n"
        "  public static method Pad8(x: int): int\n"
        "    return x * 11 + 8;\n"
        "  end Pad8;\n"
        "  public static method Pad9(x: int): int\n"
        "    return x * 12 + 9;\n"
        "  end Pad9;\n"
        "  public static method Pad10(x: int): int\n"
        "    return x * 13 + 10;\n"
        "  end Pad10;\n"
        "  public static method Pad11(x: int): int\n"
        "    return x * 14 + 11;\n"
        "  end Pad11;\n"
        "  public static method Pad12(x: int): int\n"
        "    return x * 15 + 12;\n"
        "  end Pad12;\n"
        "  public static method Pad13(x: int): int\n"
        "    return x * 16 + 13;\n"
        "  end Pad13;\n"
        "  public static method Pad14(x: int): int\n"
        "    return x * 17 + 14;\n"
        "  end Pad14;\n"
        "  public static method Pad15(x: int): int\n"
        "    return x * 18 + 15;\n"
        "  end Pad15;\n"
        "  public static method Pad16(x: int): int\n"
        "    return x * 19 + 16;\n"
        "  end Pad16;\n"
        "  public static method Pad17(x: int): int\n"
        "    return x * 20 + 17;\n"
        "  end Pad17;\n"
        "  public static method Pad18(x: int): int\n"
        "    return x * 21 + 18;\n"
        "  end Pad18;\n"
        "  public static method Pad19(x: int): int\n"
        "    return x * 22 + 19;\n"
        "  end Pad19;\n"
        "  public static method Pad20(x: int): int\n"
        "    return x * 23 + 20;\n"
        "  end Pad20;\n"
        "  public static method Pad21(x: int): int\n"
        "    return x * 24 + 21;\n"
        "  end Pad21;\n"
        "  public static method Pad22(x: int): int\n"
        "    return x * 25 + 22;\n"
        "  end Pad22;\n"
        "  public static method Pad23(x: int): int\n"
        "    return x * 26 + 23;\n"
        "  end Pad23;\n"
        "end Q;\n"
        "class P\n"
        "  public static method MakeEntry(n: int): R\n"
        "    var s := new Set<R>();\n"
        "    var j := 0;\n"
        "    while j < 9 do\n"
        "      s.Add(new R(1000 + j, $\"a{n}\"));\n"
        "      j := j + 1;\n"
        "    end while;\n"
        "    return s.First();\n"
        "  end MakeEntry;\n"
        "end P;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var i := 0; var t := 0;\n"
        "    while i < 20 do\n"
        "      t := t + P.MakeEntry(i).Name.Length;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "50\n");
}
