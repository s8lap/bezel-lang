// fix-forward #9369 (spec §22.8 / §8.1 / §8.5, v0.359): a field initializer
// may not reference the root `Object`'s INHERITED instance members — the
// AOT / ASan row for the review's literal repro.
//
// THE REPRO (the reviewer's `zz_init_uncontructed_dispatch.bzl`, kept in
// /var/tmp/bezel-scratch/r43-m171-9369/probes/): a BASE class's auto-property
// initializer calls the root `Object`'s `ToString` by BARE name, and a DERIVED
// class OVERRIDES `ToString` to read a derived field that the initializer
// phase has not written yet.
//
// §22.8 (v0.360) forbids exactly this: "Field initializers may not reference:
// `this`, instance members, `base`, virtual methods, or any expression that
// would observe `this` indirectly." `ToString` is a VIRTUAL method of the root
// `Object` (§8.1), inherited by every class, and the object is half-built
// while its initializer runs.
//
// MEASURED on 415f887ff (the tip this fix-forward sits on): the program
// COMPILED, and under ASan it died with
//
//     AddressSanitizer: SEGV on unknown address 0x000000000008
//     The signal is caused by a READ memory access.
//     HINT: address points to the zero page.
//
// — a non-nullable `string` read as null. The BASE (r30-c1) rejects the same
// program with "unresolved identifier `ToString`", i.e. it never had the
// member.
//
// ORACLE. `runAotChecked` — the AOT path WITH the generated-code sanitizer
// (ASan + LSan), so the row would see the SEGV rather than pass over it: on
// the unfixed compiler the program is compiled, linked and RUN, and the
// sanitizer report comes back in the diagnostics. The row asserts the
// rejection AND that the sanitizer never fired, so the unfixed tip fails it
// twice over (no §22.8 diagnostic, and a sanitizer report in the text).
//
// ⚠ WHY THERE IS NO 200-ITERATION LOOP HERE: the corrected shape is a
// COMPILE-TIME rejection — the program must not build at all, so there is no
// runtime leg to loop and no stdout to pin. The 200× `assertNoLeak` loop over
// the ADMITTED shape (a bare `ToString()` in a METHOD body) is the
// neighbouring row in tests/codegen/object_inherited_bare_name_9369_test.cpp
// (`spec_8_5_bare_ToString_answers_the_qualified_type_name_200x`); this row
// pins the other half — the initializer shape the spec forbids.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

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

}  // namespace

// ===========================================================================
// THE REVIEW'S LITERAL REPRO, under the generated-code sanitizer.
//
// The program must be REJECTED by the compiler, with §22.8's diagnostic, at
// the INITIALIZER's own location — and the sanitizer must never have run,
// because the program must never have been built.
//
// FAILS-WITHOUT (415f887ff): the program COMPILES and RUNS, and the run
//   SEGVs under ASan — the diagnostics carry the sanitizer report and no
//   §22.8 diagnostic, so both the rejection assertions and the
//   no-sanitizer assertion fail.
// PASSES-WITH: "a field initializer may not reference instance member
//   `ToString` (§22.8)" at the initializer's location, and no sanitizer
//   report at all.
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_initializer_codegen,
           spec_22_8_field_initializer_may_not_call_a_virtual_Of_the_root_Object) {
    const std::string src =
        "module M; "
        "class B "
        "  public property S: string := ToString(); "
        "end B; "
        "class D: B "
        "  private _n: string := \"derived-field\"; "
        "  public override method ToString(): string => _n; "
        "end D; "
        "class C "
        "  public static method Main(): int "
        "    var d := new D(); "
        "    Console.WriteLine(d.S.Length); "
        "    Console.WriteLine(d.S); "
        "    return 0; "
        "  end Main; "
        "end C;";
    auto r = runAotChecked(src);
    // The program must NOT have run: it must not have been built at all.
    BEZEL_EXPECT_FALSE(r.ran);
    // A real rejection at a real source location — not a crash, a timeout or
    // a sanitizer report.
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "a field initializer may not reference instance member `ToString`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "(§22.8)"));
    // The toolchain was there (a skip must never read as a pass).
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    // And the sanitizer never fired: on the unfixed tip this program was built
    // and SEGV'd, and the report came back in the diagnostics.
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("sanitizer fired") == std::string::npos);
    // The `internal:` #1386 codegen failure is not an acceptable answer
    // either — the rejection is §22.8's diagnostic.
    BEZEL_EXPECT_FALSE(
        diagnosticMessageContains(r, "lowerExpr returned null"));
}
