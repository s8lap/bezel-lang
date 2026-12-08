// fix #9300 (§2.8.2 "The artifact interface is a semantic requirement",
// v0.361; §28.3 *Borrow lifetime rules* / *Function-typed holders*, v0.361)
// — a function-typed PROPERTY READ stored into a field is accepted in one
// module and REJECTED across modules.
//
// THE DEFECT. `hd.h := b.F` — `h` is a function-typed field of the holder,
// `F` is a function-typed property of the imported `Base`, and the read is
// stored into the field:
//
//   cross-module (Base and Holder IMPORTED): REJECTED —
//     "borrow of `b` stored into a field would outlive its source — `b` is
//      an owned scope-bound local disposed at scope end, and a field of the
//      target object outlives it (§28.3's borrowed-field store rule …)"
//   same module (the same code pasted in):  ACCEPTED — prints `101`.
//
// The two paths are the SAME program and the SAME rule, so §2.8.2 settles
// which is right: "Cross-module use … is not restricted relative to same-module
// use". The same-module path is the correct one, and the spec says why:
//
//   §28.3 *Function-typed holders* (v0.361): "A function value **read** from
//   any holder — … a field, a property or indexer (any getter's result leaves
//   through its return slot, a holder) … — carries the empty set, as
//   provenance clause 5 reads one from a field."
//
// So the read of a function-typed property is a CAPTURE-FREE function value
// (the getter's result is the field's own closure, held by a +1 reference —
// #9163 / #9175), and §28.3's sink rule admits it: "a store of a function
// value admits a capture-free value and rejects one whose source set is
// non-empty".
//
// THE ROOT CAUSE. `MethodOwnership::returnedExprMayBorrow`
// (src/ownership/Ownership_Checks.cpp) — the borrow-vs-copy gate — asks, for
// a property read whose type is a function type, "is this property's
// DECLARED type a function type?" (to tell a VALUE read of a function-typed
// property from the PROMOTED form, §27.6 — a non-function property used as a
// function value, which captures the receiver). It read the answer off the
// AST:
//
//     if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl)) {
//         if (pd->type) { … declIsFunction = dt && dt->kind ==
//                                          sema::TypeRef::Kind::Function; }
//     }
//     if (!declIsFunction) return true;   // ← a borrow of the receiver
//
// An IMPORTED property has no AST declaration (`ModuleLoader` builds the
// symbol with `decl == nullptr`), so the walk answered "not a function" and
// the read was classified as a borrow of the receiver — which §28.3's
// borrowed-field store rule then rejected.
//
// THE FIX. The DECLARED TYPE is a member SIGNATURE, and the artifact
// interface carries it (§2.8.2 — the interface carries a member's signature;
// `MetaMember::type` → `ctx.setImportedMemberType`), so the importer reads
// the SAME fact the local path reads and the two paths agree.
//
// The fact is carried, so this is NOT §2.8.2's "the interface does not carry
// a fact the consumer's rules need" case: nothing is missing from the
// artifact, and no import is rejected.
//
// ORACLE. `runAotModules` / `runAotModulesChecked` — the multi-module AOT
// oracles (the shipping path; the checked one adds the AddressSanitizer pass
// over the GENERATED module and LeakSanitizer at exit). Row 1 is the issue's
// literal repro, asserting the program's own stdout and exit code, so a
// silent zero-fill cannot pass; row 2 loops the same shape 200 times under
// the checked oracle and asserts the leak count is zero — the store now
// creates a +1 reference to the imported getter's closure, and that
// reference must be released.
//
// On the pre-fix tree BOTH rows are red: the cross-module program is
// REJECTED, so it never runs.
//
// The MUST-STILL-REJECT shapes (a method reference over an imported instance
// method — capture-bearing, §27.6 / §28.3's sink rule; a CLASS-typed
// property read — a borrow of the receiver) and the MUST-STILL-ADMIT shapes
// (the same-module property read; a function-typed FIELD read) are NOT rows
// here: a green-on-base row pins nothing. They are left as
// conformance-corpus candidates under the lane's `probes/corpus-candidates/`
// directory.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

// The dependency library — the issue's `Lib.bzl` verbatim.
const char kLib[] =
    "module Lib; "
    "public class Holder "
    "  public h: (int) -> int := lambda(x: int) => x; "
    "  public constructor() end constructor; "
    "end Holder; "
    "public class Base "
    "  private _f: (int) -> int := lambda(x: int) => x + 100; "
    "  public virtual property F: (int) -> int "
    "    get => do return _f; end; "
    "  end F; "
    "  public constructor() end constructor; "
    "end Base;";

// The importer — the issue's `App2.bzl` verbatim.
const char kApp[] =
    "module App; "
    "import Lib; "
    "public class Program "
    "  public static method Main(): int "
    "    var t := 0; "
    "    var b: Base := new Base(); "
    "    var hd := new Holder(); "
    "    hd.h := b.F; "
    "    t := t + hd.h(1); "
    "    Console.WriteLine(t); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The same shape, LOOPED (200 iterations): the store creates a +1 reference
// to the imported getter's closure, and the reference must be released — a
// one-shot run can hide that under the sanitizer's noise.
const char kAppLoop[] =
    "module App; "
    "import Lib; "
    "public class Program "
    "  public static method Main(): int "
    "    var t := 0; "
    "    for var i in 0..<200 do "
    "      var b: Base := new Base(); "
    "      var hd := new Holder(); "
    "      hd.h := b.F; "
    "      t := t + hd.h(1); "
    "    end for; "
    "    Console.WriteLine(t); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// §2.8.2 (v0.361) + §28.3 *Function-typed holders* (v0.361): the imported
// function-typed property read is a capture-free function value, so the store
// into the function-typed field is admitted — as the same-module path admits
// it — and the program runs.
BEZEL_TEST(xmod_function_typed_property_read_store_9300,
           imported_function_typed_property_read_stored_into_field_accepted) {
    JitResult r =
        runAotModules({ModuleSource{"Lib", kLib}, ModuleSource{"App", kApp}},
                      "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("101\n"));
}

// The same shape, 200 iterations, under the checked oracle: the store's +1
// reference to the imported getter's closure is released (no leak), and the
// program still answers correctly.
BEZEL_TEST(xmod_function_typed_property_read_store_9300,
           imported_function_typed_property_read_store_leak_free) {
    JitResult r = runAotModulesChecked(
        {ModuleSource{"Lib", kLib}, ModuleSource{"App", kAppLoop}}, "App");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20200\n"));
    assertNoLeak(r);
}
