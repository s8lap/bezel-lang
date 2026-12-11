// Module — #10514 (stdlib §2.20 / §9 / §19, v0.361): constructing an
// IMPORTED record whose component is a `Result<int, string>` wrote past the
// importer's own stack slot.
//
// THE RULE. §9.1 / §9.2: a record's storage is its positional fields and its
// body fields, in declaration order. stdlib §2.20 / §19: `Result<T, E>` is a
// CHOICE, whose layout (§35.13) is `{i32 tag, <Ok payload>, <Error payload>}`
// — for `Result<int, string>` that is `{i32, {i32}, {ptr}}`, SIXTEEN bytes.
//
// THE DEFECT. The stdlib prelude decl is injected into EVERY compilation unit
// (`Driver::injectStdlibPrelude`), so every module parses its OWN copy of
// `Result<T, E>`, and the exporter does not export it (`ModuleMetadataBuilder`
// skips an `isSynthesizedPrelude` type — every importer injects its own copy).
// The importer's loader therefore left the imported `Result<int, string>`
// reference UNBOUND, and `Emitter::lowerTypeRef` has no arm for an unbound
// reference to the prelude choice: the reference fell through every arm to the
// `i32` placeholder. The importer laid the imported record's component out in
// FOUR bytes where the exporter's concrete generic choice is SIXTEEN, and the
// importer's own 16-byte store of the `Result<int, string>.Ok(i)` argument
// overflowed its own 4-byte slot — MEASURED under ASan on a real two-module
// build: "stack-buffer-overflow WRITE of size 16" at the importer's
// construction site, with the single-module twin clean.
//
// THE FIX. `Driver::bindImportedPreludeTypes` binds such an IMPORTED
// reference to the importing module's OWN copy of the prelude choice — the
// #7680 seam (the stdlib prelude ENUMS are one type program-wide), widened
// to the prelude CHOICE — so the two are ONE type (§2.8.3 rule 3, and stdlib
// §2.20's ONE `Result<T, E>`), and the importer's layout of the component is
// the exporter's layout, byte for byte.
//
// ORACLE. `runAotModulesChecked` (generated-code ASan + LeakSanitizer) on a
// real two-module build. The program loops 200 times, so a leak of the
// component would show as well as the overflow.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModulesChecked;

namespace {

// The issue's library (`Lib9293Y`): a record whose ONLY component is the
// stdlib prelude choice `Result<int, string>`.
const char kLib[] =
    "module Lib10514; "
    "public record RS(r: Result<int, string>) "
    "  public method Get(): int => 3; "
    "end RS;";

// The issue's app (`App9293Y`): construct the imported record 200 times and
// read its method back.
const char kApp[] =
    "module App10514; import Lib10514; "
    "public static class Program "
    "  public static method Main(): int "
    "    var t := 0; "
    "    for var i in 0..<200 do "
    "      var r := new RS(Result<int, string>.Ok(i)); "
    "      t := t + r.Get(); "
    "    end; "
    "    Console.WriteLine(t); "
    "    return 0; "
    "  end Main; "
    "end Program;";

}  // namespace

// FAIL-WITHOUT (the issue's literal repro): the importer's 16-byte store of
// the `Result<int, string>` argument overflowed its own 4-byte component
// slot — ASan "stack-buffer-overflow WRITE of size 16" at the construction
// site. The same program in ONE module is clean (that twin is a corpus
// candidate, not a gtest row: it is green on the base too).
BEZEL_TEST(module_imported_record_result_component_10514,
           spec_9_19_issue_repro_imported_record_result_component) {
    JitResult r = runAotModulesChecked(
        {ModuleSource{"Lib10514", kLib}, ModuleSource{"App10514", kApp}},
        "App10514");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "600\n");
}
