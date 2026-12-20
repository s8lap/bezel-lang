// Spec-derived regression test for issue #10123 — a §4.9
// `DrainedEntry<K, V>` is NEVER DISPOSED when it is (1) passed to an `owned`
// PARAMETER, (2) stored in an `owned` FIELD, (3) put in an OWNING collection,
// or (4) MOVED from local to local (§28.3, §28.5, §28.11, stdlib §4.9,
// v0.363).
//
// THE DECLARATION (stdlib §4.9, v0.363), VERBATIM:
//
//     public class DrainedEntry<K, V>: IDisposable where V: class
//       public constructor(key: K, owned value: V);  // ownership of value transfers in
//       public readonly property Key: K;             // borrow / value copy of the key
//       public owned Value: V;                        // owned — DrainedEntry is a class,
//                                                     //   so it may own its Value field
//     end DrainedEntry;
//
// ⇒ The entry OWNS its `V` (stdlib §4.9's `public owned Value: V;` — §28.5's
// owned-field cascade), and — at K = string — a +1 on the key (§28.9's owner
// model: the entry holds a reference of its OWN on the key). So an entry that
// is never discharged leaks BOTH.
//
// THE ROOT CAUSE. The entry is a CLASS, but it is LOWERED as the by-value
// `{K, V}` struct (it has no user `TypeDecl`, hence no vtable and no heap
// block). Every DECLARATION-shaped discharge mechanism — an owned parameter, an
// owned field, an owning collection's element, a moved local — is driven by
// the type's DECLARATION, so the entry's own protocol was never reached and
// its owned `V` was never disposed.
//
// THE FOUR DEFECTS (issue #10123; MEASURED on r30-c1 under ASan/LSan, the
// destructor's own `disp N` line making the miss visible):
//
//   1. THE OWNED PARAMETER. `Take(move entry)` where `Take(owned e:
//      DrainedEntry<string, R>)` — §28.3: an `owned` parameter is discharged
//      at the end of the method unless it is moved / returned / disposed.
//      MEASURED: no `disp 1`, and 102 byte(s) leaked in 6 allocation(s).
//   2. THE OWNED FIELD. `public owned E: DrainedEntry<string, R>;` — §28.5:
//      an `owned` field is discharged with its owner. MEASURED: no `disp 1`,
//      and 67 byte(s) leaked in 4 allocation(s).
//   3. THE OWNING COLLECTION. `xs.Add(move entry)` into an
//      `OwningArray<DrainedEntry<string, R>>` — §28.11's element-slot policy:
//      an owning collection of a class type owns every element, and the
//      collection's `Dispose()` "disposes every live element". MEASURED: no
//      `disp`, and 67 byte(s) leaked in 4 allocation(s).
//   4. THE MOVED LOCAL. `var a := move entry; var b := move a;` — §28.3: the
//      moved-into local owns the value and is discharged at the end of its
//      scope. MEASURED: no `disp 1`, and 67 byte(s) leaked in 4
//      allocation(s).
//
// THE COMMON HEADER (the destructor makes a missed disposal visible):
//
//     module M;
//     public class R
//       public V: int;
//       public constructor(v: int) V := v; end constructor;
//       destructor Console.WriteLine($"disp {V}"); end destructor;
//     end R;
//
// THE ORACLES. Each row pins BOTH:
//
//   * the CRASH oracle (`runAot`) — the program must run to completion, exit
//     0, and print EXACTLY the expected lines. A leak assertion alone cannot
//     prove the absence of a use-after-free or a double free (a UAF aborts
//     the process BEFORE LeakSanitizer prints its summary, so it reads as
//     "0 leaked");
//   * the LEAK oracle (`runAotChecked`, which hardcodes `detect_leaks = true`)
//     — the same program under ASan/LSan, with the same exact stdout and no
//     leak report.
//
// ⚠ THE ORACLE TRAP. `runAot` fills `JitResult::diagnostics` only on a
// REJECT, so "this program draws no diagnostic X" is VACUOUS on a program that
// COMPILES. The leak is therefore observed through the RUN's own diagnostics
// (the LSan summary is carried as an Error diagnostic), exactly as the
// neighbouring #10122 rows do.
//
// ⚠ THE LOOP. Every row runs the shape 200 times: a ONE-SHOT leak repro can
// hide under the sanitizer's noise floor, and the loop also pins the
// per-iteration reference balance (a leak of one entry per iteration is
// 200 entries' worth).
//
// ⚠ THE ORDER. §28.11's "Dispose() of the collection … disposes every live
// element" is discharged in REVERSE insertion order for the ordered owning
// families (last-inserted first) — the same order `bz_array_free`'s own
// element walk uses. Row 3 pins it.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// The iterations every row runs. 200 is the middle of the 100–200 band the
// lane contract asks for, and 200 iterations of the shape is what turns a
// 67-byte leak into more than 13 000 bytes — far above the sanitizer's noise
// floor.
constexpr int kIterations = 200;

// The issue's common header: the class whose destructor makes a missed
// disposal VISIBLE.
std::string header() {
    return
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  destructor Console.WriteLine($\"disp {V}\"); end destructor;\n"
        "end R;\n";
}

// A program whose `Main` runs `body` 200 times. `decls` is the text between
// the common header and the `C` class (the helper types a row needs).
std::string program(const std::string& decls, const std::string& body) {
    return header() + decls +
        "public class C\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < " + std::to_string(kIterations) + " do\n"
        "      " + body +
        "      i := i + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The expected stdout of `lines` repeated once per iteration.
std::string expected(const std::string& lines) {
    std::string out;
    for (int i = 0; i < kIterations; ++i) out += lines;
    return out;
}

// A row's two oracles: the CRASH one (`runAot`) and the LEAK one
// (`runAotChecked`). Both assert the EXACT stdout and the exit code; the
// second also asserts that no leak was reported.
void expectExactStdoutAndNoLeak(const std::string& prog,
                                const std::string& want) {
    {
        JitResult r = runAot(prog);
        BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, want);
    }
    {
        JitResult r = runAotChecked(prog);
        BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, want);
        // The LEAK oracle: the LeakSanitizer summary is carried as an Error
        // diagnostic on the run's result.
        for (const auto& d : r.diagnostics.diagnostics())
            BEZEL_EXPECT_TRUE(d.message.find("byte(s) leaked") ==
                              std::string::npos);
    }
}

// The two-entry OWNING dictionary every row drains — the drain is what
// PRODUCES the §4.9 entries.
std::string twoEntryDictionary() {
    return
        "using var d := new OwningDictionary<string, R>();\n"
        "      d.Add($\"k{1}\", new R(1));\n"
        "      d.Add($\"k{2}\", new R(2));\n";
}

}  // namespace

// ── 1. THE OWNED PARAMETER (§28.3) ───────────────────────────────────────────

BEZEL_TEST(drained_entry_disposal_10123,
           the_owned_parameter_entry_is_disposed_spec_28_3_stdlib_4_9) {
    // §28.3: an `owned` parameter is a MUST-USE obligation — it is discharged
    // at the end of the method unless it is moved / returned / disposed. The
    // §4.9 entry OWNS its `V` (stdlib §4.9's `public owned Value: V;`), so
    // the parameter's discharge disposes the `V`: the destructor prints
    // `disp 1` at the end of `Take`, after the key was read.
    //
    // The iteration prints `k1`, `disp 1`, `k2`, `disp 2`, `end`.
    expectExactStdoutAndNoLeak(
        header() +
            "public class C\n"
            "  static method Take(owned e: DrainedEntry<string, R>)\n"
            "    Console.WriteLine(e.Key);\n"
            "  end Take;\n"
            "  public static method Main(): int\n"
            "    var i := 0;\n"
            "    while i < " + std::to_string(kIterations) + " do\n"
            "      " + twoEntryDictionary() +
            "      for var entry in d.Drain() do\n"
            "        Take(move entry);\n"
            "      end for;\n"
            "      Console.WriteLine(\"end\");\n"
            "      i := i + 1;\n"
            "    end while;\n"
            "    return 0;\n"
            "  end Main;\n"
            "end C;\n",
        expected("k1\ndisp 1\nk2\ndisp 2\nend\n"));
}

// ── 2. THE OWNED FIELD (§28.5) ───────────────────────────────────────────────

BEZEL_TEST(drained_entry_disposal_10123,
           the_owned_field_entry_is_disposed_spec_28_5_stdlib_4_9) {
    // §28.5: an `owned` FIELD is discharged with its owner — the owner's
    // discharge cascades into the field's value. The §4.9 entry OWNS its `V`
    // (stdlib §4.9's `public owned Value: V;`), so the cascade disposes the
    // `V`: the destructor prints `disp 1` at the end of the owner's scope,
    // after the key was read.
    //
    // The iteration prints `k1`, `disp 1`, `k2`, `disp 2`, `end`.
    expectExactStdoutAndNoLeak(
        program(
            "public class H\n"
            "  public owned E: DrainedEntry<string, R>;\n"
            "  public constructor(owned e: DrainedEntry<string, R>) E := e;"
            " end constructor;\n"
            "end H;\n",
            twoEntryDictionary() +
            "for var entry in d.Drain() do\n"
            "        using var h := new H(move entry);\n"
            "        Console.WriteLine(h.E.Key);\n"
            "      end for;\n"
            "      Console.WriteLine(\"end\");"),
        expected("k1\ndisp 1\nk2\ndisp 2\nend\n"));
}

// ── 3. THE OWNING COLLECTION (§28.11) ────────────────────────────────────────

BEZEL_TEST(drained_entry_disposal_10123,
           the_owning_collection_entry_is_disposed_spec_28_11_stdlib_4_9) {
    // §28.11's element-slot policy: an OWNING collection of a class type owns
    // every element ("class / interface type | borrows | owned"), and the
    // collection's `Dispose()` "disposes every live element". The §4.9 entry
    // OWNS its `V` (stdlib §4.9's `public owned Value: V;`), so each stored
    // entry's `V` is disposed with the collection.
    //
    // The ORDER is pinned: the ordered owning families dispose LAST-INSERTED
    // FIRST (§28.11's dispose order, the same order the collection's own
    // element walk uses), so the iteration prints `k2`, `end`, `disp 2`,
    // `disp 1` — the two entries are disposed at the END of the block (the
    // `using var xs` scope), after the key was read.
    expectExactStdoutAndNoLeak(
        program(
            "",
            twoEntryDictionary() +
            "using var xs := new OwningArray<DrainedEntry<string, R>>();\n"
            "      for var entry in d.Drain() do\n"
            "        xs.Add(move entry);\n"
            "      end for;\n"
            "      Console.WriteLine(xs[1].Key);\n"
            "      Console.WriteLine(\"end\");"),
        expected("k2\nend\ndisp 2\ndisp 1\n"));
}

// ── 4. THE MOVED LOCAL (§28.3) ───────────────────────────────────────────────

BEZEL_TEST(drained_entry_disposal_10123,
           the_moved_local_entry_is_disposed_spec_28_3_stdlib_4_9) {
    // §28.3: `move` TRANSFERS the obligation — the local the value is moved
    // INTO owns it and is discharged at the end of its scope. The §4.9 entry
    // OWNS its `V` (stdlib §4.9's `public owned Value: V;`), so the local's
    // discharge disposes the `V`: the destructor prints `disp 1` at the end
    // of the loop iteration, after the key was read.
    //
    // The iteration prints `k1`, `disp 1`, `k2`, `disp 2`, `end`.
    expectExactStdoutAndNoLeak(
        program(
            "",
            twoEntryDictionary() +
            "for var entry in d.Drain() do\n"
            "        var a := move entry;\n"
            "        var b := move a;\n"
            "        Console.WriteLine(b.Key);\n"
            "      end for;\n"
            "      Console.WriteLine(\"end\");"),
        expected("k1\ndisp 1\nk2\ndisp 2\nend\n"));
}

// ── 5. THE NULLABLE ELEMENT (§7.2) — the SOUNDNESS row ───────────────────────

BEZEL_TEST(drained_entry_disposal_10123,
           the_nullable_element_collection_does_not_crash_spec_7_2_stdlib_4_9) {
    // §7.2: `DrainedEntry<K, V>?` is §7.2's optional VALUE type, and its LLVM
    // layout is the TAGGED carrier — NOT the by-value `{K, V}` struct that
    // the entry's discharge protocol reads (the protocol GEPs into the
    // struct's two fields and disposes the owned `V` at field[1]).
    //
    // So the owning-collection walk of rows 1–4 must NOT run the entry
    // protocol over a NULLABLE element. MEASURED on the #10123 fix's own tree
    // (the base of this fix-forward): `OwningArray<DrainedEntry<string, R>?>`
    // compiled and ran on r30-c1 (leaking 20 400 B in 1 200 allocations over
    // 200 iterations) and CRASHED on the fix with
    // `AddressSanitizer: heap-buffer-overflow` — the walk strided 16 bytes
    // over the array's 8-byte slots and dereferenced the NEXT slot's payload
    // as the entry's owned `V` pointer. A program the compiler ACCEPTS may
    // not become a wild-pointer dereference.
    //
    // WHAT THIS ROW PINS: the program compiles, runs to completion and exits
    // 0, and the ASan leg reports NO memory error.
    //
    // WHAT IT DOES NOT PIN: the leak. The NULLABLE spelling of the builtin
    // entry is broken INDEPENDENTLY of #10123 — its lowering carries no
    // `{K, V}` payload at all (`DrainedEntry<string, R>?` lowers to the
    // 8-byte `{i8, i32}` carrier), so the entries' `V`s still leak here even
    // after this fix-forward. That is a separate defect (the nullable
    // LOWERING), and it is the BASE's behaviour for this shape — so this row
    // asserts only that the program does not CRASH.
    const std::string prog = program(
        "",
        twoEntryDictionary() +
        "using var xs := new OwningArray<DrainedEntry<string, R>?>();\n"
        "      for var entry in d.Drain() do\n"
        "        xs.Add(move entry);\n"
        "      end for;\n"
        "      Console.WriteLine(\"end\");");
    const std::string want = expected("end\n");
    {
        // The CRASH oracle: the program must run to completion, exit 0 and
        // print exactly the expected lines. Without the fix-forward the walk
        // dereferences a wild pointer — the run dies on a signal (`exitCode`
        // -1) or the last iteration's output is lost.
        JitResult r = runAot(prog);
        BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, want);
    }
    {
        // The ASan oracle: the walk's out-of-bounds read is reported by the
        // sanitizer, and the harness turns that report into `ran = false` plus
        // an Error diagnostic.
        //
        // WHY THE LENIENT ORACLE (issue #2214's `runAotCheckedLenient`) and
        // NOT `runAotChecked`: `runAotChecked` hardcodes
        // `detect_leaks=1:exitcode=99`, so a LEAK is a VERDICT there — and
        // the NULLABLE spelling's own lowering defect still leaks (see the
        // comment above). The Lenient oracle disables LeakSanitizer at
        // runtime (`detect_leaks=0`) while leaving the generated-code
        // AddressSanitizer ACTIVE, so the walk's out-of-bounds READ — the
        // defect this row exists for — is still caught, and the unrelated
        // leak is not mistaken for one.
        JitResult r = runAotCheckedLenient(prog);
        BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, want);
        for (const auto& d : r.diagnostics.diagnostics())
            BEZEL_EXPECT_TRUE(d.message.find("AddressSanitizer") ==
                              std::string::npos);
    }
}
