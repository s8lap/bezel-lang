// Codegen: checked disposal mode — the BLOCK of a CAUGHT EXCEPTION is
// released after its catch arm (issue #10003 / §28.2 / §31.1, v0.363).
//
// §28.2's compiler-inserted free list, verbatim: "Every class instance is
// reclaimed by compiler-inserted code at its holder's release point — ... and,
// where the runtime is the holder, its own release — a `Shared<T>` value at
// its last handle's disposal (§28.13), **a thrown exception after its catch
// arm (§31.1)**, a killed frame's owned state at the frame's teardown
// (§29.8, §30.1) — and nowhere else. The free there is logical disposal
// followed by reclamation: the idempotent `Dispose()`, a no-op where the flag
// is already set, **then the release of the block**."
//
// §31.1: the runtime owns a caught exception and "disposes the exception after
// the matching catch arm completes" — the arm's release point.
//
// THE DEFECT. In CHECKED-disposal mode the §28.2 quarantine (the LATITUDE the
// section grants, "defer reclaiming a disposed instance's memory (quarantine,
// delayed free) so that the flag remains readable after disposal") swallowed
// that release: the exception's block was quarantined instead of released, so
// EVERY catch arm leaked the exception it caught — 72 bytes for a built-in
// exception (one allocation), and the leak scaled with the number of arms.
//
// MEASURED on the base (r30-c1 @ e2842405b), the issue's own repro
// (`bezelc --sanitize=address --link=system --checked-disposal`):
//
//     NRE-B
//     Direct leak of 72 byte(s) in 1 object(s) allocated from:
//     SUMMARY: AddressSanitizer: 72 byte(s) leaked in 1 allocation(s).
//
// The same program in UNCHECKED mode leaks 0 bytes — the checked-mode
// quarantine is the whole difference.
//
// The issue's title calls the leak "its 64-byte closure cell". It is not:
// the leaked allocation is the EXCEPTION (72 bytes = the built-in exception
// header), allocated inside the lambda's frame because that is where the
// NullReferenceException is raised. The lambda's own cell is released. The
// same 72-byte leak reproduces with NO lambda at all (`try { Console.
// WriteLine(s!.Length); } catch NullReferenceException => ...`), so the
// closure cell is incidental — the row below keeps the issue's shape anyway,
// so the pinned program is the issue's.
//
// THE FIX. The exception's terminal release asks the §28.2/#4602 escape set
// (`bz_cd_may_free`) whether any borrow of the block left the frame that
// released it: no live location refers to it → the block is released, as
// §28.2's free list requires; a live location still refers to it → the
// quarantine stays and the block's disposed flag stays readable, so the
// §28.2/§31.4 backstop keeps raising DisposedAccessException.
//
// THE ORACLES. `runAotChecked(src, opts)` with `opts.checkedDisposal = true`
// is the checked-disposal build UNDER the generated-code AddressSanitizer /
// LeakSanitizer net — the one oracle that exercises the quarantine and the
// memory net in the same build. On the base it reports the leak (so the row
// is RED there); with the fix the program is leak-clean and its stdout is the
// oracle. `runAotCheckedDisposal` (checked mode, no sanitizer) and
// `runAot` (unchecked mode) are the two mode-twins of §28.2's "The two modes
// give identical observable behavior for every program that never uses a
// disposed instance".

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedDisposal;

namespace {

const char* kDidNotRun = "<did-not-run>";

// §28.2 checked disposal mode, plain build.
std::string outChecked(const std::string& src) {
    auto r = runAotCheckedDisposal(src);
    return r.ran ? r.stdoutText : std::string(kDidNotRun);
}

// The issue's own repro (issue #10003), verbatim, with the catch arm
// repeated 200 times so the leak is 200 allocations (14 400 bytes) rather
// than one — the house rule for a leak repro (a one-shot leak is a vacuous
// oracle). The catch arm's own print is the stdout oracle: it says the arm
// ran, so a program that ended some other way cannot pass the row.
const char* kIssueRepro = R"BZL(
module M;
class W<T>
  private _b: T;
  public constructor(x: T)
    var g := lambda() => Console.WriteLine(ReadB() is null);
    try
      g();
    catch NullReferenceException => Console.WriteLine("NRE-B");
    end;
    _b := x;
  end constructor;
  private method ReadB(): T => _b;
end W;
class C
  public static method Main(): int
    for var i in 1..200 do
      var w := new W<string>("hi");
      w.Dispose();
    end;
    return 0;
  end Main;
end C;
)BZL";

// A caught exception a LIVE LOCATION still refers to: the catch arm hands
// the exception to a method that stores it in a field, so the field outlives
// the arm. §28.2: "no runtime-managed value is reclaimed while a live
// location refers to it", and the member access on the disposed instance
// raises DisposedAccessException (§28.2 / §31.4) — which needs the block's
// disposed flag to stay readable, so the block must stay quarantined.
const char* kEscapedBorrow = R"BZL(
module M;
class Holder
  private _saved: Exception?;
  public constructor()
    _saved := null;
  end constructor;
  public method Save(e: Exception)
    _saved := e;
  end Save;
  public method Get(): string
    if _saved <> null then
      return _saved!.Message;
    end;
    return "none";
  end Get;
end Holder;
class C
  public static method Main(): int
    var h := new Holder();
    try
      var s: string? := null;
      Console.WriteLine(s!.Length);
    catch
      var e: Exception => do h.Save(e); end;
    end;
    Console.WriteLine("after-arm");
    try
      Console.WriteLine(h.Get());
    catch DisposedAccessException =>
      Console.WriteLine("disposed");
    end;
    return 0;
  end Main;
end C;
)BZL";

} // namespace


// ── §28.2 / §31.1: the caught exception's block is released ───────────────

BEZEL_TEST(codegen_checked_disposal_caught_exception_reclaim_10003,
           spec_28_2_caught_exception_block_released_after_catch_arm) {
    // The LEAK is this row's oracle: on the base, LeakSanitizer reports the
    // quarantined exception blocks and the harness turns that into ran=false
    // (the run did not complete cleanly), so the row is RED there.
    bezel::codegen::CodegenOptions opts;
    opts.checkedDisposal = true;
    JitResult r = runAotChecked(kIssueRepro, opts);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);

    std::string want;
    for (int i = 0; i < 200; ++i) want += "NRE-B\n";
    BEZEL_EXPECT_EQ(r.stdoutText, want);

    // The same program in checked mode WITHOUT the memory net: the mode twin
    // of the leg above. §28.2's "The two modes give identical observable
    // behavior for every program that never uses a disposed instance" does
    // NOT give an unchecked twin for THIS program, and the reason is not
    // disposal: the repro reads a field the constructor has not assigned yet,
    // and that read raises NullReferenceException only in the checked build
    // (measured: the unchecked build prints "True" 200 times and never
    // throws). So the unchecked leg is not a twin here; the matrix that
    // compares the base and the tip in BOTH modes is what pins the unchecked
    // mode's invariance.
    BEZEL_EXPECT_EQ(outChecked(kIssueRepro), want);
}


// ── §28.2 / §31.4: the block is KEPT while a live location refers to it ──
//
// THE SAFETY HALF OF THE FIX (the suite's ONE named boundary control, lane
// contract §7). The catch arm hands the exception to a method that stores it
// in a field, so a live location refers to the exception AFTER the arm. The
// arm's release must therefore keep the block, and the field's later read
// must raise DisposedAccessException (§28.2 / §31.4) instead of reading freed
// memory.
//
// RED ON THE BASE, for the same reason as the row above: the base quarantines
// the DisposedAccessException the member-entry guard raises inside the arm,
// so that block leaks too (72 bytes, allocated at the guard's raise site in
// `Holder.Get`). RED UNDER A PLAUSIBLE WRONG FIX as well: a fix that
// releases the caught exception's block UNCONDITIONALLY instead of asking the
// escape set would leave this row's field read a use-after-free, which the
// generated-code ASan net reports. A corpus case cannot express the ASan
// half (the corpus runner compiles without ASan), so the stdout-observable
// half is a corpus candidate and this row carries the ASan half.

BEZEL_TEST(codegen_checked_disposal_caught_exception_reclaim_10003,
           spec_28_2_caught_exception_block_kept_while_a_borrow_survives) {
    // The escape set says a borrow of this exception left the catch arm, so
    // the block stays quarantined: the field read raises
    // DisposedAccessException (§28.2 / §31.4) instead of reading freed
    // memory. Under the generated-code ASan net a use-after-free would be a
    // sanitizer report and this row would fail.
    bezel::codegen::CodegenOptions opts;
    opts.checkedDisposal = true;
    JitResult r = runAotChecked(kEscapedBorrow, opts);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("after-arm\ndisposed\n"));

    BEZEL_EXPECT_EQ(outChecked(kEscapedBorrow),
                    std::string("after-arm\ndisposed\n"));
}
