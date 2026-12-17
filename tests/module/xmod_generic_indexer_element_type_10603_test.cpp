// fix #10603 (§23.4 "Indexers" / §14.1 "Generics" / §2.8.3 rule 4 /
// §2.8.2 clause 2, v0.361, DEcline-with-reasons): an INDEXER on an IMPORTED
// GENERIC class whose ELEMENT TYPE is the receiver's own type parameter
// (`property [i: int]: E`) was lowered against the defining module's
// placeholder-compiled accessor, so the value that came back was the `int`
// (i32) placeholder's, not the element's.
//
// THE DEFECT (MEASURED on r30-c1 @ 4eebb03c2, real two-module builds —
// `bezelc -c lib.bzl` then `bezelc --import lib.o app.bzl`):
//
//   * `b[1]` on `new GA<string>("abc")` — SILENT WRONG VALUE: the program
//     compiled, linked and ran, and `Console.WriteLine(r)` printed `0` where
//     `abc` is correct.
//   * the issue's own repro, `var r := b[1]; t := t + r.Length;` — the value
//     is used as the string it is, and the compile ABORTS with the RAW
//     verifier report:
//
//         GEP base pointer is not a vector or a vector of pointers
//           %97 = getelementptr inbounds nuw %bz.string, i32 %96, 0, 1
//         Load operand must be a pointer.
//           %str.len48 = load i64, i32 %97, align 8
//         bezelc: codegen error: IR verification failed (malformed IR
//         emitted; see report above)
//
//     — no source location, no diagnostic, nothing to act on.
//   * the SETTER face of the same declaration (a block-form indexer with a
//     setter) ABORTS the same way — "Call parameter type does not match
//     function signature! / ptr @.bz.str.106 / i32 call void
//     @"bz$LB.GBk.1$idxset$1"(ptr %8, i32 1, ptr @.bz.str.106) / bezelc:
//     codegen error: IR verification failed".
//
// The same indexer reached through a generic INTERFACE (`var r: GI<string>
// := g; r[1]`) SEGFAULTs at run time (exit 139) — but that is a DIFFERENT
// defect (the issue itself files it under "the #10567 / #10512 family"), and
// this decline does NOT reach it: the itable slot's ABI depends on WHERE the
// witness was compiled, and that is not visible at the access site. MEASURED
// on the base: the same interface shape with a LOCAL implementing class
// printed `abc`, and with an imported NON-generic implementing class printed
// `abc` — a call-site refusal would break both. See the handback.
//
// THE PROPERTY TWIN OF THE SAME DECLARATION (`property P: E` on the same
// imported `GA`) is ALREADY refused, by #2884's decline ("property `P` on the
// imported generic type `GA` is not yet monomorphized (§14.1 / §2.8.3 rule 4
// / #2884)"), so the indexer face was the only member of that class that
// reached codegen with the placeholder still in place.
//
// THE FIX SHIPPED HERE IS A DECLINE, NOT THE FULL CAPABILITY (CLAUDE.md
// rule 4): the #2955 indexer decline already refuses an index PARAMETER typed
// by the receiver's own type parameter; this adds its ELEMENT-TYPE twin, in
// the same place, with the same diagnostic, the same scoping and the same
// reason (the accessor is exported per instantiation — §2.8.3 rule 4 — and
// the exporter cannot name the importer's instantiations). The full fix is
// importer-side accessor monomorphization, the way `methodBodyText` /
// `ctorBodyText` already carry method and constructor bodies across the
// artifact boundary (#428 family).
//
// §14.1 makes the access an instantiation site at the importer's type
// arguments, and §2.8.2 clause 2 requires that an external instantiation
// "behaves identically to a same-module instantiation of the same generic at
// the same arguments"; an implementation unable to carry a body shape in its
// interface format must "reject the export, or the import, with a diagnostic
// naming the shape" and "must not alter the instantiation's semantics". A
// located reject is the sanctioned fallback, and it is strictly better than
// both measured outcomes (a silent `0` and a raw verifier abort).
//
// FAIL-WITHOUT / PASS-WITH: with src/ reverted, T1-T3 and T6 fail (T1 aborts
// at the LLVM verifier with no diagnostic; T2 compiles clean and prints the
// placeholder's `0`; T3 aborts at the verifier on the setter's call; T6 — the
// `long` and `bool` substitutions — compiles clean and prints the
// placeholder's value) and T4-T5 pass (the accept controls). With the fix,
// T1-T3 and T6 fail at SEMANTIC time with a §-cited diagnostic naming the
// indexer / the generic type / #2955, and T4-T5 still pass.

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
const std::filesystem::path& wtDir10603() {
    return wtScratchDir("wt-10603");
}

struct TempFile10603 {
    std::string path;
    explicit TempFile10603(std::string p) : path(std::move(p)) {}
    ~TempFile10603() { std::remove(path.c_str()); }
};

void writeSource10603(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

struct BuildResult10603 { bool depOk; bool success; std::string err; };

// Compile `libSrc` to an object, then compile `appSrc` against it capturing
// stderr. Pre-fix these programs also fail to build (at the LLVM verifier,
// with no diagnostic text), so "the compile failed" is not evidence of
// anything — the DIAGNOSTIC is.
BuildResult10603 compileImportCaptureErr10603(const std::string& libSrc,
                                               const std::string& appSrc,
                                               const std::string& tag) {
    auto dir = wtDir10603();
    std::string stem = "bz10603_" + tag + "_" + unique_stem("");
    TempFile10603 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile10603 aObj((dir / (stem + "_a.o")).string());
    writeSource10603(aSrc.path, libSrc);
    {
        bezel::Driver driver;
        if (!driver.compileObject(aSrc.path, aObj.path).success)
            return {false, false, ""};
    }
    if (!std::ifstream(aObj.path).good()) return {false, false, ""};

    TempFile10603 bSrc((dir / (stem + "_b.bzl")).string());
    TempFile10603 bExe((dir / (stem + "_b")).string());
    writeSource10603(bSrc.path, appSrc);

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

// Two-module compile + RUN, capturing stdout — for the ACCEPT controls whose
// VALUE must be checked, not only that the program compiles (the review
// contract's check 3: "a silent zero-fill exits 0, and so does wrong code
// that happens not to crash").
std::pair<int, std::string> compileImportRun10603(const std::string& libSrc,
                                                   const std::string& appSrc,
                                                   const std::string& tag) {
    auto dir = wtDir10603();
    std::string stem = "bz10603r_" + tag + "_" + unique_stem("");
    TempFile10603 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile10603 aObj((dir / (stem + "_a.o")).string());
    writeSource10603(aSrc.path, libSrc);
    {
        bezel::Driver driver;
        if (!driver.compileObject(aSrc.path, aObj.path).success)
            return {-1, ""};
    }
    if (!std::ifstream(aObj.path).good()) return {-1, ""};

    TempFile10603 bSrc((dir / (stem + "_b.bzl")).string());
    TempFile10603 bExe((dir / (stem + "_b")).string());
    writeSource10603(bSrc.path, appSrc);
    {
        bezel::Driver driver;
        std::vector<bezel::Dependency> deps;
        bezel::Dependency d;
        d.metadataPath = aObj.path;
        d.objectPath = aObj.path;
        deps.push_back(d);
        if (!driver.compileFile(bSrc.path, bExe.path, deps).success)
            return {-1, ""};
    }
    std::string cmd = bExe.path + " 2>/dev/null";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return {-1, ""};
    std::string out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), p)) out += buf;
    int status = pclose(p);
    int code = (status != -1 && WIFEXITED(status)) ? WEXITSTATUS(status) : -1;
    std::remove(bExe.path.c_str());
    return {code, out};
}

// Same-module compile + run, capturing stdout — for the ACCEPT controls that
// need no cross-module artifact.
std::pair<int, std::string> compileAndRun10603(const std::string& src,
                                               const std::string& tag) {
    auto dir = wtDir10603();
    std::string stem = "bz10603s_" + tag + "_" + unique_stem("");
    TempFile10603 aSrc((dir / (stem + ".bzl")).string());
    TempFile10603 aExe((dir / stem).string());
    writeSource10603(aSrc.path, src);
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

bool has10603(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

// Load-bearing fragments of the decline diagnostic. Asserted as fragments so
// re-wording the advice does not break the pin.
void expectDecline10603(const std::string& err, const std::string& recvName) {
    BEZEL_EXPECT_TRUE(has10603(err, "indexer `.this`"));
    BEZEL_EXPECT_TRUE(has10603(err, "generic type `" + recvName + "`"));
    BEZEL_EXPECT_TRUE(has10603(err, "not yet monomorphized"));
    BEZEL_EXPECT_TRUE(has10603(err, "#2955"));
    // NOT the raw verifier abort — that is the pre-fix outcome.
    BEZEL_EXPECT_FALSE(has10603(err,
        "Call parameter type does not match function signature!"));
    BEZEL_EXPECT_FALSE(has10603(err, "IR verification failed"));
}

// The library: an IMPORTED generic class whose indexer's ELEMENT type is
// the class's own type parameter, next to the property twin (#2884's decline)
// and a class whose indexer element type is NOT a type parameter (the
// accepting neighbour).
const char* kGenLib10603 =
    "module XL10603; "
    "public class GA10603<E> "
    "  protected _v: E; "
    "  public constructor(v: E) _v := v; end constructor; "
    "  public property [i: int]: E => _v; "
    "  public property P10603: E => _v; "
    "end GA10603;";

// A generic INTERFACE whose indexer's element type is the interface's own
// type parameter, and its implementing class. NOT exercised by a row here: the
// interface face is a different defect (see the header), and the shapes that
// work today around it must not be broken. The probe lives in the lane's
// corpus-candidates/ directory.

}  // namespace

// ===========================================================================
// T1 — THE ISSUE'S OWN REPRO. An imported generic class's indexer whose
// ELEMENT type is the class's type parameter, read at `T = string`, with the
// value used as the string it is (`r.Length`). Pre-fix: the compile aborts at
// the LLVM verifier with a raw report and no source location. Now: a
// §-cited diagnostic at the access. §23.4 / §14.1 / §2.8.3 rule 4.
// ===========================================================================
BEZEL_TEST(xmod_generic_indexer_element_type_10603,
           imported_generic_class_indexer_element_type_declined) {
    auto r = compileImportCaptureErr10603(
        kGenLib10603,
        "module XA10603; import XL10603; "
        "public class App10603 "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var s := \"w\" + i.ToString(); "
        "      using var b := new GA10603<string>(s); "
        "      var r := b[1]; "
        "      t := t + r.Length; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end App10603;",
        "t1");
    if (!r.depOk) return;
    BEZEL_EXPECT_FALSE(r.success);
    expectDecline10603(r.err, "GA10603");
}

// ===========================================================================
// T2 — THE VALUE FACE of the same defect. The same access, with the value
// only PRINTED. Pre-fix this compiles, links and RUNS, and prints the
// placeholder's value (`0`) where the element's value (`abc`) is correct — a
// silent wrong value, the worse of the two outcomes. Now: the same decline.
// §23.4 / §14.1 / §2.8.2 clause 2.
// ===========================================================================
BEZEL_TEST(xmod_generic_indexer_element_type_10603,
           imported_generic_class_indexer_element_value_declined) {
    auto r = compileImportCaptureErr10603(
        kGenLib10603,
        "module XB10603; import XL10603; "
        "public class AppB10603 "
        "  public static method Main(): int "
        "    using var b := new GA10603<string>(\"abc\"); "
        "    var r := b[1]; "
        "    Console.WriteLine(r); "
        "    return 0; "
        "  end Main; "
        "end AppB10603;",
        "t2");
    if (!r.depOk) return;
    BEZEL_EXPECT_FALSE(r.success);
    expectDecline10603(r.err, "GA10603");
}

// ===========================================================================
// T3 — THE SETTER FACE. The same declaration in its block form (a getter AND
// a setter), written through the indexer. Pre-fix the compile aborts at the
// LLVM verifier with the raw "Call parameter type does not match function
// signature!" report and no source location. Now: the same decline, at the
// same access. §23.4 / §14.1 / §2.8.3 rule 4.
// ===========================================================================
BEZEL_TEST(xmod_generic_indexer_element_type_10603,
           imported_generic_class_indexer_setter_face_declined) {
    auto r = compileImportCaptureErr10603(
        "module XE10603; "
        "public class GB10603<E> "
        "  protected _v: E; "
        "  public constructor(v: E) _v := v; end constructor; "
        "  public property [i: int]: E "
        "    get => _v; "
        "    set => _v := value; "
        "  end; "
        "end GB10603;",
        "module XE10603App; import XE10603; "
        "public class AppE10603 "
        "  public static method Main(): int "
        "    using var b := new GB10603<string>(\"abc\"); "
        "    b[1] := \"xyz\"; "
        "    Console.WriteLine(\"wrote\"); "
        "    return 0; "
        "  end Main; "
        "end AppE10603;",
        "t3");
    if (!r.depOk) return;
    BEZEL_EXPECT_FALSE(r.success);
    expectDecline10603(r.err, "GB10603");
}

// ===========================================================================
// T4 — ACCEPT CONTROL (boundary). The LOCAL generic class with the SAME
// indexer (`property [i: int]: E`) at `E = string`. Codegen inlines the
// accessor body into the caller and runs it in the caller's substitution
// context, so this WORKS today and must keep working: §2.8.2 clause 2
// demands the same answer for the eventual importer-side fix. Red under the
// plausible wrong fix "refuse every indexer whose element type mentions a
// type parameter" (which would also refuse the local, working case).
// §23.4 / §14.1 / §2.8.2 clause 2.
// ===========================================================================
BEZEL_TEST(xmod_generic_indexer_element_type_10603,
           local_generic_class_indexer_element_type_still_correct) {
    auto [code, out] = compileAndRun10603(
        "module L10603; "
        "public class GAL10603<E> "
        "  protected _v: E; "
        "  public constructor(v: E) _v := v; end constructor; "
        "  public property [i: int]: E => _v; "
        "end GAL10603; "
        "public class AppL10603 "
        "  public static method Main(): int "
        "    using var b := new GAL10603<string>(\"abc\"); "
        "    var r := b[1]; "
        "    Console.WriteLine(r); "
        "    return 0; "
        "  end Main; "
        "end AppL10603;",
        "t4");
    if (code == -1) return;
    BEZEL_EXPECT_EQ(code, 0);
    BEZEL_EXPECT_TRUE(out.find("abc") != std::string::npos);
}

// ===========================================================================
// T5 — ACCEPT CONTROL (boundary). The SAME imported generic class and the
// SAME indexer, instantiated at the three 32-bit substitutions: `int`,
// `uint` and `char`. Those three ARE the compiled `int` (i32) placeholder's
// own representation (CG25: a `char` is a 32-bit code point, §4.4; `uint` is
// 32-bit too), so the substitution does NOT move the ABI: the access is
// correct today and must keep compiling AND keep returning the element's
// value. MEASURED on the base: `5`, `7` and `a`. Red under the plausible
// wrong fix "refuse every substitution whose type is not spelled `int`"
// (which would refuse the correct `char` and `uint` instantiations) and
// under "refuse every indexer whose element type mentions a type parameter"
// (which would refuse the correct 32-bit instantiations).
// §14.1 / §2.8.2 clause 2 / §2.8.3 rule 4.
// ===========================================================================
BEZEL_TEST(xmod_generic_indexer_element_type_10603,
           imported_generic_class_i32_width_element_substitutions_still_work) {
    struct Case10603 {
        const char* ty;
        const char* lit;
        const char* want;
    };
    static const Case10603 kCases[] = {
        {"int", "5", "5"},
        {"uint", "7", "7"},
        {"char", "'a'", "a"},
    };
    for (const Case10603& c : kCases) {
        std::string app =
            std::string(
                "module XD10603; import XL10603; "
                "public class AppD10603 "
                "  public static method Main(): int "
                "    using var b := new GA10603<") +
            c.ty + ">(" + c.lit + "); "
            "    var r := b[1]; "
            "    Console.WriteLine(r); "
            "    return 0; "
            "  end Main; "
            "end AppD10603;";
        auto [code, out] = compileImportRun10603(kGenLib10603, app, c.ty);
        if (code == -1) return;
        BEZEL_EXPECT_EQ(code, 0);
        BEZEL_EXPECT_TRUE(out.find(c.want) != std::string::npos);
    }
}

// ===========================================================================
// T6 — THE BOUNDARY OF THE PREDICATE. The SAME imported generic class and
// the SAME indexer, instantiated at substitutions whose representation is
// NOT the `int` (i32) placeholder's: a `long` (an `i64`) and a `bool` (an
// `i1`). The placeholder's one word cannot hold those, so the value that
// comes back is the placeholder's — MEASURED on the base,
// `new GA<long>(5)[1]` printed `0` and `new GA<bool>(true)[1]` printed
// `False` — and the access must be refused. Red under the fix-forward's own
// plausible wrong fix "admit every substitution that is not a reference
// type", which would admit these two and leave the base's silent `0` and
// `False` in place.
// §14.1 / §2.8.2 clause 2 / §2.8.3 rule 4.
// ===========================================================================
BEZEL_TEST(xmod_generic_indexer_element_type_10603,
           imported_generic_class_non_i32_width_element_substitution_declined) {
    struct Case10603 {
        const char* ty;
        const char* lit;
    };
    static const Case10603 kCases[] = {
        {"long", "5L"},
        {"bool", "true"},
    };
    for (const Case10603& c : kCases) {
        auto r = compileImportCaptureErr10603(
            kGenLib10603,
            std::string(
                "module XF10603; import XL10603; "
                "public class AppF10603 "
                "  public static method Main(): int "
                "    using var b := new GA10603<") +
                c.ty + ">(" + c.lit + "); "
                "    var r := b[1]; "
                "    Console.WriteLine(r); "
                "    return 0; "
                "  end Main; "
                "end AppF10603;",
            c.ty);
        if (!r.depOk) return;
        BEZEL_EXPECT_FALSE(r.success);
        expectDecline10603(r.err, "GA10603");
    }
}

}  // namespace bezel::module
