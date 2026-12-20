// fix #10464 (§27.5 Closures / §28.3 Local variables, ownership, and borrows /
// stdlib §4.9 DrainedEntry<K,V>, v0.363): the SCOPE-END `drainedEntry`
// disposal arm of `emitDisposals` GEPs the drained entry's slot as the
// `{K, V}` struct — but when the entry's loop variable is CAPTURED by a
// closure, §27.5's capture boxing REBINDS that slot to a ptr-sized cell
// HOLDER, and the entry struct lives INSIDE the capture cell. The arm's
// field[1] GEP (the owned `V`) therefore reads 8 bytes past the end of an
// 8-byte stack object — an AddressSanitizer stack-buffer-overflow — and it
// disposed whatever the stack happened to hold there.
//
// This is the SCOPE-END twin of the CLOSED #4136 (which routed the EXPLICIT
// `entry.Dispose()` arm's GEPs through `Emitter::boxedStorage`); the scope-end
// arm was never routed, so the twin stayed live.
//
// THE FIX. The scope-end arm stands down for a captured entry: the entry's
// data lives in the capture cell, and the capture cell's own reclaim — the
// `boxedCellFree` arm, which reads the cell's struct BY VALUE — is that
// entry's discharge site. `cellVars_` is keyed by the holder (the disposal's
// own slot), the same test the `stringRelease` arm uses for the same reason
// (fix #9773) and the one the #10168 fix-forward used for the drained entry's
// key release.
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on, LeakSanitizer off):
// the row's load-bearing check is the generated-code ASan's out-of-bounds
// detection over 200 iterations, which a corpus case cannot express. LSan is
// off because the CAPTURED entry's owned `V` (and, for a string key, the
// transferred key string) has no discharge site on this path: the capture
// cell's reclaim frees the CELL, it does not discharge the entry's fields,
// and the environment destructor's `DrainedEntry` arm is gated on
// `freeCellInEnvdtor`, which a for-loop variable never satisfies — the
// non-escaping sibling of the #4135 escaping leak (51.5 B / 3 allocations per
// drained entry, MEASURED). That gap is reported as separate defect material;
// it is NOT introduced here (before the fix the same arm read 8 bytes past
// the holder and disposed whatever the stack held there, so the owned `V`
// was not disposed then either — the program simply crashed instead). The
// neighbouring #4136 rows use the same lenient oracle for the same reason.
//
// The programs below are the issue's own repro shape (a `DrainedEntry` loop
// variable captured by a lambda, drained 200 times). The issue's literal
// program reads `de.Key.Key.Length`, and that read is MASKED by an unrelated
// use-after-free — the `for var e in d` iteration mints a fresh `string` for
// the key and releases it at the end of that iteration, while `k`'s table
// still holds the pointer, so the lambda reads a freed `bz_string_t` before
// the scope-end arm is ever reached. The rows below read the entry's OWNED
// VALUE instead (`de.Value.N`), which isolates the scope-end arm's
// out-of-bounds GEP.

#include <string>

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedLenient;

namespace {

bool has(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

// The issue's repro shape: an `OwningDictionary<DictionaryEntry<string,int>,
// Cls>` drained 200 times, each drained entry captured by a lambda that reads
// the entry's OWNED VALUE (the owned `Cls`'s `N`). The key is a
// `DictionaryEntry<string,int>`, so the entry struct is
// `{ { ptr, i32 }, ptr }` = 24 bytes — WIDER than the 8-byte capture-cell
// holder, which is what makes the scope-end arm's field[1] GEP an
// out-of-bounds read (the same "no reachable same-size shape" argument
// #4136's own header makes for the explicit-`Dispose()` arm).
//
// Expected: prints `1000` (200 rounds x (2 + 3)), exit 0.
std::string structKeyProgram() {
    return
        "module M; public class Cls "
        "  public N: int; "
        "  public constructor(n: int) this.N := n; end constructor; "
        "end Cls; "
        "public class C "
        "  public static method Main(): int "
        "    var d := new Dictionary<string, int>(); "
        "    d.Add(\"a\", 2); d.Add(\"b\" + \"c\", 3); "
        "    var tot := 0; "
        "    for var round in 0..<200 do "
        "      var k := new OwningDictionary<DictionaryEntry<string, int>, Cls>(); "
        "      for var e in d do k.Add(e, new Cls(e.Value)); end for; "
        "      var last := 0; "
        "      for var de in k.Drain() do "
        "        var cl := lambda () => de.Value.N; "
        "        last := last + cl(); "
        "      end for; "
        "      tot := tot + last; "
        "      k.Dispose(); "
        "    end for; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end C;";
}

// The same shape with a PLAIN `string` key, so the entry struct is
// `{ ptr, ptr }` = 16 bytes and the scope-end arm's Step 2 (the key-string
// release at field[0]) is ALSO in the arm. On the base that release read the
// HOLDER's own 8 bytes — the CAPTURE CELL's pointer — and handed it to
// `bz_string_release`, i.e. it released the capture cell as if it were the
// key's string; MEASURED, the capture cell's own reclaim had already NULLed
// the holder by then, so that read landed on NULL and the release was a
// no-op. The load-bearing base failure of BOTH rows is therefore Step 1 (the
// field[1] GEP), and a hypothetical fix that guarded ONLY Step 1 would leave
// both rows green — recorded here so nobody re-derives it.
//
// Expected: prints `1000` (200 rounds x (2 + 3)), exit 0.
std::string stringKeyProgram() {
    return
        "module M; public class Cls "
        "  public N: int; "
        "  public constructor(n: int) this.N := n; end constructor; "
        "end Cls; "
        "public class C "
        "  public static method Main(): int "
        "    var tot := 0; "
        "    for var round in 0..<200 do "
        "      var k := new OwningDictionary<string, Cls>(); "
        "      k.Add(\"ab\", new Cls(2)); k.Add(\"bcd\", new Cls(3)); "
        "      var last := 0; "
        "      for var de in k.Drain() do "
        "        var cl := lambda () => de.Key.Length; "
        "        last := last + cl(); "
        "      end for; "
        "      tot := tot + last; "
        "      k.Dispose(); "
        "    end for; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end C;";
}

}  // namespace

// ---------------------------------------------------------------------------
// The two rows that fail without the fix.
//
// Pre-fix (r30-c1, MEASURED with `scripts/agent_check.sh --no-results-cache
// --area codegen drained_entry_scope_end_capture_oob_10464`):
//   "0 passed, 2 failed" — both rows' programs die with
//   "==...==ERROR: AddressSanitizer: stack-buffer-overflow ... in main" (the
//   scope-end arm's field[1] GEP on the 8-byte capture holder; the shadow
//   map shows the holder's 8 bytes followed by the stack's redzone), so
//   `r.ran` is false and the exit code is not 0.
// Post-fix: each program prints `1000`, exit 0, no sanitizer report.
// ---------------------------------------------------------------------------

// The struct-key shape: the scope-end arm's field[1] GEP (the owned `V`)
// reads 8 bytes past the 8-byte capture-cell holder.
BEZEL_TEST(drained_entry_scope_end_capture_oob_10464,
           captured_struct_key_loop_var_scope_end_dispose_no_stack_overflow) {
    JitResult r = runAotCheckedLenient(structKeyProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "1000"));
}

// The plain-string-key shape: the same arm with the key-release step (Step 2)
// also in it, so the row covers the `K = string` drain path end to end.
BEZEL_TEST(drained_entry_scope_end_capture_oob_10464,
           captured_string_key_loop_var_scope_end_dispose_no_stack_overflow) {
    JitResult r = runAotCheckedLenient(stringKeyProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "1000"));
}
