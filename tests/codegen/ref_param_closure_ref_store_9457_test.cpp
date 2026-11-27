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
//   3. (string-twin control moved to corpus-candidates: base-green, over the cap)
//   4. BOUNDARY CONTROL: the SUMMARISED callee (a body of nothing but
//      `x := p.G` stores) — GREEN on r30-c1 and with the fix; it pins that
//      the caller-side transfer still owns that shape (the callee-side store
//      stands down, so no reference is counted twice).
//
//   6, 12. fix-forward #9457 (second): the FORWARDED `ref` formal — see the
//      block above row 6's program.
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

// fix-forward #9457 (second) — the FORWARDED `ref` formal.
//
// THE DEFECT. The first fix-forward decided whether a callee's store
// discipline fires from the callee's OWN body (rules 1-4 of
// `closureRefParamStoreDisciplineFires`). A callee that does not store but
// FORWARDS its `ref` formal (`Fwd(ref x) ... G(ref x)`) hands the SAME slot to
// `G` — §22.3 (v0.360): "A `ref` argument naming a mutable local or writable
// field is a true alias: callee writes are visible through the caller's
// location immediately" — so the store that lands in the slot is `G`'s. When
// `G`'s discipline did not fire (a #9249-covered `x := src.F`, an interface
// or virtual method, an `out` formal, a function value), the caller's §22.3
// bracket ("for `ref`, the getter is called once to produce the callee's slot
// value ... on normal return the setter is called once with the slot's final
// value") still took a reference for `Fwd` and gave it back at the
// write-back: one release too many — "bezel: fatal: refcount over-release
// (closure)", or a heap-use-after-free through a property setter. §28.9
// (v0.360): function-typed values are runtime-managed, "the type's lifetime
// is managed by the runtime without user involvement", so each of these
// valid programs must simply run.
//
// THE FIX (fix-forward #9457, second). A formal fires only when every formal
// REACHABLE from it through such forwards fires too
// (`buildClosureRefParamForwardGraph`); a forward the graph cannot resolve
// does not fire. The library's metadata mask publishes the same answer.
//
// THE ROWS KEPT (RED on r30-c1, GREEN with this fix; rows 5 and 7-11 were
// base-green and moved to corpus-candidates, lane contract section 7):
//   6. a forward to a #9249-covered `Cov` through a PROPERTY slot (a
//      heap-use-after-free on the tip);
//  12. (named base-green control) the cross-module shape: the LIBRARY's `FwdCopy` forwards to its own
//      covered `Copy`, and the APP brackets `ref xs[0]` from the library's
//      recorded mask.

// The shared prelude of row 6: a holder class with a closure field.
#define K9457_HOLD                                                            \
    "module M;\n"                                                             \
    "import System;\n"                                                        \
    "public class Hold\n"                                                     \
    "  public F: () -> int;\n"                                                \
    "  public constructor(n: int) F := lambda() => n; end constructor;\n"     \
    "end Hold;\n"

const char* kFwdCoveredProperty = K9457_HOLD R"BZL(
public class Box
  private f: () -> int;
  public constructor() f := lambda() => 7; end constructor;
  public property P: () -> int
    get => f;
    set => f := value;
  end P;
end Box;
public class Program
  public static method Cov(ref x: () -> int, src: Hold) x := src.F; end Cov;
  public static method Fwd(ref x: () -> int, src: Hold) var t := 1; Cov(ref x, src); end Fwd;
  public static method PutL(ref x: () -> int, k: int) var t := k; x := lambda() => k + t; end PutL;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      var bx := new Box();
      Fwd(ref bx.P, b);
      PutL(ref bx.P, 3);
      sum := sum + bx.P() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// Row 12, the LIBRARY half: `FwdCopy` forwards its formal to the covered
// `Copy`, so the library's mask must say "does not fire" for `FwdCopy` too.
const char* kFwdLibSource = R"BZL(
module ChLib9457FF2;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Util
  public static method Copy(ref x: () -> int, src: Hold) x := src.F; end Copy;
  public static method FwdCopy(ref x: () -> int, src: Hold) var t := 1; Copy(ref x, src); end FwdCopy;
end Util;
)BZL";

// Row 12, the APP half: `ref xs[0]` is an INDEXER slot, bracketed from the
// library's recorded answer for `FwdCopy`.
const char* kFwdAppSource = R"BZL(
module ChApp9457FF2;
import System;
import ChLib9457FF2;
public class Program
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new ChLib9457FF2.Hold(2);
      var xs: Array<() -> int> := [lambda() => 5, lambda() => 6];
      ChLib9457FF2.Util.FwdCopy(ref xs[0], b);
      sum := sum + xs[0]() + xs[1]() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// ── Row 12's cross-module build (the two-step `-c` / `--import` compile) ────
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
    const std::filesystem::path& dir = wtScratchDir("wt-9457ff2");
    std::string libStem = unique_stem("bezel_9457ff2lib_");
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
    std::string appStem = unique_stem("bezel_9457ff2app_");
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

// BOUNDARY CONTROL: the summarised callee — the caller-side transfer (#9249)
// still owns that shape, so the callee-side store stands down and no
// reference is counted twice.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           summarised_callee_ref_slot_control_keeps_the_caller_transfer_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kSummarisedCallee), "800\n");
}

// fix-forward #9457 (second) — rows 6 and 12: a FORWARDED `ref` formal. On the
// first fix-forward each aborts with "refcount over-release (closure)" (row 6:
// a heap-use-after-free); with the fix each prints its sum, leak-free.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           forward_to_covered_callee_property_slot_no_use_after_free_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kFwdCoveredProperty), "1600\n");
}

// Row 12: the library's mask carries the forward graph's answer, so the
// importer's bracket for `FwdCopy` uses the base protocol.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           imported_forwarder_mask_matches_the_librarys_forward_graph_spec_22_3_28_9) {
    std::string detail;
    std::string out = runCrossModule(kFwdLibSource, kFwdAppSource,
                                     /*sanitize=*/true, &detail);
    BEZEL_EXPECT_EQ(out, "2000\n");
}
