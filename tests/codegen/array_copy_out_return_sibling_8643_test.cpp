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
