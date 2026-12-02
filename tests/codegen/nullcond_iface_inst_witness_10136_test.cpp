// Regression tests for issue #10136 — the `?.` spelling of an INTERFACE
// method call on a receiver typed at a GENERIC interface's INSTANTIATION
// dispatched the implementing class's FIRST instantiation's witness.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// spec §11.1 (v0.361): "A generic interface may be listed at two or more
// instantiations … §11.2's matching rule is applied once per obligation, each
// under its own instantiation's substitution" — so `IA<string>`'s obligation has
// the `Get(v: string)` witness, and a call at `IA<string>` must run it.
// §11.2 *Generic members* (v0.361): "The interface's substitution maps each of the
// interface's type parameters to the implementing type's argument" — the two
// instantiations are DISTINCT obligations with DISTINCT witnesses.
// §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it performs the
// access" — the access is the one §26.5 resolves for `x.Foo(args)`, so the two
// spellings are ONE access and must not disagree.
//
// The `.` spelling of the SAME call on the SAME receiver was correct:
// `lowerCallDispatch` hands the receiver's type to `emitMethodCall`
// (`pendingIfaceRecvTy_`, #5115) and the receiver's POSITIONAL instantiation
// arguments with it (`pendingIfaceInstArgs_`, #6631), and `emitMethodCall` then
// selects that instantiation's itab through `bz_itable_lookup_inst`.
//
// The `?.` spelling (`lowerNullCondCall`) called `emitMethodCall` WITHOUT that
// hand-off, so the dispatch fell back to the SHARED interface descriptor
// (`bz_itable_lookup`) — the implementing class's FIRST instantiation of the
// interface.
//
// MEASURED (issue #10136, on this tree's base): `b?.Get("abcd")` on a receiver
// typed `IA<string>` printed 42 — `IA<int>`'s witness, with the `string`
// argument read at the `int` parameter — where §11.1 / §11.2 require 7. The
// `.` spelling of the same call on the same receiver printed 7.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The `?.` spelling makes the SAME hand-off the `.` spelling makes, and both
// spellings resolve the receiver's instantiation through the ONE shared helper
// (`ifaceReceiverInstArgs`), so the two cannot drift.
//
// ── ORACLE DISCIPLINE ──────────────────────────────────────────────────────
//
// Every row asserts the program's OWN output (the value the dispatch produced)
// and its exit code, so a fix that merely silenced a diagnostic cannot pass.
// The 200-iteration row runs the checked oracle (`runAotChecked`), the one
// whose contract is dispose-exactly-once, so the OWNERSHIP shape (a `using
// var` class instance per iteration) is leak-checked as well as value-checked.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// (1) THE ISSUE'S REPRO, VERBATIM. The class lists `IA<int>` FIRST and
// `IA<string>` SECOND, and the call is at `IA<string>` — so the SHARED
// descriptor (the class's first instantiation) is the WRONG one.
//
// Base: "42". Fixed: "7".
const char* kIssueRepro =
    "module M;\n"
    "public interface IA<T>  method Get(v: T): int;  end IA;\n"
    "public class Impl: IA<int>, IA<string>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(v: int): int return 42; end Get;\n"
    "  public method Get(v: string): int return 7; end Get;\n"
    "end Impl;\n"
    "public class Prog\n"
    "  public static method Main()\n"
    "    using var a := new Impl();\n"
    "    var b: IA<string> := a;\n"
    "    Console.WriteLine((b?.Get(\"abcd\") ?? 0).ToString());\n"
    "  end Main;\n"
    "end Prog;\n";

// (2) THE SECOND INSTANTIATION ORDER — the class lists `IA<string>` FIRST and
// `IA<int>` SECOND, and the call is at `IA<int>` (now the SECOND
// instantiation). The shared descriptor is again the wrong one, and in the
// OTHER direction: the base ran `IA<string>`'s witness.
//
// Base: "7". Fixed: "42".
const char* kReversedOrder =
    "module M;\n"
    "public interface IA<T>  method Get(v: T): int;  end IA;\n"
    "public class Impl: IA<string>, IA<int>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(v: string): int return 7; end Get;\n"
    "  public method Get(v: int): int return 42; end Get;\n"
    "end Impl;\n"
    "public class Prog\n"
    "  public static method Main()\n"
    "    using var a := new Impl();\n"
    "    var b: IA<int> := a;\n"
    "    Console.WriteLine((b?.Get(5) ?? 0).ToString());\n"
    "  end Main;\n"
    "end Prog;\n";

// (3) THE 200-ITERATION LOOP — the OWNERSHIP shape (a `using var` class
// instance per iteration) under the leak-checked oracle. The TOTAL is the
// observed value: 200 x 7 = 1400.
//
// Base: "8400" (200 x 42 — the FIRST instantiation's witness). Fixed: "1400".
const char* kLoop200 =
    "module M;\n"
    "public interface IA<T>  method Get(v: T): int;  end IA;\n"
    "public class Impl: IA<int>, IA<string>\n"
    "  public constructor() end constructor;\n"
    "  public method Get(v: int): int return 42; end Get;\n"
    "  public method Get(v: string): int return 7; end Get;\n"
    "end Impl;\n"
    "public class Prog\n"
    "  public static method Main()\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var a := new Impl();\n"
    "      var b: IA<string> := a;\n"
    "      total := total + (b?.Get(\"abcd\") ?? 0);\n"
    "    end for;\n"
    "    Console.WriteLine(total.ToString());\n"
    "  end Main;\n"
    "end Prog;\n";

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S REPRO. The `?.` spelling of the interface call on a
// receiver typed `IA<string>` runs `IA<string>`'s witness.
//
// spec §11.1 / §11.2 / §7.5 (v0.361).
// Base: "42" (the class's FIRST instantiation's witness). Fixed: "7".
// ===========================================================================
BEZEL_TEST(codegen_nullcond_iface_inst_witness_10136,
           nullcond_interface_call_runs_the_receivers_instantiation_witness) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

// ===========================================================================
// ROW 2 — THE SECOND INSTANTIATION ORDER. The class lists `IA<string>` first
// and `IA<int>` second, and the call is at `IA<int>`: the shared descriptor is
// wrong in the OTHER direction, so the row also shows the dispatch is not
// merely "the first one" but "whichever the shared descriptor names".
//
// spec §11.1 / §11.2 / §7.5 (v0.361).
// Base: "7" (`IA<string>`'s witness). Fixed: "42".
// ===========================================================================
BEZEL_TEST(codegen_nullcond_iface_inst_witness_10136,
           nullcond_interface_call_runs_the_second_listed_instantiation_witness) {
    JitResult r = runAot(kReversedOrder);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n");
}

// ===========================================================================
// ROW 3 — THE 200-ITERATION OWNERSHIP LOOP under the checked oracle: the
// dispatch is right on every iteration and nothing leaks.
//
// spec §11.1 / §11.2 / §7.5 / §28.9 (v0.361).
// Base: "8400" (200 x 42). Fixed: "1400" (200 x 7).
// ===========================================================================
BEZEL_TEST(codegen_nullcond_iface_inst_witness_10136,
           nullcond_interface_call_instantiation_witness_loop_200_lsan_clean) {
    JitResult r = runAotChecked(kLoop200);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1400\n");
    assertNoLeak(r);
}
