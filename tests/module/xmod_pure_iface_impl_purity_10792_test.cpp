// fix #10792 (spec §22.15 rule 1 "Checking and dispatch", §2.8.2 "the
// artifact interface", v0.363): §22.15 rule 1 — "Purity is never dropped" —
// across a MODULE BOUNDARY.
//
// WHAT THIS FILE PINS. The interface-implementation half of rule 1 has to
// read the interface member's purity off the IMPORTED declaration: §2.8.2
// makes the purity modifier part of the artifact interface ("Cross-module,
// the imported declaration carries the modifier"), and the wire carries it on
// two channels — `MetaMember::isPure` (the property-level `pure` modifier)
// and `MetaMember::accessorIsPure` (the accessor-level `pure get`).
//
// The rows below are the CROSS-MODULE half of #10792's fix:
//
//   T1  an IMPORTED interface that declares `pure readonly property Count:
//       int;`, implemented by a class that omits `pure` — REJECTED. On the
//       base this compiles CLEAN: the local rule-1 site reads the interface
//       member's purity, and an imported member's purity reaches it only
//       through the wire channel.
//   T2  the SAME-MODULE twin of T1 — the two spellings must agree (§2.8.3
//       rule 4). This is the differential control that makes T1 a
//       cross-module claim rather than a §22.15 enforcement claim.
//   T3  the OVER-REJECTION CONTROL: the imported interface's member is
//       implemented WITH `pure` — ADMITTED and it runs. This row is what
//       fails if the fix reads the wire channel wrongly (e.g. if it read
//       `accessorIsPure` for a property-level `pure`, or if the import lost
//       the modifier entirely).
//   T4  the accessor-level spelling across the boundary: an imported
//       interface that declares `pure get` on its property — implemented
//       non-pure, REJECTED. This is the row that pins the SECOND wire
//       channel (`MetaMember::accessorIsPure`).
//
// The reject rows assert on the diagnostic TEXT, not on "did it build": the
// pre-fix outcome was a clean build, so a reject row that only checked
// "the compile failed" would pass on a crash or on an unrelated rejection.
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "driver/Driver.hpp"
#include "support/driver_run_support.hpp"  // #3156: the ONE sanitizer-honouring compileFile wrapper
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

namespace fs = std::filesystem;

struct TempFile10792 {
    std::string path;
    explicit TempFile10792(std::string p) : path(std::move(p)) {}
    ~TempFile10792() { std::remove(path.c_str()); }
};

void writeSource10792(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

// THE DEPENDENCY. The interface declares its property `pure` at the
// PROPERTY level; `IPureAcc` declares the same member at the ACCESSOR level
// (`pure get`), which is the second wire channel.
const char* kLib10792 =
    "module PureLib10792; "
    "public interface IPure "
    "  pure readonly property Count: int; "
    "end IPure; "
    "public interface IPureAcc "
    "  property Count: int "
    "    pure get; "
    "  end Count; "
    "end IPureAcc;";

// The class that implements the imported interface. `implKind` selects the
// spelling of the IMPLEMENTING member: "plain" (the defect) or "pure" (the
// over-rejection control).
std::string appSource10792(const std::string& iface,
                            const std::string& implKind,
                            const std::string& tag) {
    std::string impl = (implKind == "pure")
                            ? "  public pure property Count: int => 3; "
                            : "  public property Count: int => 3; ";
    return "module PureApp10792" + tag + "; import PureLib10792; " +
           "public class C: " + iface + " " + impl +
           "end C; "
           "public class Program "
           "  public static method Main(): int => 0; "
           "end Program;";
}

// Compile the dependency, compile the app against it, and RUN the app in a
// separate process (per tests/README.md). Returns the child's exit status,
// or:
//   -1 compile/link/run failure (the app did not build)
//   -2 the dependency itself could not be produced (no toolchain)
// `capturedStderr`, when non-null, receives the app compile's stderr — the
// only way to assert on diagnostic TEXT.
int runImported10792(const std::string& body, const std::string& tag,
                      std::string* capturedStderr = nullptr) {
    auto dir = fs::temp_directory_path();
    std::string stem = "bz10792_" + tag + "_" + unique_stem("");

    TempFile10792 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile10792 aObj((dir / (stem + "_a.o")).string());
    writeSource10792(aSrc.path, kLib10792);
    {
        bezel::Driver driver;
        if (!driver.compileObject(aSrc.path, aObj.path).success) return -2;
    }
    if (!std::ifstream(aObj.path).good()) return -2;

    TempFile10792 bSrc((dir / (stem + "_b.bzl")).string());
    TempFile10792 bExe((dir / (stem + "_b")).string());
    TempFile10792 bErr((dir / (stem + "_b.err")).string());
    writeSource10792(bSrc.path, body);

    bezel::Driver driver;
    std::vector<bezel::Dependency> deps;
    bezel::Dependency d;
    d.metadataPath = aObj.path;
    d.objectPath = aObj.path;
    deps.push_back(d);

    bool compiled = false;
    if (capturedStderr) {
        std::fflush(stderr);
        int saved = ::dup(STDERR_FILENO);
        int sink = ::open(bErr.path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (sink >= 0) {
            ::dup2(sink, STDERR_FILENO);
            ::close(sink);
        }
        compiled = bezel::test::compileFileForTest(driver, bSrc.path, bExe.path,
                                                   deps).success;
        std::fflush(stderr);
        if (saved >= 0) { ::dup2(saved, STDERR_FILENO); ::close(saved); }
        std::ifstream in(bErr.path);
        capturedStderr->assign((std::istreambuf_iterator<char>(in)),
                               std::istreambuf_iterator<char>());
    } else {
        compiled = bezel::test::compileFileForTest(driver, bSrc.path, bExe.path,
                                                   deps).success;
    }
    if (!compiled) return -1;
    if (!std::ifstream(bExe.path).good()) return -1;

    pid_t pid = ::fork();
    if (pid == 0) {
        ::execl(bExe.path.c_str(), bExe.path.c_str(), (char*)nullptr);
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    if (WIFSIGNALED(status)) return 1000 + WTERMSIG(status);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool mentions10792(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

}  // namespace

// ===========================================================================
// T1 — the CROSS-MODULE half of §22.15 rule 1. The imported interface
// declares `pure readonly property Count: int;`; the implementing class omits
// `pure`.
//
// On the base this compiles CLEAN (exit 0): the local rule-1 site has no
// wire channel to read the imported member's purity from.
// ===========================================================================
BEZEL_TEST(xmod_pure_iface_impl_purity_10792,
           t1_imported_pure_property_impl_must_be_pure) {
    std::string err;
    int rc = runImported10792(appSource10792("IPure", "plain", "T1"), "t1",
                              &err);
    if (rc == -2) return;  // no toolchain for the dependency
    BEZEL_EXPECT_EQ(rc, -1);  // must NOT build
    BEZEL_EXPECT_TRUE(mentions10792(err, "must be declared `pure`"));
    BEZEL_EXPECT_TRUE(mentions10792(err, "22.15"));
}

// ===========================================================================
// T2 — the SAME-MODULE twin of T1 (§2.8.3 rule 4). The two spellings must
// agree; this is the differential control that makes T1 a cross-module claim
// rather than a §22.15 enforcement claim.
// ===========================================================================
BEZEL_TEST(xmod_pure_iface_impl_purity_10792,
           t2_same_module_pure_property_impl_must_be_pure) {
    // The same declarations, one module, no `import` anywhere.
    std::string err;
    auto dir = fs::temp_directory_path();
    std::string stem = "bz10792ctl_t2_" + unique_stem("");
    TempFile10792 sSrc((dir / (stem + ".bzl")).string());
    TempFile10792 sExe((dir / stem).string());
    TempFile10792 sErr((dir / (stem + ".err")).string());
    writeSource10792(sSrc.path,
                      "module PureApp10792T2; "
                      "public interface IPure "
                      "  pure readonly property Count: int; "
                      "end IPure; "
                      "public class C: IPure "
                      "  public property Count: int => 3; "
                      "end C; "
                      "public class Program "
                      "  public static method Main(): int => 0; "
                      "end Program;");
    bezel::Driver driver;
    std::fflush(stderr);
    int saved = ::dup(STDERR_FILENO);
    int sink = ::open(sErr.path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (sink >= 0) { ::dup2(sink, STDERR_FILENO); ::close(sink); }
    bool compiled = bezel::test::compileFileForTest(driver, sSrc.path,
                                                    sExe.path, {}).success;
    std::fflush(stderr);
    if (saved >= 0) { ::dup2(saved, STDERR_FILENO); ::close(saved); }
    std::ifstream in(sErr.path);
    err.assign((std::istreambuf_iterator<char>(in)),
               std::istreambuf_iterator<char>());
    BEZEL_EXPECT_FALSE(compiled);
    BEZEL_EXPECT_TRUE(mentions10792(err, "must be declared `pure`"));
    BEZEL_EXPECT_TRUE(mentions10792(err, "22.15"));
}

// ===========================================================================
// T3 — the OVER-REJECTION CONTROL: the imported interface's `pure` member
// implemented WITH `pure` — ADMITTED, and the program runs.
//
// This row is what fails if the fix reads the wire channel wrongly: a
// predicate that answers "pure" to everything would pass T1 and fail this.
// It is also the row that proves `MetaMember::isPure` actually crosses the
// wire for a PROPERTY — the whole fix rests on that channel.
// ===========================================================================
BEZEL_TEST(xmod_pure_iface_impl_purity_10792,
           t3_imported_pure_property_impl_pure_admitted) {
    std::string err;
    int rc = runImported10792(appSource10792("IPure", "pure", "T3"), "t3",
                              &err);
    if (rc == -2) return;
    BEZEL_EXPECT_EQ(rc, 0);
    BEZEL_EXPECT_TRUE(!mentions10792(err, "must be declared `pure`"));
}

// ===========================================================================
// T4 — the SECOND wire channel. The imported interface declares its property
// pure at the ACCESSOR level (`pure get` — §22.15 "Properties, indexers,
// accessors" gives interfaces that spelling too); the implementing class omits
// `pure`.
//
// On the base this compiles CLEAN.
// ===========================================================================
BEZEL_TEST(xmod_pure_iface_impl_purity_10792,
           t4_imported_pure_get_property_impl_must_be_pure) {
    std::string err;
    int rc = runImported10792(appSource10792("IPureAcc", "plain", "T4"), "t4",
                              &err);
    if (rc == -2) return;
    BEZEL_EXPECT_EQ(rc, -1);  // must NOT build
    BEZEL_EXPECT_TRUE(mentions10792(err, "must be declared `pure`"));
    BEZEL_EXPECT_TRUE(mentions10792(err, "22.15"));
}

}  // namespace bezel::module
