// fix #10494 — a generic implementer of a generic interface, reached through
// the interface at a RUNTIME-MANAGED substitution, hands the caller the
// §28.3 clause-1 COPY the callee owes it.
//
// SPEC (v0.363).
//   * §28.3 *Bare-type-parameter returns*, clause 1: the rule is keyed on the
//     "declared return type — read from the signature *before* generic
//     substitution", and applies "at every call site, instantiation and callee
//     kind"; clause 2: it is "inherited by implementations and overrides ...
//     at every call site, direct or dispatched". Callee-side clause 1: at a
//     value or runtime-managed substitution "the check is vacuous (returning a
//     parameter COPIES the value)"; caller-side clause 3: "At a value or
//     runtime-managed instantiation the result is not a borrow".
//   * §28.9: `string` is runtime-managed — "the type's lifetime is managed by
//     the runtime without user involvement".
//   * §14.1: classes, interfaces, records and methods may be generic; §11.2: a
//     member reached through an interface is dispatched through that
//     interface's slot.
//   * §2.8.3 rule 4: one runtime type identity per monomorphization — the
//     exporter's body is compiled against the erased (`T -> i32`) template.
//
// THE DEFECT. An IMPORTED generic class's itable method slot held the
// EXPORTER's erased template (`bz$<Class>$<M>`, every type parameter bound to
// the `int` (i32) placeholder). The dispatch site calls the slot through the
// INTERFACE's signature at THIS instantiation (§11.2), so at `T = string` the
// erased template took and returned an `i32` where the dispatch site passed
// and read a `ptr`: the caller received its argument TRUNCATED to 32 bits.
//
//   * plain leg (a non-PIE image, so the heap sits below 4 GB and the
//     truncation is invisible): the callee minted no copy — the erased
//     template cannot — while the caller transferred one, and the §28.9
//     over-release check fired: "bezel: fatal: refcount over-release (string)
//     — two releases for one reference", exit 134.
//   * ASan leg (the allocator hands out high addresses, so the truncation is
//     fatal): "AddressSanitizer: SEGV … in bz_string_to_utf8z", exit 1.
//
// The fix asks the same question the LOCAL twin asks
// (`specializedVtableFor`'s condition (b)): install the exporter's function
// only when its signature IS this instantiation's signature; otherwise
// re-lower the body under THIS substitution and install that. The re-lowered
// body is the specialization the DIRECT call already builds, so the two
// spellings of the same call now run the same body — and the §28.3 clause-1
// copy is minted once, by the callee, exactly as the same-module form does.
//
// ORACLE. `runAotModulesChecked`: the strict AOT path with the checked
// runtime, generated-code ASan and LeakSanitizer, over the issue's own
// TWO-module program. Every row loops 200 times.
//
// ROWS. Both rows are RED on the base (r30-c1 @ 40811f90f): the first aborts
// with the §28.9 over-release (exit 134) and the ASan leg SEGVs in
// `bz_string_to_utf8z`; the second aborts the same way. The SAME-MODULE twin
// of the first row is green on the base, so it is NOT a gtest row — it is a
// corpus candidate (see the lane's handback).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The LIBRARY half of the issue's program: a generic interface over a type
// parameter, and a GENERIC implementer whose member returns that class's own
// type parameter.
const char* kLibSrc =
    "module Lib;\n"
    "public interface IGet<T>\n"
    "  method Get(x: T): T;\n"
    "end IGet;\n"
    "public class CS<E>: IGet<E>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(x: E): E\n"
    "    return x;\n"
    "  end Get;\n"
    "end CS;\n";

}  // namespace

// ---------------------------------------------------------------------------
// The issue's literal repro: a generic implementer of a generic interface,
// reached through `IGet<string>`, in a FRESH string (so the string carries a
// reference count and the copy is observable). RED on the base: the §28.9
// over-release abort (exit 134) on the plain leg, and the ASan leg's SEGV in
// `bz_string_to_utf8z` on the truncated argument.
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_enclosing_type_param_copy_10494,
           issue_10494_literal_repro_spec_28_3_clause_1) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLibSrc});
    mods.push_back({"App",
                    "module App;\n"
                    "import Lib;\n"
                    "public class Prog\n"
                    "  static method D3(e: IGet<string>, s: string): string\n"
                    "    return e.Get(s);\n"
                    "  end D3;\n"
                    "  public static method Main()\n"
                    "    for var i in 0..<200 do\n"
                    "      var s := \"y\" + i.ToString();\n"
                    "      if i = 199 then\n"
                    "        Console.WriteLine(D3(new CS<string>(), s));\n"
                    "      end if;\n"
                    "    end for;\n"
                    "  end Main;\n"
                    "end Prog;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "y199\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The same shape with the dispatch LOOPED 200 times, so the copy the callee
// mints is released 200 times: a fix that minted without the caller
// transferring would leak, and a fix that minted twice would over-release.
// RED on the base: the §28.9 over-release abort (exit 134).
// ---------------------------------------------------------------------------
BEZEL_TEST(imported_generic_interface_enclosing_type_param_copy_10494,
           looped_dispatch_mints_one_copy_spec_28_3_clause_1) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLibSrc});
    mods.push_back({"App",
                    "module App;\n"
                    "import Lib;\n"
                    "public class Prog\n"
                    "  static method D3(e: IGet<string>, s: string): string\n"
                    "    return e.Get(s);\n"
                    "  end D3;\n"
                    "  public static method Main(): int\n"
                    "    var t := 0;\n"
                    "    for var i in 0..<200 do\n"
                    "      var s := \"y\" + i.ToString();\n"
                    "      using var c := new CS<string>();\n"
                    "      var r := D3(c, s);\n"
                    "      t := t + r.Length;\n"
                    "    end for;\n"
                    "    Console.WriteLine(t);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Prog;\n"});
    JitResult r = bezel::test::runAotModulesChecked(std::move(mods), "App");
    ranWith(r, "690\n");
    assertNoLeak(r);
}
