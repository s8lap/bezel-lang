// Issue #11325 (§37.3, §41.1, §37.9, §36.4, v0.376) — who may dispose a
// receiver.
//
// §37.3 *Who may call `Dispose()`* lists the receivers a disposer OWNS: "an
// owned local or `owned` parameter, a `using var`, an unbound owned temporary,
// a `move` result, or an `owned` field — or a slot of an owning inline array
// (§15.1.1) a field holds — read by code of the owning object's declaring
// type, or a slot of an owning inline array held by an owned local or `owned`
// parameter of the body (an element of an owning collection is a borrow,
// below)".
//
// Three receivers it names were accepted:
//
//   * the slot of an owning inline array ANOTHER object holds — the slot
//     belongs to the holder, so only code of the holder's declaring type may
//     dispose it;
//   * the iteration variable of the DEFAULT iteration over an owning
//     collection — §41.1 *Owning collections*: "reads — the indexer-get and
//     default iteration — produce borrows whose source is the collection",
//     and "the collection still owns its elements after iteration";
//   * the `base` spelling of a this-rooted disposal, and the IMPLICIT
//     receiver of an unqualified `Dispose()` / `DisposeAsync()` call — §37.3's
//     borrow-receiver list names `this` ("an object may not dispose itself out
//     from under its owner"), with ONE exemption: "in the body of a
//     `DisposeAsync` override itself, not in a lambda nested in it,
//     `base.DisposeAsync()` is §37.9 step 2's chain, not a disposal of
//     `this`, and is admitted; no other `this`-rooted disposal call is, in
//     that body or elsewhere".
//
// The `base` spelling inside a lambda nested in a `DisposeAsync` override was
// not merely accepted: the compiler CRASHED on it (SIGILL), so that row is
// also the crash's regression.
//
// The admitting twins — the chain in a `DisposeAsync` override, the slot of a
// local owning inline array, the slot read by the holder's own declaring
// type, and the `Drain()` iteration — are handed to the conformance corpus
// as candidates (they are §37.3's own sentences); this file carries the rows
// the corpus cannot state, because each of them is a REFUSAL the base did not
// make.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefusedChecked;

namespace {

// §37.3's receiver list, and the shapes around it.
constexpr char kInlineSlot[] =
    "cannot call `Dispose()` on a slot of an owning inline array";
constexpr char kIterationBorrow[] =
    "the default iteration over an owning collection yields a borrow";
constexpr char kBaseRooted[] = "cannot call `Dispose()` on `base`";
constexpr char kThisRooted[] = "cannot call `Dispose()` on `this`";

// The issue's first repro: the slot of an owning inline array another object
// holds. `I` is the slot's element type; `O` holds the array.
const std::string kHolder =
    "public class I "
    "  public N: int := 7; "
    "  destructor Console.WriteLine(\"drop\"); end destructor; "
    "end I; "
    "public class O "
    "  public S: [2 owned]I := [new I(), new I()]; "
    "end O; ";

// `body` is Main's; `decls` precede `Program`.
std::string program(const std::string& decls, const std::string& body) {
    return "module M; import System; import System.Collections.Generic; "
           "import System.Threading.Tasks; " +
           kHolder + decls +
           "public class Program "
           "  public static method Main(): int "
           "    using var o := new O(); " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The `base` family: `B` declares the virtual `DisposeAsync`, `D` derives
// from it, and `decls` adds `D`'s members.
const std::string kBase =
    "public class B: IAsyncDisposable "
    "  public async virtual method DisposeAsync(): Task "
    "    Console.WriteLine(\"async\"); "
    "  end DisposeAsync; "
    "end B; "
    "public class D: B "
    "  public constructor() end constructor; ";

std::string baseProgram(const std::string& decls, const std::string& body) {
    return "module M; import System; import System.Threading.Tasks; " +
           kBase + decls + "end D; " +
           "public class Program "
           "  public static method Main(): int "
           "    using var d := new D(); " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The same family, with an `async` Main — for the rows whose body awaits.
std::string baseProgramAsync(const std::string& decls, const std::string& body) {
    return "module M; import System; import System.Threading.Tasks; " +
           kBase + decls + "end D; " +
           "public class Program "
           "  public static async method Main(): Task<int> "
           "    await using var d := new D(); " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// §37.3: the slot of an owning inline array a FIELD holds is disposable only
// "by code of the owning object's declaring type". The base compiled the
// program, so the element was disposed from outside the object that owns it.
BEZEL_TEST(dispose_receiver_this_rooted_11325,
           another_objects_inline_array_slot_is_refused_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"slot of another object's inline array",
              program("", "o.S[0].Dispose();")},
             {"the nullable slot form",
              program("public class P "
                      "  public S: [2 owned]I? := [null, null]; "
                      "end P; ",
                      "using var p := new P(); p.S[0]!.Dispose();")}},
            kInlineSlot),
        "");
}

// §41.1: the default iteration over an owning collection yields borrows of the
// elements, and the collection still owns them. `Drain()` is the owning
// iteration, and stays admitted.
BEZEL_TEST(dispose_receiver_this_rooted_11325,
           default_iteration_of_an_owning_collection_is_a_borrow_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"synchronous disposal of the element",
              program("public class E "
                      "  public N: int := 7; "
                      "  destructor Console.WriteLine(\"drop\"); end destructor; "
                      "end E; ",
                      "using var a := new OwningArray<E>(); "
                      "a.Add(new E()); "
                      "for var x in a do x.Dispose(); end for;")}},
            kIterationBorrow),
        "");
}

// §37.3: `this` is a borrow receiver, and the ONE admitted this-rooted
// spelling is the chained `base.DisposeAsync()` — in the body of a
// `DisposeAsync` override itself. Everywhere else it is refused.
//
// The `base` spellings and the IMPLICIT receiver of an unqualified call are
// two rows: they are the same rule with two different messages, and each row
// pins its own message.
BEZEL_TEST(dispose_receiver_this_rooted_11325,
           base_rooted_disposal_outside_an_override_is_refused_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"base.DisposeAsync() in an ordinary method",
              baseProgramAsync("  public async method Close(): Task "
                               "    await base.DisposeAsync(); "
                               "  end Close; ",
                               "await d.Close();")},
             {"base.Dispose() in an ordinary method",
              baseProgram("  public method Close(): int "
                          "    base.Dispose(); "
                          "    return 0; "
                          "  end Close; ",
                          "d.Close();")}},
            kBaseRooted),
        "");
}

// The unqualified `DisposeAsync()` — the same rule with the implicit `this`
// receiver: "an object may not dispose itself out from under its owner".
BEZEL_TEST(dispose_receiver_this_rooted_11325,
           the_unqualified_disposal_is_this_rooted_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"the unqualified DisposeAsync() spelling",
              baseProgramAsync("  public async method Close(): Task "
                               "    await DisposeAsync(); "
                               "  end Close; ",
                               "await d.Close();")}},
            kThisRooted),
        "");
}

// §37.3's exemption is for the override body ITSELF: "not in a lambda nested
// in it". The base CRASHED on this program (SIGILL in bezelc), so the row is
// also the crash's regression.
BEZEL_TEST(dispose_receiver_this_rooted_11325,
           the_chain_in_a_nested_lambda_is_refused_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefusedChecked(
            {{"base.DisposeAsync() in a lambda nested in the override",
              baseProgramAsync("  public async override method DisposeAsync(): Task "
                               "    await (async lambda() => await "
                               "base.DisposeAsync())(); "
                               "  end DisposeAsync; ",
                               "")}},
            kBaseRooted),
        "");
}
