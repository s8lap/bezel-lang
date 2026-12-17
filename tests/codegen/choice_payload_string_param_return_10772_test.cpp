// fix #10772 (§35.3 *Construction and payload ownership* / §28.9
// *Runtime-managed types* / §35.4, v0.362): a §35.3 choice-case construction
// whose payload borrows a by-value `string` PARAMETER, and whose constructed
// value is RETURNED, left the payload naming the CALLER's one reference — the
// caller released it at the end of the full expression, and the payload's
// read was a heap-use-after-free.
//
// THE DEFECT (MEASURED on r30-c1, 200 iterations, `bezelc --sanitize=address`:
// every UAF row below aborts with "heap-use-after-free … READ of size 8 … in
// bz$P.Program$Use", the string freed in bz$P.Program$Step and allocated in
// bz$P.Program$Mk). A by-value `string` parameter is an unowned BORROW of the
// caller's one reference (§28.1 / §28.3's producers table), and the §35.3
// construction stores the payload argument RAW: the only construction-site
// retain is #6170's, and it is armed for an #6170 value-like choice OWNER
// local's borrow argument — not for a construction that leaves the callee.
// So `Ch.Has(a)` returned to a caller left the payload naming a string the
// caller then freed.
//
// THE FIX. The payload takes a reference of its own to the borrowed argument
// (§28.9 *Held while referenced*: "a runtime-managed value is not reclaimed
// while any live location refers to it — … whatever that location's declared
// type"), so the caller's release after the call frees only the caller's own.
// The retain lands where the parameter is lowered — the #9771 hook
// (`paramRawStoreRetainArgs_`), the same hook #9823's foreign-store rule uses,
// so an armed #6170 owner local's construction (which retains at the
// construction site instead) is never retained twice.
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on; LeakSanitizer off)
// pins the use-after-free and the exact output. The payload's reference is
// released by the HOLDER's end — the §35.4 holder-end release, the open
// aggregate-release gap the R47 #9543 census lists as its own S7a item
// (`emitChoiceStringFieldReleases` is not reached for a choice payload) — so
// the UAF rows do not pin leaks, exactly as #9823's UAF rows do not. The
// CONTROLS that pin a leak (a payload built from a call result) and the
// base-green controls (a payload built from a literal, a local, a class
// instance, an `Object`) are corpus candidates, not gtest rows.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotCheckedLenient;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The two-module twin of `runAotCheckedLenient` (see the note at the end of
// tests/support/aot_support.hpp: "this is three lines").
JitResult runModulesLenient(const std::vector<ModuleSource>& modules,
                            std::string_view entry) {
    bezel::codegen::CodegenOptions opts;
    opts.checkedContracts = true;
    opts.sanitizeAddress = true;
    return bezel::test::runAotModulesImpl(
        modules, entry, "runAotModulesCheckedLenient", opts,
        "detect_leaks=0:exitcode=99:abort_on_error=0");
}

// The ISSUE'S REPRO: `t1_choice_local_str_R` of the R47 #9543 census
// (`/var/tmp/bezel-scratch/r47-mv-p05/probes/t1/`), transcribed. `Put` returns
// the §35.3 construction; the caller passes a fresh +1 string and releases it
// at the end of the full expression; `Rd` then reads the payload.
const char* const kIssueRepro =
    "module P; import System; "
    "choice Ch Has(V: string), None; end Ch; "
    "public class Program "
    "  public static method Mk(i: int): string => i.ToString() + \"x\"; "
    "  public static method Use(x: string): int => x.Length; "
    "  public static method Put(a: string): Ch => Ch.Has(a); "
    "  public static method Rd(c: Ch): int => "
    "(case c of Has(var v) => Use(v), _ => 0); "
    "  public static method Step(i: int): int "
    "    var acc := 0; "
    "    var c := Put(Mk(i)); "
    "    acc := acc + Rd(c); "
    "    return acc; "
    "  end Step; "
    "  public static method Main(): int "
    "    var tot := 0; "
    "    for var i in 0..<200 do tot := tot + Step(i); end; "
    "    Console.WriteLine(tot); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The BLOCK-bodied spelling of the same callee: the returned construction is
// the operand of a `return` statement, not of an expression body.
const char* const kBlockBodied =
    "module P; import System; "
    "choice Ch Has(V: string), None; end Ch; "
    "public class Program "
    "  public static method Mk(i: int): string => i.ToString() + \"x\"; "
    "  public static method Use(x: string): int => x.Length; "
    "  public static method Put(a: string): Ch "
    "    return Ch.Has(a); "
    "  end Put; "
    "  public static method Rd(c: Ch): int => "
    "(case c of Has(var v) => Use(v), _ => 0); "
    "  public static method Step(i: int): int "
    "    var acc := 0; "
    "    var c := Put(Mk(i)); "
    "    acc := acc + Rd(c); "
    "    return acc; "
    "  end Step; "
    "  public static method Main(): int "
    "    var tot := 0; "
    "    for var i in 0..<200 do tot := tot + Step(i); end; "
    "    Console.WriteLine(tot); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The same construction through a LOCAL that the callee returns: the local
// escapes, so it is not an #6170 owner local, and its construction retains
// nothing — the borrow left the callee with the local.
const char* const kLocalThenReturn =
    "module P; import System; "
    "choice Ch Has(V: string), None; end Ch; "
    "public class Program "
    "  public static method Mk(i: int): string => i.ToString() + \"x\"; "
    "  public static method Use(x: string): int => x.Length; "
    "  public static method Put(a: string): Ch "
    "    var c := Ch.Has(a); "
    "    return c; "
    "  end Put; "
    "  public static method Rd(c: Ch): int => "
    "(case c of Has(var v) => Use(v), _ => 0); "
    "  public static method Step(i: int): int "
    "    var acc := 0; "
    "    var c := Put(Mk(i)); "
    "    acc := acc + Rd(c); "
    "    return acc; "
    "  end Step; "
    "  public static method Main(): int "
    "    var tot := 0; "
    "    for var i in 0..<200 do tot := tot + Step(i); end; "
    "    Console.WriteLine(tot); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// A NESTED choice: the outer payload is a choice and the inner payload is
// the one that borrows the parameter — the borrow is one level in.
const char* const kNested =
    "module P; import System; "
    "choice Inner Has(V: string), None; end Inner; "
    "choice Outer Has(I: Inner), None; end Outer; "
    "public class Program "
    "  public static method Use(x: string): int => x.Length; "
    "  public static method Put(a: string): Outer => Outer.Has(Inner.Has(a)); "
    "  public static method Rd(c: Outer): int => (case c of "
    "Has(var i) => (case i of Has(var v) => Use(v), _ => 0), _ => 0); "
    "  public static method Step(i: int): int "
    "    var acc := 0; "
    "    var c := Put(\"n\" + i.ToString()); "
    "    acc := acc + Rd(c); "
    "    return acc; "
    "  end Step; "
    "  public static method Main(): int "
    "    var tot := 0; "
    "    for var i in 0..<200 do tot := tot + Step(i); end; "
    "    Console.WriteLine(tot); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// A GENERIC choice at `T = string`: the payload is declared at the bare type
// parameter `T`, so the choice's classification and the payload's type are
// read at the INSTANTIATION (§3.6 rule 2, §14.1).
const char* const kGeneric =
    "module P; import System; "
    "choice Res<T> Ok(V: T), Err; end Res; "
    "public class Program "
    "  public static method Use(x: string): int => x.Length; "
    "  public static method Put<T>(a: T): Res<T> => Res<T>.Ok(a); "
    "  public static method Rd(c: Res<string>): int => "
    "(case c of Ok(var v) => Use(v), _ => 0); "
    "  public static method Step(i: int): int "
    "    var acc := 0; "
    "    var c := Put<string>(\"g\" + i.ToString()); "
    "    acc := acc + Rd(c); "
    "    return acc; "
    "  end Step; "
    "  public static method Main(): int "
    "    var tot := 0; "
    "    for var i in 0..<200 do tot := tot + Step(i); end; "
    "    Console.WriteLine(tot); "
    "    return 0; "
    "  end Main; "
    "end Program;";

}  // namespace

// Row 1 — THE ISSUE'S REPRO.
BEZEL_TEST(choice_payload_string_param_return_10772,
           issue_repro_returned_choice_payload_borrows_by_value_param_spec_35_3) {
    auto r = runAotCheckedLenient(kIssueRepro);
    didNotCrash(r, 0, "690\n");
}

// Row 2 — the BLOCK-bodied spelling of the same callee.
BEZEL_TEST(choice_payload_string_param_return_10772,
           block_bodied_return_of_the_same_construction_spec_35_3) {
    auto r = runAotCheckedLenient(kBlockBodied);
    didNotCrash(r, 0, "690\n");
}

// Row 3 — the construction through a LOCAL that the callee returns.
BEZEL_TEST(choice_payload_string_param_return_10772,
           returned_local_holds_the_borrow_spec_35_3) {
    auto r = runAotCheckedLenient(kLocalThenReturn);
    didNotCrash(r, 0, "690\n");
}

// Row 4 — the payload is a NESTED choice: the borrow is one level in.
BEZEL_TEST(choice_payload_string_param_return_10772,
           nested_choice_payload_carries_the_borrow_spec_35_3) {
    auto r = runAotCheckedLenient(kNested);
    didNotCrash(r, 0, "690\n");
}

// Row 5 — a GENERIC choice at `T = string`.
BEZEL_TEST(choice_payload_string_param_return_10772,
           generic_choice_payload_at_t_string_spec_14_1_35_3) {
    auto r = runAotCheckedLenient(kGeneric);
    didNotCrash(r, 0, "690\n");
}

// Row 6 — the CROSS-MODULE twin: the choice and the callee are declared in
// the dependency, so the case symbol comes from its interface.
BEZEL_TEST(choice_payload_string_param_return_10772,
           cross_module_choice_payload_from_imported_callee_spec_35_3) {
    const std::string lib =
        "module Lib; import System; "
        "public choice Ch Has(V: string), None; end Ch; "
        "public class Program "
        "  public static method Mk(i: int): string => i.ToString() + \"x\"; "
        "  public static method Use(x: string): int => x.Length; "
        "  public static method Put(a: string): Ch => Ch.Has(a); "
        "end Program;";
    const std::string app =
        "module App; import System; import Lib; "
        "public class Program "
        "  public static method Rd(c: Lib.Ch): int => "
        "(case c of Has(var v) => Lib.Program.Use(v), _ => 0); "
        "  public static method Step(i: int): int "
        "    var acc := 0; "
        "    var c := Lib.Program.Put(Lib.Program.Mk(i)); "
        "    acc := acc + Rd(c); "
        "    return acc; "
        "  end Step; "
        "  public static method Main(): int "
        "    var tot := 0; "
        "    for var i in 0..<200 do tot := tot + Step(i); end; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runModulesLenient({ModuleSource{"Lib", lib},
                                 ModuleSource{"App", app}},
                                "App");
    didNotCrash(r, 0, "690\n");
}
