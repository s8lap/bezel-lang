// Codegen — issue #9317: `var f := g.S; f := g2.S;` over a function-typed
// AUTO-PROPERTY of a class aborts with the runtime's §28.9 over-release
// check ("two releases for one reference"), over the generic spelling, the
// non-generic spelling and the imported (two-module) spelling alike.
//
// THE RULE. §28.9 (v0.360, "Runtime-managed types"): runtime management
// governs the *function value itself* — the heap-allocated closure object
// that backs it — and every holder of one gives back exactly the reference it
// took. §28.3 (v0.360), the closure bullet's provenance list, item 5: "A
// function value read from a field, a collection, a property or an indexer …
// carries the empty set" — the read LENDS, the holder keeps the reference.
// §23.1 (v0.360, "Auto-properties"): "The compiler generates the backing
// field, and every assignment to an auto-property stores into it" — so an
// auto-property's storage IS a field, and §28.3's rule 5 applies to it
// exactly as to a field.
//
// THE SHAPE. `S` is an auto-property of function type, so the class owns the
// closure the initializer put in the field's slot. `var f := g.S;` is a
// BORROW of that reference (§28.3's item 5: the read lends), so the local
// that takes the borrow must take a reference of its OWN — otherwise the
// reassignment `f := g2.S;`, which releases the value the slot held, releases
// the FIELD's reference instead of the local's, and the class's own disposal
// releases it a second time.
//
// ROOT CAUSE. `collectClosureReleaseEligible`'s local scan (src/codegen/
// LlvmBackend_Setup.cpp) classifies a closure local whose initializer is a
// borrowed read into the "owned alias" class — `closureAliasOwned_` — which
// makes `lowerLocalDecl` emit the bind-time `bz_closure_retain` (the slot
// takes its own reference). The predicate that decides "this initializer is a
// borrowed read" (`isBorrowedClosureRead`) admitted a member read whose
// symbol is a `FieldSymbol` — but an auto-property's symbol is a
// `PropertySymbol` (its own storage member: `storageMemberOf` returns the
// PropertySymbol for auto-storage), so the auto-property spelling was NOT
// recognised as the field read it is. The local therefore landed in the
// BORROW class instead, whose helper (`armClosureLocalRefcount`) is
// deliberately inert, so NO bind-time retain was emitted — while the
// reassignment path (`lowerClosureLocalReassign`) still retained the new
// value and released the displaced one, and the scope-end release still
// released the final one: two releases for the field's one reference.
//
// MEASURED on r30-c1 (the base), `bezelc --sanitize=address --link=system`,
// 200 iterations:
//   generic class, auto-property   rc=134, "bezel: fatal: refcount over-release
//                                  (closure) — two releases for one reference;
//                                  terminating per §28.9"
//   non-generic class, auto-property   the same abort
//   imported class, auto-property      the same abort
//   NON-generic class, PLAIN FIELD     clean (rc=0, prints 2000) — the plain
//                                  field's read IS admitted by the predicate,
//                                  so its bind retains. The plain-field twin
//                                  is a boundary control that is GREEN on the
//                                  base, so it is NOT a gtest row (it is in
//                                  the lane's corpus-candidates directory with
//                                  the spec sentence that decides it).
//
// ORACLE DISCIPLINE. Every row asserts `r.ran` first and unconditionally: an
// abort is reported by the harness as `ran == false` plus a "sanitizer fired
// (crash/abort)" diagnostic, and there is NO skip-absorbing guard (a
// `checkedToolchainSkipped` arm would turn a missing toolchain into a pass).
// The rows use the CHECKED oracle (`runAotChecked` / `runAotModulesChecked`):
// the defect is an ownership defect, and the checked oracle is the one that
// instruments the generated code (ASan) and counts leaks (LSan).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires, and
// the runtime's own §28.9 over-release message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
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
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// 200 iterations, each calling the closure with 1: the initializer's body is
// `x + 9`, so every call answers 10 and the total is 2000.
const char* kExpectedOut = "2000\n";

// The issue's literal repro: a GENERIC class with a function-typed
// auto-property, the property read bound to a local and then REASSIGNED from
// a second instance's property read.
std::string genericProgram() {
    return R"BZL(
module App;
public class G<T>
  public property S: (int) -> int := lambda(x: int) => x + 9;
  public v: T;
  public constructor(v: T) this.v := v; end constructor;
end G;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := new G<int>(1); var g2 := new G<int>(2);
      var f := g.S; f := g2.S; t := t + f(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
}

// The NON-generic twin of the same shape. It is a row, not a control: it is
// RED on the base too — the discriminator the defect turns on is
// auto-property-vs-plain-field, NOT generic-vs-non-generic.
std::string nonGenericProgram() {
    return R"BZL(
module App;
public class GN
  public property S: (int) -> int := lambda(x: int) => x + 9;
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end GN;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := new GN(1); var g2 := new GN(2);
      var f := g.S; f := g2.S; t := t + f(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
}

}  // namespace

// THE REGRESSION ROW — the issue's literal repro, verbatim, in a 200× loop.
//
// RED on the base: the runtime's §28.9 over-release check fires (rc=134) on
// the first reassignment. GREEN with the fix: prints 2000, exits 0, no
// over-release, no leak.
BEZEL_TEST(closure_autoprop_read_reassign_overrelease_9317,
           generic_autoprop_read_reassign_spec_28_9) {
    expectClean(runAotChecked(genericProgram()), 0, kExpectedOut);
}

// The NON-generic twin: the same defect, same abort, same fix. It is a row
// because it is RED on the base — a base-green spelling would pin nothing.
BEZEL_TEST(closure_autoprop_read_reassign_overrelease_9317,
           nongeneric_autoprop_read_reassign_spec_28_9) {
    expectClean(runAotChecked(nonGenericProgram()), 0, kExpectedOut);
}

// The IMPORTED (two-module) spelling: the auto-property is declared in the
// dependency and read from the importer. The importer's read is the same
// borrow of the same field reference, so the same rule decides it.
//
// RED on the base: the same §28.9 abort. GREEN with the fix.
BEZEL_TEST(closure_autoprop_read_reassign_overrelease_9317,
           imported_autoprop_read_reassign_spec_28_9) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib;\n"
                    "public class G<T>\n"
                    "  public property S: (int) -> int := "
                    "lambda(x: int) => x + 9;\n"
                    "  public v: T;\n"
                    "  public constructor(v: T) this.v := v; end constructor;\n"
                    "end G;\n"});
    mods.push_back({"Main",
                    "module Main;\n"
                    "import Lib;\n"
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    var t := 0;\n"
                    "    for var i in 0 ..< 200 do\n"
                    "      var g := new Lib.G<int>(1);\n"
                    "      var g2 := new Lib.G<int>(2);\n"
                    "      var f := g.S; f := g2.S; t := t + f(1);\n"
                    "    end for;\n"
                    "    Console.WriteLine(t);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n"});
    expectClean(runAotModulesChecked(std::move(mods), "Main"), 0, kExpectedOut);
}

// The CAPTURED spelling, named in the issue as the same defect ("c56
// residue 1, `gS_capture`"): the auto-property read is bound to a local and
// the local is CAPTURED by a lambda. §27.5 (v0.360): a closure's captures
// live as long as the closure, and the capture cell's destructor gives the
// captured function value's reference back — so the local must have taken a
// reference of its OWN at the bind, exactly as in the reassignment rows.
//
// RED on the base: the same §28.9 abort (the capture cell's destructor
// releases the backing field's reference, and the class's own disposal
// releases it again). GREEN with the fix.
//
// The sum is 2200, not 2000: the captured closure is called with 1 and its
// body adds 1 (`g(x) + 1`).
BEZEL_TEST(closure_autoprop_read_reassign_overrelease_9317,
           captured_autoprop_read_spec_28_9) {
    const std::string src =
        "module App;\n"
        "public class GN\n"
        "  public property S: (int) -> int := lambda(x: int) => x + 9;\n"
        "  public constructor() end constructor;\n"
        "end GN;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var g0 := new GN();\n"
        "      var g := g0.S;\n"
        "      var h := lambda(x: int) => g(x) + 1;\n"
        "      t := t + h(1);\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(src), 0, "2200\n");
}
