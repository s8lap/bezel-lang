// Codegen — issue #9457: a callee that stores a BORROW of a source field
// into the CALLER's `ref` slot of function type left that slot naming a
// closure nobody owns — a heap-use-after-free.
//
// THE RULE.
//   §22.3 (v0.360), *`ref` local and field targets alias*:
//     "A `ref` argument naming a mutable local or writable field is a true
//     alias: callee writes are visible through the caller's location
//     immediately."
//   §28.3 (v0.360), *Function-typed holders*: a location reached through a
//     `ref` or `out` parameter is one of the holders of a function value.
//   §28.3.1 (v0.360) rule 5 *Atoms*:
//     "Reads of storage lend: a field, property, indexer, or slot read is a
//     borrow whose source is the storage's holder."
//   §28.9 (v0.360), *Runtime-managed types*: a function value is
//     runtime-managed, so every reference to one is given back exactly once.
//
// THE DEFECT. The callee's `x := src.F` through a function-typed `ref`
// parameter was a PLAIN store: it took NO reference of its own to the value
// it stored. The caller's slot therefore held a pointer it did not own, and
// the value's REAL owner — the source field's holder — freed the closure
// while the slot still named it. MEASURED on r30-c1 (074c06533) with the
// issue's literal program verbatim (`scripts/agent_check.sh --probe --asan`):
// a heap-use-after-free — the closure `Bump` allocated is freed by
// `bz_closure_release` (the source field's store releasing the value it
// displaces) while the caller's `ref` slot still names it, and `main` then
// reads the freed cell.
//
// THE FIX (callee side; LlvmBackend_Setup.cpp, `lowerClosureRefParamStore`).
// The closure twin of `lowerStringRefParamStore` (#2321), which the closure
// family was MISSING: a store through a function-typed `ref` parameter takes
// the aliased slot's OWN reference to the value it stores — load-old →
// retain-or-transfer-new → store-new → release-old — exactly as a direct
// `a.F := b.F` does (`lowerClosureFieldStore`) and as a local-slot
// reassignment does (`lowerClosureLocalReassign`). A +1 PRODUCER (a lambda,
// a method reference) is TRANSFERRED; a BORROW (a field read) is RETAINED,
// so the slot owns a reference of its own and the source's holder keeps its
// own.
//
// THE TWO DISCIPLINES NEVER BOTH FIRE. The caller-side transfer (#9249's
// `recordClosureFieldRefArg` / `finishClosureFieldRefArgs`) already gives a
// class-field slot its own reference — but only for a callee whose body is a
// run of `x := p.G` stores, and it runs AFTER the call, so it cannot save a
// borrow whose source the callee invalidates WHILE it runs (this issue's
// shape). The callee-side store therefore DECLINES for exactly the callees
// the caller-side transfer admits (`refClosureParamStoresOnlyArgFieldBorrows`
// — the transfer's own predicate), so one store is never counted twice.
//
// THE ROWS (oracle: `runAotChecked` — generated-code ASan + LSan on).
//   1. the issue's literal repro, verbatim: RED on r30-c1 (heap-use-after-
//      free, exit 1, no stdout); GREEN and leak-free with the fix.
//   2. the same store from a callee the caller-side transfer does NOT cover
//      (its body is not a run of `x := p.G` stores): RED on r30-c1 (the
//      over-release abort, exit 134); GREEN with the fix. This row is the
//      issue's shape minus the source replacement — the callee-side store is
//      what the whole fix is.
//   3. BOUNDARY CONTROL: the STRING twin of the same store (`ref s: string`,
//      #2321) — GREEN on r30-c1 and with the fix; it pins that the closure
//      family now behaves like the string family it was missing.
//   4. BOUNDARY CONTROL: the SUMMARISED callee (a body of nothing but
//      `x := p.G` stores) — GREEN on r30-c1 and with the fix; it pins that
//      the caller-side transfer still owns that shape (the callee-side store
//      stands down, so no reference is counted twice).
//
// The `out` spelling of the same store is NOT here: the `out` recipient's
// discharge (the caller's slot taking ownership of the value the callee
// stored) does not exist for function-typed values yet — that is #9111's
// family, and the `out` twin of this defect is filed with the campaign
// label.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <vector>

#include "codegen/LlvmBackend.hpp"
#include "driver/Driver.hpp"
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory
// error fired; a marker otherwise. The exit code is asserted too, because a
// program that aborted on the over-release guard — or died on the
// use-after-free — produces no stdout at all and would otherwise be
// indistinguishable from "printed the wrong value".
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

// The issue's repro, verbatim (issue #9457's own program).
const char* kIssueRepro = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static cnt: int;
  public static method Bump(h: Hold): bool
    cnt := cnt + 1;
    var n := cnt;
    h.F := lambda() => n + 100;
    return n mod 3 <> 0;
  end Bump;
  public static method Many(ref x: () -> int, src: Hold)
    while Bump(src) do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The SAME store, from a callee the caller-side transfer does not cover:
// its body reads the source field once into a local before the store, so it
// is not a run of `x := p.G` stores and the caller emits no transfer. The
// callee does NOT replace the source field — the borrow's owner is the
// source's holder, which releases the closure when the source object is
// disposed, while the caller's slot still names it.
const char* kNonReplacingCallee = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Put(ref x: () -> int, src: Hold)
    var t := src.F;
    x := src.F;
  end Put;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Put(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// BOUNDARY CONTROL: the STRING twin of the same store (#2321's
// `lowerStringRefParamStore`) — the closure family was MISSING its twin, so
// this row pins that the two now agree.
const char* kStringControl = R"BZL(
module M;
import System;
public class Program
  public static method Bump(ref s: string, t: string) s := s + t; end Bump;
  public static method Main(): int
    var n := 0;
    for var i in 0 ..< 200 do
      var s := "a";
      Bump(ref s, "b");
      n := n + s.Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL";

// BOUNDARY CONTROL: the SUMMARISED callee — the shape the CALLER-side
// transfer (#9249) owns. The callee-side store stands down for it, so the
// caller's slot still takes its reference exactly once (no leak, no
// over-release).
const char* kSummarisedCallee = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Copy(ref x: () -> int, src: Hold) x := src.F; end Copy;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Copy(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// fix-forward #9457 — the two REGRESSION rows the non-author review of
// 4f4a34741 measured.
//
// THE REGRESSION. The shipped commit decided the §22.3 copy-in / copy-out
// bracket's retain/release at the CALL SITE (from `currentCalleeSym_`) and
// the callee's own store discipline in the CALLEE BODY. The two are the same
// question asked twice, and they disagree exactly where the caller cannot see
// the real body:
//   * R1 — an IMPORTED callee: the caller treats the library's method as a
//     plain store, but the library (compiled by this same compiler) DOES take
//     the new reference and release the old one, so the callee releases the
//     element's borrow: "bezel: fatal: refcount over-release (closure)",
//     exit 134. Clean on the base.
//   * R2 — an INTERFACE-dispatched callee: the caller sees the bodiless
//     interface declaration, so it cannot know whether the implementation
//     takes the discipline; when the implementation is the shape the
//     caller-side transfer covers (`x := src.F`), the callee stands down and
//     the caller's write-back releases one reference too many. Clean on the
//     base.
//
// THE FIX (fix-forward #9457). ONE place decides the question —
// `closureRefParamStoreDisciplineFires` — and BOTH sides ask it: the callee
// asks it of the method that owns the formal, the caller asks it of the
// callee. An IMPORTED callee's answer is the LIBRARY's, and the library
// records it in its metadata (`refParamStoreMask`), which the importer
// reads. A callee the caller cannot resolve statically (a `virtual` /
// `override` / `abstract` method, an interface method, a method that
// implements an interface method) stands down on BOTH sides — the base
// (pre-#9457) behaviour, which is sound.
//
// THE ROWS.
//   5. R1 — the cross-module shape: a LIBRARY compiled by this compiler and
//      an APP that imports it, the app passing `ref xs[0]` (an indexer slot,
//      §22.3's bracket) to the library's method. RED on 4f4a34741 (the
//      over-release abort); GREEN with the fix, and leak-free.
//   6. R2 — the interface-dispatched shape, plain AOT (the over-release
//      abort is a runtime check, so it fires without ASan too).
//   7. R2 — the same shape under the ASan+LSan oracle.
//
// The R1 row needs the two-step compile (`-c` then `--import`), so it drives
// the driver directly (the `compileObject` / `compileFile` pair the shipping
// `bezelc` uses) rather than the single-source AOT helper.

// The LIBRARY half of R1: a class with a closure field and a static method
// that stores a BORROW of that field into its function-typed `ref` parameter.
// Its body is NOT a run of `x := p.G` stores (it reads the source field into
// a local first), so the callee-side discipline fires for it — and the
// library must say so in its metadata, because the importer cannot see this
// body.
const char* kR1LibSource = R"BZL(
module ChLib9457FF1;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Util
  public static method PutB(ref x: () -> int, src: Hold) var t := src.F; x := src.F; end PutB;
  public static method Copy(ref x: () -> int, src: Hold) x := src.F; end Copy;
end Util;
)BZL";

// The APP half of R1: `ref xs[0]` names an INDEXER slot, so §22.3's
// copy-in / copy-out bracket drives it — the exact surface the shipped
// commit's call-site flag decided, and the exact surface the review measured
// as REGRESSION R1.
const char* kR1AppSource = R"BZL(
module ChApp9457FF1;
import System;
import ChLib9457FF1;
public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new ChLib9457FF1.Hold(2);
      var xs: Array<() -> int> := [lambda() => 5, lambda() => 6];
      ChLib9457FF1.Util.PutB(ref xs[0], b);
      ChLib9457FF1.Util.Copy(ref xs[1], b);
      sum := sum + xs[0]() + xs[1]();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// R2 — the INTERFACE-dispatched shape. Two implementations of one interface
// method: the first is the shape the caller-side transfer of #9249 covers
// (`x := src.F` — the callee stands down), the second is not (the callee
// takes the discipline). The caller dispatches through the interface, so it
// sees the BODILESS interface declaration and cannot know which
// implementation will run — the exact disagreement the review measured as
// REGRESSION R2.
const char* kInterfaceDispatch = R"BZL(
module M9457FF1;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public interface IPut
  method Put(ref x: () -> int, src: Hold);
end IPut;
public class Covered : IPut
  public method Put(ref x: () -> int, src: Hold) x := src.F; end Put;
end Covered;
public class Uncovered : IPut
  public method Put(ref x: () -> int, src: Hold) var t := src.F; x := src.F; end Put;
end Uncovered;
public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      var xs: Array<() -> int> := [lambda() => 5, lambda() => 6];
      var o1: IPut := new Covered();
      var o2: IPut := new Uncovered();
      o1.Put(ref xs[0], b);
      o2.Put(ref xs[1], b);
      sum := sum + xs[0]() + xs[1]();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// ── R1's cross-module build (the two-step `-c` / `--import` compile) ────────
//
// The library object MUST outlive the app build (a removed .o shows up as
// "bezelc: error: cannot load module metadata from ..."), so the handles are
// shared_ptrs whose destructors remove the files at scope end.
struct TempFile {
    std::string path;
    explicit TempFile(const std::string& p) : path(p) {}
    ~TempFile() { std::remove(path.c_str()); }
};

void writeSource(const std::string& path, const std::string& src) {
    std::ofstream(path) << src;
}

// Compile the LIBRARY half (`-c`) and the APP half (`--import`), then run the
// app. Returns the app's stdout; `out` is "<build failed>" when either
// compile step failed.
std::string runCrossModule(const std::string& libSrc, const std::string& appSrc,
                           bool sanitize, std::string* detail) {
    const std::filesystem::path& dir = wtScratchDir("wt-9457ff1");
    std::string libStem = unique_stem("bezel_9457ff1lib_");
    auto libSrcFile =
        std::make_shared<TempFile>((dir / (libStem + "_lib.bzl")).string());
    auto libObj =
        std::make_shared<TempFile>((dir / (libStem + "_lib.o")).string());
    writeSource(libSrcFile->path, libSrc);
    {
        bezel::Driver driver;
        bezel::CompileResult r = driver.compileObject(libSrcFile->path,
                                                      libObj->path);
        if (!r.success) {
            if (detail) *detail = "library compile failed";
            return "<library-compile-failed>";
        }
    }
    std::string appStem = unique_stem("bezel_9457ff1app_");
    auto appSrcFile =
        std::make_shared<TempFile>((dir / (appStem + "_app.bzl")).string());
    auto appExe = std::make_shared<TempFile>((dir / appStem).string());
    writeSource(appSrcFile->path, appSrc);
    {
        bezel::Driver driver;
        std::vector<bezel::Dependency> deps;
        bezel::Dependency d;
        d.metadataPath = libObj->path;
        d.objectPath = libObj->path;
        deps.push_back(d);
        bezel::codegen::CodegenOptions opts;
        opts.sanitizeAddress = sanitize;
        bezel::CompileResult rb =
            driver.compileFile(appSrcFile->path, appExe->path, deps, opts);
        if (!rb.success) {
            if (detail) *detail = "app compile failed";
            return "<app-compile-failed>";
        }
    }
    // Run the app and capture its stdout.
    std::string out;
    FILE* p = popen((appExe->path + " 2>&1").c_str(), "r");
    if (!p) return "<no-run>";
    char buf[256];
    while (std::size_t n = std::fread(buf, 1, sizeof(buf), p))
        out.append(buf, n);
    int status = pclose(p);
    int code = (status != -1 && WIFEXITED(status)) ? WEXITSTATUS(status) : -1;
    if (code != 0) {
        if (detail) *detail = "exit " + std::to_string(code);
        return "<exit " + std::to_string(code) + ">";
    }
    return out;
}

}  // namespace

// Issue #9457's own program. On r30-c1 it dies with a heap-use-after-free
// (the closure `Bump` allocated is freed by the source field's store while
// the caller's `ref` slot still names it) and prints nothing. With the fix
// the slot owns a reference of its own, the program prints its sum and is
// leak-free (each closure is released exactly once, §28.9).
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           issue_repro_ref_slot_store_keeps_the_borrow_alive_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kIssueRepro), "160400\n");
}

// The same store from a callee the caller-side transfer does not cover: the
// caller's slot takes its own reference to the stored borrow, so the source
// holder's release cannot free the closure the slot still names.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           non_replacing_callee_function_typed_ref_slot_store_closure_release_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kNonReplacingCallee), "800\n");
}

// BOUNDARY CONTROL: the string twin of the same store (#2321) — unchanged.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           string_typed_ref_slot_control_stays_leak_free_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kStringControl), "400\n");
}

// BOUNDARY CONTROL: the summarised callee — the caller-side transfer (#9249)
// still owns that shape, so the callee-side store stands down and no
// reference is counted twice.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           summarised_callee_ref_slot_control_keeps_the_caller_transfer_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kSummarisedCallee), "800\n");
}

// fix-forward #9457 — REGRESSION R1 (the IMPORTED callee). The library half
// is compiled by THIS compiler (so its callee takes the store discipline)
// and the app half imports it (so the app cannot see the library's body and
// must mirror the library's RECORDED choice). On 4f4a34741 the app's
// bracket used the base protocol while the library's callee took the
// discipline: the callee released the element's borrow — "bezel: fatal:
// refcount over-release (closure)", exit 134. Clean on the base; clean with
// the fix (and leak-free under ASan+LSan).
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           imported_callee_ref_slot_store_discipline_mirrors_the_librarys_choice_spec_22_3_28_9) {
    std::string detail;
    std::string out = runCrossModule(kR1LibSource, kR1AppSource,
                                     /*sanitize=*/true, &detail);
    BEZEL_EXPECT_EQ(out, "800\n");
}

// fix-forward #9457 — REGRESSION R2 (the INTERFACE-dispatched callee), plain
// AOT. The over-release abort is a RUNTIME check (§28.9), so it fires with
// or without ASan; this row pins the plain-AOT leg.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           interface_dispatched_ref_slot_store_stands_down_on_both_sides_plain_aot_spec_22_3_28_9) {
    auto r = runAot(kInterfaceDispatch);
    if (!r.ran) {
        BEZEL_EXPECT_EQ(std::string("<did-not-run>"), std::string("<ran>"));
        return;
    }
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "800\n");
}

// fix-forward #9457 — REGRESSION R2 under the ASan+LSan oracle.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           interface_dispatched_ref_slot_store_stands_down_on_both_sides_asan_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kInterfaceDispatch), "800\n");
}
