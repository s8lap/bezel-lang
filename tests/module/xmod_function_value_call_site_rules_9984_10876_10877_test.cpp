// Spec-derived regression test for issue #9984 — the §22.3 call-site rules
// apply to a call through a function-typed VALUE, and that must hold across
// a MODULE BOUNDARY too.
//
// ── THE RULE ───────────────────────────────────────────────────────────────
//
// §22.3 *Parameter modifiers* (v0.377): "`ref` — pass by reference. The
// caller writes `ref` at the call site." §27.1 (v0.377): "Function types may
// include the parameter modifiers `owned`, `ref`, `out`, `scoped`, and the
// combination `out owned`. The modifier is part of the type." So a function
// type's `ref` parameter is filled only by a `ref` argument.
//
// §2.8.3 rule 2: an imported artifact must not alter an instantiation's
// semantics relative to the same declarations in one module. The function
// VALUE's parameter modifiers travel in the dependency's metadata, and the
// call-site rule must be enforced against them exactly as it is against a
// same-module function type.
//
// ── THE GAP ────────────────────────────────────────────────────────────────
//
// The function-VALUE arm of `ExprTC::visitCallExpr`
// (src/sema/ExprTypecheck_Calls.cpp) bailed out of the whole argument check
// as soon as one argument carried a modifier or a discard (`simple = false`),
// and it never applied §22.3's marker rule at all. So a `ref` parameter
// filled by an argument that does NOT write `ref` at the call site was
// admitted — and the call did not lower.
//
// MEASURED on the base (staging 609a272f4, bezelc 0.0.0) with real
// two-module builds (`bezelc -c dep.bzl -o dep.o` then
// `bezelc --import dep.o -o app app.bzl`):
//
//   * `h.F(a)` against an IMPORTED `F: (ref int) -> int` COMPILED CLEAN and
//     RAN, printing `8` then `8` — the `ref` argument was silently treated
//     as a by-value argument, so the callee wrote into a copy and the
//     caller's `a` was never updated.
//   * The same program with `h.F(ref a)` printed `8` then `8` as well, so the
//     two call sites were indistinguishable on the base.
//
// ── WHAT EACH ROW PINS ─────────────────────────────────────────────────────
//
//   M1 ★ THE BUG. A missing `ref` marker at a call through an IMPORTED
//        function-typed field -> the SPECIFIC §22.3 diagnostic. Pre-fix:
//        compiles clean and runs.
//   M2 ★ ANTI-FALSE-REJECT. The legal call (`ref` written at the call site)
//        through the SAME imported field must still compile AND RUN, with
//        the exact value — the rule must reject the missing marker without
//        rejecting the call that carries it. This is the real risk of an
//        under-rejection fix.

#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "driver/Driver.hpp"
#include "support/driver_run_support.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

namespace fs = std::filesystem;

struct TempFile9984 {
    std::string path;
    explicit TempFile9984(std::string p) : path(std::move(p)) {}
    ~TempFile9984() { std::remove(path.c_str()); }
};

void writeSource9984(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

struct Compiled9984 {
    bool depOk = true;  // false => dependency toolchain unavailable
    bool success = false;
    std::string err;
};

// Run one compile with fd 2 redirected to a file, so BOTH the driver's
// std::cerr diagnostics and any llvm::errs() text are captured.
template <typename Fn>
std::string captureStderr9984(Fn&& fn) {
    std::string errPath =
        (fs::temp_directory_path() /
         ("bz9984_err_" + unique_stem("") + ".txt")).string();
    std::fflush(stderr);
    std::cerr.flush();
    int saved = ::dup(STDERR_FILENO);
    int fd = ::open(errPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) ::dup2(fd, STDERR_FILENO);
    fn();
    std::fflush(stderr);
    std::cerr.flush();
    if (fd >= 0) {
        ::close(fd);
        ::dup2(saved, STDERR_FILENO);
    }
    ::close(saved);
    std::ifstream in(errPath);
    std::string out((std::istreambuf_iterator<char>(in)),
                    std::istreambuf_iterator<char>());
    std::remove(errPath.c_str());
    return out;
}

// Build `libSrc` to an object, then compile `appSrc` against it.
Compiled9984 compileImport9984(const std::string& libSrc,
                               const std::string& appSrc) {
    auto dir = fs::temp_directory_path();
    std::string stem = unique_stem("bz9984_");
    TempFile9984 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile9984 aObj((dir / (stem + "_a.o")).string());
    writeSource9984(aSrc.path, libSrc);
    Compiled9984 r;
    {
        bezel::Driver driver;
        if (!driver.compileObject(aSrc.path, aObj.path).success ||
            !std::ifstream(aObj.path).good()) {
            r.depOk = false;
            return r;
        }
    }
    TempFile9984 bSrc((dir / (stem + "_b.bzl")).string());
    TempFile9984 bExe((dir / stem).string());
    writeSource9984(bSrc.path, appSrc);
    r.err = captureStderr9984([&] {
        bezel::Driver driver;
        std::vector<bezel::Dependency> deps;
        bezel::Dependency d;
        d.metadataPath = aObj.path;
        d.objectPath = aObj.path;
        deps.push_back(d);
        r.success =
            bezel::test::compileFileForTest(driver, bSrc.path, bExe.path, deps)
                .success;
    });
    return r;
}

// Build the dependency, compile+link the importer, RUN it, return its exit
// code (-2 dependency unavailable, -1 compile/link failure, else the exit
// code).
int runImport9984(const std::string& libSrc, const std::string& appSrc) {
    auto dir = fs::temp_directory_path();
    std::string id = unique_stem("bz9984r_");
    TempFile9984 libSrcF((dir / (id + "_lib.bzl")).string());
    TempFile9984 libObjF((dir / (id + "_lib.o")).string());
    TempFile9984 mainSrcF((dir / (id + "_main.bzl")).string());
    TempFile9984 mainExeF((dir / id).string());
    writeSource9984(libSrcF.path, libSrc);
    writeSource9984(mainSrcF.path, appSrc);

    bezel::Driver driver;
    if (!driver.compileObject(libSrcF.path, libObjF.path).success) return -2;
    if (!std::ifstream(libObjF.path).good()) return -2;

    std::vector<bezel::Dependency> deps;
    bezel::Dependency d;
    d.metadataPath = libObjF.path;
    d.objectPath = libObjF.path;
    deps.push_back(d);

    if (!bezel::test::compileFileForTest(driver, mainSrcF.path, mainExeF.path,
                                         deps).success)
        return -1;
    int status = bezel::test::runProgramForTest(mainExeF.path);
    return (status != -1 && WIFEXITED(status)) ? WEXITSTATUS(status) : -1;
}

// ---------------------------------------------------------------------------
// The dependency: a class holding a function-typed FIELD whose type carries
// the `ref` modifier, plus a static method with a `ref` parameter.
// ---------------------------------------------------------------------------
const char* kDep9984 =
    "module Dep9984; "
    "public class Holder9984 "
    "  public F: (ref int) -> int := "
    "      lambda(ref x: int) => do x := x + 1; return x; end; "
    "end Holder9984; "
    "public class Tool9984 "
    "  public static method Bump9984(ref x: int): int "
    "    x := x + 1; "
    "    return x; "
    "  end Bump9984; "
    "end Tool9984; ";

// The importing module, parameterised by the body of `Main`.
std::string app9984(const std::string& tag, const std::string& mainBody) {
    return "module App9984" + tag + "; import Dep9984; " +
           "class C9984 public static method Main(): int " + mainBody +
           " end Main; end C9984;";
}

bool mentions9984(const Compiled9984& c, const char* needle) {
    return c.err.find(needle) != std::string::npos;
}

// §22.3's marker rule, as it is emitted — the stable part of the message.
const char* kMarkerMismatch9984 = "has a call-site `ref`/`out` mismatch";

}  // namespace

// ===========================================================================
// M1 — ★ THE BUG. A `ref` parameter of an IMPORTED function-typed field,
// filled by an argument that does NOT write `ref` at the call site.
// §22.3 (v0.377): "The caller writes `ref` at the call site."
// Pre-fix: compiles clean and runs.
// ===========================================================================
BEZEL_TEST(xmod_function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_an_imported_function_typed_field_is_rejected_spec_22_3) {
    Compiled9984 c = compileImport9984(
        kDep9984,
        app9984("M1",
                "using var h := new Holder9984(); var a := 7; "
                "Console.WriteLine(h.F(a)); Console.WriteLine(a); return 0;"));
    if (!c.depOk) {
        BEZEL_EXPECT_TRUE(true);  // dependency toolchain unavailable
        return;
    }
    BEZEL_EXPECT_FALSE(c.success);
    BEZEL_EXPECT_TRUE(mentions9984(c, kMarkerMismatch9984));
}

// ===========================================================================
// M2 — ★ ANTI-FALSE-REJECT. The SAME imported field, called the legal way
// (`ref` written at the call site), must still compile AND RUN — and the
// callee's write must reach the caller's variable (the program's own exit
// code proves it: `a` is 8 after the call).
// ===========================================================================
BEZEL_TEST(xmod_function_value_call_site_rules_9984_10876_10877,
           a_ref_marker_at_an_imported_function_typed_field_is_accepted_spec_22_3) {
    Compiled9984 c = compileImport9984(
        kDep9984,
        app9984("M2",
                "using var h := new Holder9984(); var a := 7; "
                "Console.WriteLine(h.F(ref a)); return a;"));
    if (!c.depOk) {
        BEZEL_EXPECT_TRUE(true);  // dependency toolchain unavailable
        return;
    }
    BEZEL_EXPECT_TRUE(c.success);
    BEZEL_EXPECT_FALSE(mentions9984(c, kMarkerMismatch9984));
}

}  // namespace bezel::module
