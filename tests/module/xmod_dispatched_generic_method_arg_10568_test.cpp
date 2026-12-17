// fix #10568 (§14.1 "Generics" / §14.2 "Dispatched generic methods" /
// §2.8.3 rule 4 / §2.8.2 clause 2, v0.361, DEcline-with-reasons): a
// DISPATCHED generic method — one with its OWN type parameters, reached
// through an interface — was called through the interface's fixed-signature
// slot, which holds the defining module's PLACEHOLDER-compiled template, so
// the argument crossed the module boundary at the placeholder's
// representation and the result was the placeholder's.
//
// THE DEFECT (MEASURED on r30-c1 @ 4eebb03c2, real two-module builds —
// `bezelc -c lib.bzl` then `bezelc --import lib.o app.bzl`):
//
//   * `id.Map<string>("abc")` on `var id: IMap := new Ident()` COMPILED, LINKED
//     and RAN, and printed `2472896` — the string's POINTER bits read as an
//     int — where `abc` is correct. Silent wrong output, exit code 0.
//   * `id.Map<string>(s + "y")` printed a NEGATIVE int (the same pointer
//     bits, read as a signed value).
//   * `id.Map<string>("x" + s) + lm.Map<string>("y" + s)` aborted the compile
//     with the RAW verifier report "GEP base pointer is not a vector or a
//     vector of pointers / Load operand must be a pointer." and `bezelc:
//     codegen error: IR verification failed` — no source location.
//
// The IMPORTED STATIC generic method at a non-`int` type argument
// (`Util.Count<string>(...)`) is already refused by #1943's diagnostic
// ("calling imported generic method `Count` with a type argument whose
// representation is not the compiled `int` (i32) placeholder ... is not yet
// monomorphized across the module boundary"); the DISPATCHED form got
// neither that refusal nor correct code.
//
// THE FIX SHIPPED HERE IS A DECLINE, NOT THE FULL CAPABILITY (CLAUDE.md
// rule 4): the #1943 argument-width gate, applied to the interface (itable)
// half of the dispatch. The gate already runs on the CLASS-VIRTUAL half
// (#5009's arm) and on the DIRECT call; the itable half had none, and the
// dispatch arm's own `needsConcrete` rebuild retyped the CALL to the
// argument's own type, so the mismatch never reached a check.
//
// §14.1 makes the call an instantiation site at its explicit or inferred type
// arguments, and §2.8.2 clause 2 requires that an external instantiation
// "behaves identically to a same-module instantiation of the same generic at
// the same arguments"; an implementation unable to carry a body shape in its
// interface format must "reject the export, or the import, with a diagnostic
// naming the shape" and "must not alter the instantiation's semantics". A
// located reject is the sanctioned fallback, and it is strictly better than
// both measured outcomes (a pointer printed as an int, and a raw verifier
// abort). The full fix is importer-side generic-method monomorphization, the
// way `methodBodyText` already carries method bodies across the artifact
// boundary (#428 family).
//
// FAIL-WITHOUT / PASS-WITH: with src/ reverted, T1-T3 and T6 fail (T1 and T2
// compile clean and print the pointer; T3 likewise; T6 — the class type
// argument — compiles clean and returns a corrupted object) and T4-T5 pass
// (the accept controls). With the fix, T1-T3 and T6 fail at COMPILE time
// with a §-cited diagnostic naming the method / #1943, and T4-T5 still pass.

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
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

namespace fs = std::filesystem;

// Per-process unique working dir under the shared scratch base (NOT /tmp —
// that is a RAM tmpfs with a quota; #3002-class COVERAGE SHORT).
const std::filesystem::path& wtDir10568() {
    return wtScratchDir("wt-10568");
}

struct TempFile10568 {
    std::string path;
    explicit TempFile10568(std::string p) : path(std::move(p)) {}
    ~TempFile10568() { std::remove(path.c_str()); }
};

void writeSource10568(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

struct BuildResult10568 { bool depOk; bool success; std::string err; };

// Compile `libSrc` to an object, then compile `appSrc` against it capturing
// stderr. Pre-fix these programs COMPILED and ran (wrongly), so "the compile
// failed" is the thing to assert, not "the run was right".
BuildResult10568 compileImportCaptureErr10568(const std::string& libSrc,
                                               const std::string& appSrc,
                                               const std::string& tag) {
    auto dir = wtDir10568();
    std::string stem = "bz10568_" + tag + "_" + unique_stem("");
    TempFile10568 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile10568 aObj((dir / (stem + "_a.o")).string());
    writeSource10568(aSrc.path, libSrc);
    {
        bezel::Driver driver;
        if (!driver.compileObject(aSrc.path, aObj.path).success)
            return {false, false, ""};
    }
    if (!std::ifstream(aObj.path).good()) return {false, false, ""};

    TempFile10568 bSrc((dir / (stem + "_b.bzl")).string());
    TempFile10568 bExe((dir / (stem + "_b")).string());
    writeSource10568(bSrc.path, appSrc);

    std::string errPath = (dir / (stem + "_err.txt")).string();
    std::fflush(stderr);
    std::cerr.flush();
    int saved = ::dup(STDERR_FILENO);
    int fd = ::open(errPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    bool success = false;
    if (fd >= 0) ::dup2(fd, STDERR_FILENO);
    {
        bezel::Driver driver;
        std::vector<bezel::Dependency> deps;
        bezel::Dependency d;
        d.metadataPath = aObj.path;
        d.objectPath = aObj.path;
        deps.push_back(d);
        success = driver.compileFile(bSrc.path, bExe.path, deps).success;
    }
    std::fflush(stderr);
    std::cerr.flush();
    if (fd >= 0) { ::close(fd); ::dup2(saved, STDERR_FILENO); }
    ::close(saved);
    std::ifstream in(errPath);
    std::string err((std::istreambuf_iterator<char>(in)),
                    std::istreambuf_iterator<char>());
    std::remove(errPath.c_str());
    std::remove(bExe.path.c_str());
    return {true, success, err};
}

// Same-module compile + run, capturing stdout — for the ACCEPT controls.
std::pair<int, std::string> compileAndRun10568(const std::string& src,
                                               const std::string& tag) {
    auto dir = wtDir10568();
    std::string stem = "bz10568s_" + tag + "_" + unique_stem("");
    TempFile10568 aSrc((dir / (stem + ".bzl")).string());
    TempFile10568 aExe((dir / stem).string());
    writeSource10568(aSrc.path, src);
    {
        bezel::Driver driver;
        if (!driver.compileFile(aSrc.path, aExe.path, {}).success)
            return {-1, ""};
    }
    std::string cmd = aExe.path + " 2>/dev/null";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return {-1, ""};
    std::string out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), p)) out += buf;
    int status = pclose(p);
    int code = (status != -1 && WIFEXITED(status)) ? WEXITSTATUS(status) : -1;
    std::remove(aExe.path.c_str());
    return {code, out};
}

bool has10568(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

// Load-bearing fragments of the #1943 refusal. Asserted as fragments so
// re-wording the advice does not break the pin.
void expectRefusal10568(const std::string& err, const std::string& methodName) {
    BEZEL_EXPECT_TRUE(has10568(err, "imported generic method `" + methodName +
                                       "`"));
    BEZEL_EXPECT_TRUE(has10568(err, "not yet monomorphized"));
    BEZEL_EXPECT_TRUE(has10568(err, "#1943"));
    // NOT the raw verifier abort — that is one of the pre-fix outcomes.
    BEZEL_EXPECT_FALSE(has10568(err,
        "Call parameter type does not match function signature!"));
    BEZEL_EXPECT_FALSE(has10568(err, "IR verification failed"));
}

// The library: an interface with a DISPATCHED generic method (its own type
// parameter), and the class that implements it.
const char* kGenLib10568 =
    "module Lib10568; "
    "public interface IMap10568 "
    "  method Map10568<U>(x: U): U; "
    "end IMap10568; "
    "public class Ident10568: IMap10568 "
    "  public constructor() end constructor; "
    "  public method Map10568<U>(x: U): U "
    "    return x; "
    "  end Map10568; "
    "end Ident10568;";

}  // namespace

// ===========================================================================
// T1 — THE ISSUE'S OWN REPRO. A dispatched generic method called at
// `U = string` through an imported interface. Pre-fix: compiles, links, runs,
// and prints the string's POINTER bits as an int (`2472896`) where `abc` is
// correct. Now: refused at compile time with the #1943 diagnostic.
// §14.1 / §14.2 / §2.8.3 rule 4.
// ===========================================================================
BEZEL_TEST(xmod_dispatched_generic_method_arg_10568,
           dispatched_generic_method_string_type_arg_refused) {
    auto r = compileImportCaptureErr10568(
        kGenLib10568,
        "module App10568; import Lib10568; "
        "public class Prog10568 "
        "  public static method Main() "
        "    var id: IMap10568 := new Ident10568(); "
        "    var r := id.Map10568<string>(\"abc\"); "
        "    Console.WriteLine(r); "
        "  end Main; "
        "end Prog10568;",
        "t1");
    if (!r.depOk) return;
    BEZEL_EXPECT_FALSE(r.success);
    expectRefusal10568(r.err, "Map10568");
}

// ===========================================================================
// T2 — THE INFERRED-BINDING SPELLING. The same call with the type argument
// INFERRED (§14.5 phase 1 unifies the bare-`U` formal with the argument's
// static type, so `U = string` here). Pre-fix: the same silent wrong
// output. Now: the same refusal — the gate reads the ARGUMENT's
// representation, so the spelling does not matter.
// §14.1 / §14.5 / §2.8.2 clause 2.
// ===========================================================================
BEZEL_TEST(xmod_dispatched_generic_method_arg_10568,
           dispatched_generic_method_inferred_type_arg_refused) {
    auto r = compileImportCaptureErr10568(
        kGenLib10568,
        "module AppB10568; import Lib10568; "
        "public class ProgB10568 "
        "  public static method Main() "
        "    var id: IMap10568 := new Ident10568(); "
        "    var r := id.Map10568(\"abc\"); "
        "    Console.WriteLine(r); "
        "  end Main; "
        "end ProgB10568;",
        "t2");
    if (!r.depOk) return;
    BEZEL_EXPECT_FALSE(r.success);
    expectRefusal10568(r.err, "Map10568");
}

// ===========================================================================
// T3 — THE LOCAL-IMPLEMENTATION FACE. The same dispatched call, but the
// class that implements the imported interface is LOCAL to the importing
// module. Pre-fix: the same silent wrong output (the itable slot's ABI is
// fixed at the erasure whichever module the implementing class lives in).
// Now: the same refusal. §14.2 / §12.1 / §13.
// ===========================================================================
BEZEL_TEST(xmod_dispatched_generic_method_arg_10568,
           dispatched_generic_method_local_implementation_refused) {
    auto r = compileImportCaptureErr10568(
        "module LibC10568; "
        "public interface IMapC10568 "
        "  method MapC10568<U>(x: U): U; "
        "end IMapC10568;",
        "module AppC10568; import LibC10568; "
        "public class IdentC10568: IMapC10568 "
        "  public constructor() end constructor; "
        "  public method MapC10568<U>(x: U): U "
        "    return x; "
        "  end MapC10568; "
        "end IdentC10568; "
        "public class ProgC10568 "
        "  public static method Main() "
        "    var id: IMapC10568 := new IdentC10568(); "
        "    var r := id.MapC10568<string>(\"abc\"); "
        "    Console.WriteLine(r); "
        "  end Main; "
        "end ProgC10568;",
        "t3");
    if (!r.depOk) return;
    BEZEL_EXPECT_FALSE(r.success);
    expectRefusal10568(r.err, "MapC10568");
}

// ===========================================================================
// T4 — ACCEPT CONTROL (boundary). The same dispatched generic method at
// `U = int`: the `int` primitive IS the compiled placeholder, so the call is
// correct today and must keep compiling and running (§14.1 / §2.8.2 clause
// 2). Red under the plausible wrong fix "refuse every dispatched generic
// method across the module boundary" (which would refuse this one too).
// ===========================================================================
BEZEL_TEST(xmod_dispatched_generic_method_arg_10568,
           dispatched_generic_method_int_type_arg_still_works) {
    auto r = compileImportCaptureErr10568(
        kGenLib10568,
        "module AppD10568; import Lib10568; "
        "public class ProgD10568 "
        "  public static method Main() "
        "    var id: IMap10568 := new Ident10568(); "
        "    var r := id.Map10568<int>(5); "
        "    Console.WriteLine(r); "
        "  end Main; "
        "end ProgD10568;",
        "t4");
    if (!r.depOk) return;
    BEZEL_EXPECT_TRUE(r.success);
}

// ===========================================================================
// T5 — ACCEPT CONTROL (boundary). The SAME shape with NO module boundary:
// one module declares the interface, the implementing class and the call.
// The local path monomorphizes per instantiation (`emitVirtualGenericDispatch`,
// #580), so `abc` is printed — and §2.8.2 clause 2 demands the same answer
// for the eventual importer-side fix. Red under the plausible wrong fix
// "refuse the dispatch itself" (which would refuse the local, working case).
// §2.8.2 clause 2 / §14.1.
// ===========================================================================
BEZEL_TEST(xmod_dispatched_generic_method_arg_10568,
           local_dispatched_generic_method_still_correct) {
    auto [code, out] = compileAndRun10568(
        "module LibE10568; "
        "public interface IMapE10568 "
        "  method MapE10568<U>(x: U): U; "
        "end IMapE10568; "
        "public class IdentE10568: IMapE10568 "
        "  public constructor() end constructor; "
        "  public method MapE10568<U>(x: U): U "
        "    return x; "
        "  end MapE10568; "
        "end IdentE10568; "
        "public class ProgE10568 "
        "  public static method Main() "
        "    var id: IMapE10568 := new IdentE10568(); "
        "    var r := id.MapE10568<string>(\"abc\"); "
        "    Console.WriteLine(r); "
        "  end Main; "
        "end ProgE10568;",
        "t5");
    if (code == -1) return;
    BEZEL_EXPECT_EQ(code, 0);
    BEZEL_EXPECT_TRUE(out.find("abc") != std::string::npos);
}

// ===========================================================================
// T6 — A CLASS TYPE ARGUMENT. The same dispatched generic method at
// `U = Box`, a CLASS. MEASURED on the base: the call COMPILES, and the
// object that comes back is NOT the object that went in — the pointer
// crosses the placeholder's 32-bit word, so the result is a corrupted
// pointer (the base prints an EMPTY tag where "box" is correct). The
// refusal is therefore NOT an over-refusal: the shape is broken on the
// base. (The review's F-2 probe — a method that IGNORES its argument —
// prints the right answer on the base only because the corrupted value is
// never read; the handback carries that measurement.)
// §14.1 / §14.2 / §2.8.3 rule 4.
// ===========================================================================
BEZEL_TEST(xmod_dispatched_generic_method_arg_10568,
           dispatched_generic_method_class_type_arg_refused) {
    auto r = compileImportCaptureErr10568(
        "module LibF10568; "
        "public class Box10568 "
        "  protected _tag: string; "
        "  public constructor() _tag := \"box\"; end constructor; "
        "  public property Tag: string => _tag; "
        "end Box10568; "
        "public interface IMapF10568 "
        "  method MapF10568<U>(x: U): U; "
        "end IMapF10568; "
        "public class IdentF10568: IMapF10568 "
        "  public constructor() end constructor; "
        "  public method MapF10568<U>(x: U): U "
        "    return x; "
        "  end MapF10568; "
        "end IdentF10568;",
        "module AppF10568; import LibF10568; "
        "public class ProgF10568 "
        "  public static method Main() "
        "    var id: IMapF10568 := new IdentF10568(); "
        "    var r := id.MapF10568<Box10568>(new Box10568()); "
        "    Console.WriteLine(r.Tag); "
        "  end Main; "
        "end ProgF10568;",
        "t6");
    if (!r.depOk) return;
    BEZEL_EXPECT_FALSE(r.success);
    expectRefusal10568(r.err, "MapF10568");
}

}  // namespace bezel::module
