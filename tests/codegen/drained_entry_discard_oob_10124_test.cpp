// Spec-derived regression test for issue #10124 — the DISCARD of a drained
// `DrainedEntry<K, V>` loop variable (`_ := entry;` over
// `for var entry in d.Drain() do … end`) ran a CLASS disposal on the entry's
// `{K, V}` AGGREGATE and read the entry's KEY string as a Bezel vtable: an
// AddressSanitizer heap-buffer-overflow READ of size 8 (§17.13, §28.3,
// stdlib §4.9, v0.363).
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
// ⇒ The drained entry OWNS its `V` (stdlib §4.9's `public owned Value: V;` —
// §28.5's owned-field cascade) and — at K = string — a +1 on the key (§28.9's
// owner model: the entry holds a reference of its OWN on the key). The drain
// runtime (`bz_dict_drain_next_str`) mints that key reference and transfers it
// to the entry, so the entry's discharge releases it.
//
// THE REPRESENTATION. The compiler lowers a drained entry as the BY-VALUE
// `{K key; V* value}` AGGREGATE (the drain loop's `lowerDictDrainFor` alloca —
// the `.Key` / `.Value` reads GEP the same two fields), so the loop variable's
// storage is NOT a pointer to a heap class object: its word 0 is the KEY.
//
// THE DEFECT. §17.13's discard (`_ := expr;`) "disposes the value at the end of
// the discard statement", and the compiler's discard of a named owned binding
// runs the CLASS protocol — it reads the slot's word 0 as a Bezel vtable and
// indirect-calls through it. For a drained entry that word is the key POINTER,
// so the dispatch called through whatever bytes followed the key allocation.
// MEASURED on `r30-c1` (issue #10124): the program died with
// "AddressSanitizer: heap-buffer-overflow … READ of size 8 … 13 bytes after
// 3-byte region", the 3-byte region being the drained key string (`bz_key_dup`
// ← `bz_dict_drain_next_str`) — the "vtable" was read out of the key's bytes
// and `vtable + 0x10` landed past the allocation. The process ABORTED, so the
// entries' destructors never ran and the key references were never released.
//
// THE FIX. The discard discharges the entry's OWNED VALUE (the `V` at field[1]
// — the one thing the class protocol can discharge) and releases the entry's KEY
// (field[0]) at the same site; the entry's own §4.9 protocol (the scope-end
// `drainedEntry` arm) is left to the entry's other owner.
//
// THE ORACLES. The row pins BOTH:
//
//   * the CRASH oracle (`runAot`) — the program must run to completion, exit 0,
//     and print EXACTLY the expected lines. A leak assertion alone cannot
//     prove the absence of a use-after-free or a double free (a UAF aborts the
//     process BEFORE LeakSanitizer prints its summary, so it reads as "0
//     leaked");
//   * the LEAK oracle (`runAotChecked`, which hardcodes `detect_leaks = true`)
//     — the same program under ASan/LSan, with the same exact stdout and no
//     leak report.
//
// ⚠ THE LOOP. The row runs the shape 200 times: a ONE-SHOT leak repro can hide
// under the sanitizer's noise floor, and the loop also pins the per-iteration
// reference balance (a leak of one entry's key per iteration is 200 entries'
// worth).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The iterations the row runs. 200 is the middle of the 100–200 band the lane
// contract asks for, and 200 iterations of the shape is what turns a 3-byte
// key leak into 600 bytes — far above the sanitizer's noise floor.
constexpr int kIterations = 200;

// The issue's literal repro, loop-amplified. The class `R`'s destructor makes
// a missed disposal VISIBLE; the keys are RUNTIME-PRODUCED strings (an
// interpolation), not literals — a literal is an immortal sentinel, so a
// literal key could not tell a balanced reference count from an unbalanced one.
std::string program() {
    return
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  destructor Console.WriteLine($\"disp {V}\"); end destructor;\n"
        "end R;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < " + std::to_string(kIterations) + " do\n"
        "      using var d := new OwningDictionary<string, R>();\n"
        "      d.Add($\"k{1}\", new R(1));\n"
        "      d.Add($\"k{2}\", new R(2));\n"
        "      for var entry in d.Drain() do\n"
        "        _ := entry;\n"
        "      end for;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The expected stdout: the two drained entries' destructors, in drain order,
// once per iteration.
std::string expected() {
    std::string out;
    for (int i = 0; i < kIterations; ++i) out += "disp 1\ndisp 2\n";
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// §17.13 — "the discard form `_ := expr;` disposes the value at the end of the
// discard statement". The drained entry OWNS its `V` (stdlib §4.9), so the
// discard disposes it: the destructor prints `disp 1` / `disp 2`, and the
// entry's key reference is given back (the LEAK oracle below).
// ---------------------------------------------------------------------------

BEZEL_TEST(drained_entry_discard_oob_10124,
           the_discarded_drained_entry_is_disposed_spec_17_13_stdlib_4_9) {
    const std::string want = expected();
    {
        JitResult r = runAot(program());
        BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, want);
    }
    {
        JitResult r = runAotChecked(program());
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
