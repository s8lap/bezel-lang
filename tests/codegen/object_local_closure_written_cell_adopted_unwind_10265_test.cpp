// fix #10265 — the residual of #10161: a lambda-CAPTURED `Object?` local
// whose capture CELL MAY HOLD A BOX — a closure WRITES a §8.6 box, a record
// or a `string` into it — and that then ADOPTS an owned instance
// (`o := new Foo(k);`) LEAKED that instance when an exception left the
// scope: its destructor never ran.
//
// THE DEFECT.
//
// §28.3 *Adoption* (v0.361): "a location holding no classified value — an
// uninitialized, polymorphic-null, or unclassified (runtime-managed) one —
// adopts the state of the first classified assignment". After
// `o := new Foo(k);` the local OWNS the instance, and §28.3's exception-path
// discharge must dispose it when the exception leaves the scope.
//
// #10161's fix admitted a captured local to that discharge, but its
// fix-forward EXCLUDED again every captured local that some store gives a
// box or a `string` — the closure-write shape — because admitting it aborted
// with "refcount over-release (box)". MEASURED on r30-c1 under
// `--sanitize=address`, every row below: the destructor count `0` (expected
// 200) and "3200 byte(s) leaked in 200 allocation(s)".
//
// THE FIX.
//
// The over-release was not the discharge (its run-time discriminator leaves
// a box alone): it was the SCOPE's `boxRelease` entry for the local, which
// `rebindDisposalSlot` re-points at the capture CELL HOLDER, so it released
// the cell pointer as if it were a box once the discharge deferred the
// capture-cell free past it. That entry is no longer emitted for a cell
// holder (the §27.5 env destructor owns the cell's box), and the exclusion is
// gone. The discharge of a cell holder acts only while the cell still holds
// the pointer the declaring scope last stored (what a closure wrote there is
// not the scope's, and the env destructor may already have freed it), and it
// empties a capture cell only when it disposed something (a box a closure
// wrote stays for an env that outlives the discharge). The env destructor
// never empties the cell: the scope may still read the local (control 5).
//
// ORACLE. `runAotChecked` (AddressSanitizer over the generated module and
// LeakSanitizer at exit), 200 iterations, every iteration throws. Every row
// asserts the exit code, the exact stdout (the destructor count and the
// accumulated count) and that neither an AddressSanitizer report, the
// runtime's §28.9 over-release check, nor a leak was seen. Rows 1-4 are RED
// on r30-c1 and GREEN with the fix; rows 5 and 6 are the suite's two
// controls, each clean on r30-c1 and RED under a named wrong fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing (LSan prints a SUMMARY line only on a leak).
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long allocs = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long bytes = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
                  << bytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(allocs, 0ull);
    BEZEL_EXPECT_EQ(bytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// Compiled, the sanitizer leg ran, exited normally with the exact output, and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// The captured local starts with `init`, a lambda that WRITES `written` into
// it is formed (and called when `callClosure`), the local then ADOPTS
// `new Foo(k)`, and the throw leaves the scope before the trailing
// `o := null;` — so only §28.3's exception-path discharge can dispose the
// instance: 200 destructor calls for 200 iterations.
JitResult runClosureWrittenCellAdoptedUnwind(const std::string& init,
                                             const std::string& written,
                                             bool callClosure) {
    return runAotChecked(std::string(
        "module P10265;\nimport System;\n"
        "public record Sq\n"
        "  public S: int; public constructor(S: int) this.S := S; end constructor;\n"
        "end Sq;\n"
        "public class Foo\n"
        "  public V: int;\n"
        "  public static D: int := 0;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  destructor\n"
        "    Foo.D := Foo.D + 1;\n"
        "  end destructor;\n"
        "end Foo;\n"
        "public class Program\n"
        "  public static method Boom(k: int): int\n"
        "    if k > 1000 then throw new InvalidOperationException(\"x\"); end if;\n"
        "    return k;\n"
        "  end Boom;\n"
        "  public static method Work(k: int): int\n"
        "    var o: Object? := ") + init + ";\n"
        "    var f := lambda() => do o := " + written + "; end;\n" +
        (callClosure ? "    f();\n" : "") +
        "    o := new Foo(k);\n"
        "    var r := Boom(k + 2000);\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      try\n"
        "        n := n + Work(k);\n"
        "      catch ex: InvalidOperationException =>\n"
        "        n := n + 1;\n"
        "      end;\n"
        "    end for;\n"
        "    Console.WriteLine(Foo.D);\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n");
}

}  // namespace

// 1. the closure writes a §8.6 box (`4`) into a box-initialized local, and is
//    called before the adopting store.
BEZEL_TEST(object_local_closure_written_cell_adopted_unwind_10265,
           closure_written_box_cell_adopted_instance_disposed_on_unwind) {
    expectClean(runClosureWrittenCellAdoptedUnwind("3", "4", true),
                "200\n200\n");
}

// 2. the closure writes a `string`.
BEZEL_TEST(object_local_closure_written_cell_adopted_unwind_10265,
           closure_written_string_cell_adopted_instance_disposed_on_unwind) {
    expectClean(runClosureWrittenCellAdoptedUnwind("\"s\"", "\"t\"", true),
                "200\n200\n");
}

// 3. the closure writes a record (`new Sq(k + 1)`, a §8.6 box).
BEZEL_TEST(object_local_closure_written_cell_adopted_unwind_10265,
           closure_written_record_cell_adopted_instance_disposed_on_unwind) {
    expectClean(
        runClosureWrittenCellAdoptedUnwind("new Sq(k)", "new Sq(k + 1)", true),
        "200\n200\n");
}

// 4. the writing closure is formed but never called: the cell still holds the
//    initializer's box when the local adopts.
BEZEL_TEST(object_local_closure_written_cell_adopted_unwind_10265,
           uncalled_closure_writing_box_cell_adopted_instance_disposed_on_unwind) {
    expectClean(runClosureWrittenCellAdoptedUnwind("3", "4", false),
                "200\n200\n");
}

// CONTROLS (base-clean; each is RED under a plausible wrong fix, named).
//
// 5. The writing closure DIES while the local is still live (`f := lambda()
//    => do end;`), then the scope reads the local. §27.5: the closure wrote
//    the captured VARIABLE, so the local holds the last value written (`4`,
//    not null): 800 = 4 x 200 for each spelling (a box initializer, and a box
//    initializer the scope overwrote before the capture). Clean on r30-c1.
//    RED under the first cut of this fix (615637f1a), whose env destructor
//    EMPTIED the cell when its release freed the box: it printed `0`
//    (rev-c-10265's finding R1).
BEZEL_TEST(object_local_closure_written_cell_adopted_unwind_10265,
           control_closure_dies_local_keeps_last_written_value_spec_27_5) {
    expectClean(runAotChecked(std::string(
        "module P10265;\nimport System;\n"
        "public class Program\n"
        "  public static method WorkA(k: int): int\n"
        "    var o: Object? := 1;\n"
        "    var f := lambda() => do o := 4; end;\n"
        "    f();\n"
        "    f := lambda() => do end;\n"
        "    var r := 0;\n"
        "    if o <> null then r := 4; end if;\n"
        "    return r;\n"
        "  end WorkA;\n"
        "  public static method WorkB(k: int): int\n"
        "    var o: Object? := 2;\n"
        "    o := 3;\n"
        "    var f := lambda() => do o := 4; end;\n"
        "    f();\n"
        "    f := lambda() => do end;\n"
        "    var r := 0;\n"
        "    if o <> null then r := 4; end if;\n"
        "    return r;\n"
        "  end WorkB;\n"
        "  public static method Main(): int\n"
        "    var a := 0;\n"
        "    var b := 0;\n"
        "    for var k in 0..<200 do\n"
        "      a := a + WorkA(k);\n"
        "      b := b + WorkB(k);\n"
        "    end for;\n"
        "    Console.WriteLine(a);\n"
        "    Console.WriteLine(b);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n")),
        "800\n800\n");
}

// 6. The closure writes a box AFTER the adopting store, then dies, then the
//    scope throws (the z6/z7 probes of this lane, with the freed block made
//    observable). The §28.3 unwind discharge of the captured local must not
//    touch what the closure wrote: the env destructor already released that
//    box (#672), so the cell names a FREED block. Four `Bar`s allocated after
//    the closure died take that block over, so a discharge that reads the
//    cell finds a live `Bar` there and disposes it under its owner, which
//    disposes it again: SIGSEGV (MEASURED, 5 of 5 runs, with this fix's
//    parts 1 and 2 but neither the round-1 cell emptying nor the
//    `adoptShadow` guard - rev-c-10265's `bezelc-no3a`). Clean on r30-c1
//    (the local was excluded from the discharge) and with the fix (the cell
//    no longer holds the scope's last store, so the discharge skips it).
//
//    `runAot`, not `runAotChecked`, ON PURPOSE: AddressSanitizer quarantines
//    the freed block, so it is never reused, and the discharge's reads of it
//    happen inside the uninstrumented runtime (`bz_obj_is_string`), so ASan
//    reports nothing either way; only an allocator that reuses the block
//    turns the hidden read into a crash (valgrind on the same build: 800
//    "Invalid read ... free'd by bz_box_release ... by bz$lam$0$envdtor").
//    The adopted `Foo` the closure overwrote still leaks (#10750, declared in
//    scripts/gate/sanitizer_leak_exempt.txt for the forced-ASan leg).
BEZEL_TEST(object_local_closure_written_cell_adopted_unwind_10265,
           control_closure_writes_after_adopt_then_dies_discharge_skips_its_box_spec_28_3) {
    const JitResult r = runAot(std::string(
        "module P10265;\nimport System;\n"
        "public class Foo\n"
        "  public V: int;\n"
        "  public static D: int := 0;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  destructor\n"
        "    Foo.D := Foo.D + 1;\n"
        "  end destructor;\n"
        "end Foo;\n"
        "public class Bar\n"
        "  public V: int;\n"
        "  public static D: int := 0;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  destructor\n"
        "    Bar.D := Bar.D + 1;\n"
        "  end destructor;\n"
        "end Bar;\n"
        "public class Program\n"
        "  public static method Boom(k: int): int\n"
        "    if k > 1000 then throw new InvalidOperationException(\"x\"); end if;\n"
        "    return k;\n"
        "  end Boom;\n"
        "  public static method Work(k: int): int\n"
        "    var g1: Bar? := null;\n"
        "    var g2: Bar? := null;\n"
        "    var g3: Bar? := null;\n"
        "    var g4: Bar? := null;\n"
        "    var o: Object? := 3;\n"
        "    var f := lambda() => do o := 4; end;\n"
        "    o := new Foo(k);\n"
        "    f();\n"
        "    f := lambda() => do end;\n"
        "    g1 := new Bar(k);\n"
        "    g2 := new Bar(k);\n"
        "    g3 := new Bar(k);\n"
        "    g4 := new Bar(k);\n"
        "    var r := Boom(k + 2000);\n"
        "    o := null;\n"
        "    return r;\n"
        "  end Work;\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    for var k in 0..<200 do\n"
        "      try\n"
        "        n := n + Work(k);\n"
        "      catch ex: InvalidOperationException =>\n"
        "        n := n + 1;\n"
        "      end;\n"
        "    end for;\n"
        "    Console.WriteLine(Bar.D);\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\nend Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("800\n200\n"));
}
