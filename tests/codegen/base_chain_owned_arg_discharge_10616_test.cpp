// Regression tests for issue #10616 — §28.3.11 "Unbound owned temporaries",
// §28.3 "A callee that stores a plain argument", §28.9, §28.11 and §12.8
// "Constructor chaining" (v0.361).
//
// THE DEFECT. An OWNED value passed to a BASE-CHAIN constructor call —
// `base(new Res())` — was DROPPED: nothing ever disposed it, so the program
// leaked it. The DIRECT-call twin (`new Box(new Res())` — the same class, the
// same non-`owned` field, the same owned argument) was NOT leaked: the
// compiler treats that argument as an owned sink and discharges the value.
//
// MEASURED on the base (r30-c1), the issue's repro verbatim, 200 iterations,
// under `bezelc --sanitize=address`:
//
//     ok
//     ==...==ERROR: LeakSanitizer: detected memory leaks
//     Direct leak of 3200 byte(s) in 200 object(s) allocated from:
//         #1 ... in bz$NGB.D2$ctor
//     SUMMARY: AddressSanitizer: 3200 byte(s) leaked in 200 allocation(s).
//
// The DIRECT twin (`new Box(new Res())`) is CLEAN on the same compiler: exit
// 0, 0 bytes leaked. So the trigger is the CHAIN call, not the class and not
// the argument's shape.
//
// THE LAYER. The obligation is discharged by the CALL-ARGUMENT path's
// class-instance arm (`Emitter::buildOrderedArgs`, LlvmBackend_Assign.cpp):
// an argument that is a FRESH OWNED CLASS PRODUCER (`new`, `move x`, an
// owned-operator result, an `owned`-returning call) and lands at a BORROW
// (plain) formal is an unbound owned temporary — §28.3.11 — and the arm
// registers its discharge at the scope end, through the object's own vtable.
//
// `Emitter::emitChainCall` (LlvmBackend_Setup.cpp) lowers the §12.8 chain
// call's arguments with its OWN loop — it cannot call `buildOrderedArgs`,
// whose signature takes an `ast::Param` list while the chain target is a
// `sema::ConstructorSymbol` — so the arm never ran there, no discharge was
// registered, and the value was owned by NOBODY.
//
// THE FIX. The class-instance arm's classifier and registrar are extracted
// into ONE shared helper (`Emitter::registerFreshOwnedClassArgTemp`), and
// the chain-call site routes its arguments through it — so a `base(...)` /
// `this(...)` argument is treated exactly as the direct `new` site's is. The
// chain site registers on `pendingChainOutDisposals_` — the root-scope
// channel the `out owned var` / `out using var` chain arms already use
// (fix #4975), drained by the first `lowerScopedBlock` — because the leading
// chain call precedes the constructor body's root dispose scope.
//
// EVERY ROW IS ON THE CHECKED ORACLE (`runAotChecked`): a leak row must be on
// it — `runAot` does not leak-check (tests/README.md), so a leak row there
// would pass on BOTH sides of its fix.
//
// THE CONTROLS (the shapes that decide the fix's boundary) are NOT gtest rows
// — they are green on the base — so they live in the lane's
// `corpus-candidates/` directory: the DIRECT twin (`new Box(new Res())`),
// the `owned`-FORMAL twin (`base(new Res())` against an `owned v: Res`
// formal, where the CALLEE owns the value and discharges it), and the
// `owned`-FIELD store (`this.v := v` into an `owned v: Res` field, which the
// ownership pass REJECTS: "a borrow cannot be stored into an `owned` field").

#include <iostream>
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and the EXACT expected output was produced.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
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

// The issue's own repro, VERBATIM (the program text of #10616).
//
// `Box.v` is a BORROWING class-typed field (a non-`owned` class-typed field
// stores a plain reference — §28.3's *The admission*), so the base's
// constructor does NOT take ownership of the `Res`: the value is the CALL
// SITE's to discharge, and the chain-call site must discharge it exactly as
// the direct `new` site does.
//
// The 200-iteration loop is what makes the leak decisive: one `Res` per
// iteration is 16 B, so the base leaks 3200 B in 200 allocations — a
// one-shot repro can hide under the sanitizer's noise.
const char* kIssueRepro =
    "module NGB;\n"
    "public class Res\n"
    "  destructor end destructor;\n"
    "end Res;\n"
    "public class Box\n"
    "  public v: Res;\n"
    "  public constructor(v: Res) this.v := v; end constructor;\n"
    "end Box;\n"
    "class D2 : Box\n"
    "  public constructor() base(new Res()); end constructor;\n"
    "end D2;\n"
    "class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var d2 := new D2();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The SIBLING chain twin: `this(...)` reaches the SAME chain-call lowering
// (§12.8's `base(...)` and `this(...)` are one site — `emitChainCall`), so
// the same value is dropped there. On the base this leaks the same
// 3200 B / 200 allocations.
//
// The two ctors are told apart by their arity, and the parameterless one is
// the one the program calls.
const char* kThisChainRepro =
    "module PTC;\n"
    "public class Res\n"
    "  destructor end destructor;\n"
    "end Res;\n"
    "public class Box\n"
    "  public v: Res;\n"
    "  public constructor(v: Res) this.v := v; end constructor;\n"
    "  public constructor() this(new Res()); end constructor;\n"
    "end Box;\n"
    "class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var b := new Box();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (r30-c1): "ok" and
// "SUMMARY: AddressSanitizer: 3200 byte(s) leaked in 200 allocation(s)".
// Fixed: the same output and NO leak.
// ===========================================================================
BEZEL_TEST(base_chain_owned_arg_10616,
           base_chain_new_arg_is_discharged) {
    JitResult r = runAotChecked(kIssueRepro);
    didNotCrash(r, 0, "ok\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 2 — THE SIBLING `this(...)` CHAIN TWIN.
//
// The same chain-call lowering, reached through the other spelling. On the
// base this leaks the same 3200 B / 200 allocations; with the fix the value
// is discharged exactly once.
// ===========================================================================
BEZEL_TEST(base_chain_owned_arg_10616,
           this_chain_new_arg_is_discharged) {
    JitResult r = runAotChecked(kThisChainRepro);
    didNotCrash(r, 0, "ok\n");
    assertNoLeak(r);
}
