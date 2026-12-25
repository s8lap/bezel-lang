// Issue #11060 (§37.3, §2.8.2, v0.376) — a getter of an IMPORTED class.
//
// §37.3 *Who may call `Dispose()`*: "properties and indexers do not carry
// `owned` ... so its return is always a borrow" (§37.3's A4 bullet), and the
// borrow receivers name "a getter or other non-`owned` call result". §23
// prescribes "an explicit method that returns the owned value" for
// transfer-out.
//
// The check that reads the getter's BODY answered "is this read a borrow?"
// only for a RESOLVED getter. An imported property has no body to read — the
// importing module sees the declaration, not the declaration's body — so the
// question went unanswered and the read was admitted: `b.Value.Dispose()` over
// an imported class compiled, while the SAME program in one module was
// refused ("cannot call `Dispose()` on a getter result").
//
// §2.8.2 (v0.376): an imported class has the rules of a local one, so the two
// modules must agree. The body's presence is not what decides the rule — a
// getter is lend-only by rule — so the DECLARED TYPE of the read decides it,
// and the import needs no body.
//
// The DECLARED TYPE decides it at EVERY type, the mint-announcing families
// included: §36.4's storage row ("Property access `obj.P` (instance getter) |
// Borrowed (source: `obj`)") governs a READ, §36.6 clause 4 says "Reads of
// storage of such a type are not calls and remain borrows of their storage",
// and §37.3's A4 bullet says "a property or indexer read lends at every
// type". A CALL of a mint-announcing type still mints (§36.6) — that is a
// different position, and the two rows below are about the READ.
//
// The admitting twins (the local-module form, which was already refused; a
// getter read that is not a disposal at all) are handed to the conformance
// corpus as candidates.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::ModuleSource;
using bezel::test::notRefusedModules;

namespace {

constexpr char kGetterResult[] = "cannot call `Dispose()` on a getter result";

// The imported library: `J` is the getter's element type, `Bx` holds it and
// lends it through the property.
const std::string kLibrary =
    "public class J "
    "  public N: int := 7; "
    "  destructor Console.WriteLine(\"dtor J\"); end destructor; "
    "end J; "
    "public class Bx "
    "  public owned First: J := new J(); "
    "  public property Value: J => this.First; "
    "end Bx; ";

// The same library with a BLOCK-form getter.
const std::string kLibraryBlock =
    "public class J "
    "  public N: int := 7; "
    "  destructor Console.WriteLine(\"dtor J\"); end destructor; "
    "end J; "
    "public class Bx "
    "  public owned First: J := new J(); "
    "  public property Value: J "
    "    get => do return this.First; end; "
    "  end Value; "
    "end Bx; ";

// The app module, with `body` in Main.
std::string app(const std::string& body) {
    return "module App; import Lib; "
           "public class Program "
           "  public static method Main(): int "
           "    using var b := new Bx(); " +
           body +
           "    Console.WriteLine(\"end\"); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// §2.8.2: the imported class's getter lends, exactly as the local one does.
BEZEL_TEST(imported_getter_dispose_11060,
           an_imported_getter_is_a_borrow_spec_2_8_2) {
    BEZEL_EXPECT_EQ(
        notRefusedModules({ModuleSource{"Lib", "module Lib; " + kLibrary},
                           ModuleSource{"App", app("b.Value.Dispose();")}},
                          "App",
                          kGetterResult),
        "");
}

// The async spelling of the same read: §37.3 names "a direct `DisposeAsync()`
// call in the same three spellings, awaited or not".
BEZEL_TEST(imported_getter_dispose_11060,
           an_imported_getter_is_a_borrow_async_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib",
                          "module Lib; import System; import "
                          "System.Threading.Tasks; "
                          "public class J: IAsyncDisposable "
                          "  public N: int := 7; "
                          "  public async method DisposeAsync(): Task "
                          "    Console.WriteLine(\"async J\"); "
                          "  end DisposeAsync; "
                          "end J; "
                          "public class Bx "
                          "  public owned First: J := new J(); "
                          "  public property Value: J => this.First; "
                          "end Bx; "},
             ModuleSource{"App",
                          "module App; import Lib; import System; import "
                          "System.Threading.Tasks; "
                          "public class Program "
                          "  public static async method Main(): Task<int> "
                          "    using var b := new Bx(); "
                          "    await b.Value.DisposeAsync(); "
                          "    Console.WriteLine(\"end\"); "
                          "    return 0; "
                          "  end Main; "
                          "end Program;"}},
            "App",
            kGetterResult),
        "");
}

// The block-form getter is the same read (§23.3's accessor bodies).
BEZEL_TEST(imported_getter_dispose_11060,
           an_imported_block_getter_is_a_borrow_spec_23_3) {
    BEZEL_EXPECT_EQ(
        notRefusedModules({ModuleSource{"Lib", "module Lib; " + kLibraryBlock},
                           ModuleSource{"App", app("b.Value.Dispose();")}},
                          "App",
                          kGetterResult),
        "");
}

// The MINT-ANNOUNCING family: §36.6 clause 4 — "Reads of storage of such a
// type are not calls and remain borrows of their storage" — so an imported
// `Task`-family getter read is a borrow, exactly as the local one is. §37.3's
// A4 bullet: "a property or indexer read lends at every type".
BEZEL_TEST(imported_getter_dispose_11060,
           an_imported_task_family_getter_is_a_borrow_spec_36_6) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib",
                          "module Lib; import System; import "
                          "System.Threading.Tasks; "
                          "public class Bx "
                          "  private owned _t: Task := Task.FromCancelled(); "
                          "  public property Value: Task => this._t; "
                          "end Bx; "},
             ModuleSource{"App",
                          "module App; import Lib; import System; import "
                          "System.Threading.Tasks; "
                          "public class Program "
                          "  public static method Main(): int "
                          "    using var b := new Bx(); "
                          "    b.Value.Dispose(); "
                          "    Console.WriteLine(\"end\"); "
                          "    return 0; "
                          "  end Main; "
                          "end Program;"}},
            "App",
            kGetterResult),
        "");
}

// The owning-iterable twin of the same rule (§36.6's iterable family): the
// read of a stored collection is a borrow of that storage, and the modules
// must agree.
BEZEL_TEST(imported_getter_dispose_11060,
           an_imported_owning_iterable_getter_is_a_borrow_spec_36_6) {
    BEZEL_EXPECT_EQ(
        notRefusedModules(
            {ModuleSource{"Lib",
                          "module Lib; import System; import "
                          "System.Collections.Generic; "
                          "public class C "
                          "  public N: int := 1; "
                          "  destructor Console.WriteLine(\"dtor C\"); "
                          "  end destructor; "
                          "end C; "
                          "public class Bx "
                          "  private owned _items: OwningArray<C> := "
                          "new OwningArray<C>(); "
                          "  public property Value: IOwningEnumerable<C> => "
                          "this._items; "
                          "end Bx; "},
             ModuleSource{"App",
                          "module App; import Lib; import System; import "
                          "System.Collections.Generic; "
                          "public class Program "
                          "  public static method Main(): int "
                          "    using var b := new Bx(); "
                          "    b.Value.Dispose(); "
                          "    Console.WriteLine(\"end\"); "
                          "    return 0; "
                          "  end Main; "
                          "end Program;"}},
            "App",
            kGetterResult),
        "");
}
