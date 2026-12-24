// Spec-derived regression test for issues #8738 and #8508
// (spec §14.2 *Constraints on overrides and interface implementations*,
// v0.376; §14.2's inherited-set rule for #8508).
//
// #8738 — AN IMPORTED INTERFACE. §14.2: "the clauses may instead be
// restated in an equivalent form — the same constraint set per type
// parameter, compared order-insensitively and after type-alias resolution
// (§27.8)"; "the inherited set is read under the implemented interface's or
// overridden base's substitution".
//
// The cross-module arm SKIPPED the type bounds entirely ("Type constraints
// require resolved TypeRefs, which are not reconstructable from metadata"),
// so `match` stayed false and EVERY restatement of a type constraint on an
// implementation of an IMPORTED interface was refused — a valid program
// (§14.2 admits the restatement) was rejected. The imported bounds ARE
// reconstructable: they ride the module side table as name-only TypeRefs,
// and the substitution into the implementing class's terms is what makes
// them comparable.
//
// #8508 — AN IMPORTED INTERMEDIATE OVERRIDE. §14.2: "An `override` of a
// generic method ... inherits the overridden ... declaration's constraints."
// The chain of overridden declarations was walked through the (override,
// overridden) witness pairs, which are recorded per compilation — so a link
// that crosses the module boundary was UNKNOWN, the shape walk answered, and
// a same-shape SIBLING's constraints were inherited (the issue's p25
// defect). The imported declaration's own constraint set rides its module
// side table (the exporter materialized it), so the chain ends THERE.
//
// The rows are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <vector>

#include "codegen/LlvmBackend.hpp"
#include "driver/Driver.hpp"
#include "support/driver_run_support.hpp"  // #3156: the ONE sanitizer-honouring compileFile wrapper
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

// The library for #8738: a generic interface whose method carries a `where`
// clause, and the concrete type the importer instantiates it with.
const char* kLib8738 =
    "module Lib;\n"
    "public interface IBox<T>\n"
    "  static method Make(): owned T;\n"
    "end IBox;\n"
    "public interface IQ<T>\n"
    "  method Z<S>(a: S): int where S: IBox<T>;\n"
    "end IQ;\n"
    "public class Num\n"
    "  public constructor() end constructor;\n"
    "end Num;\n";

// The importer for #8738: `D: IQ<Num>` RESTATES the interface's set under
// the interface's own type-argument substitution (§14.2) — the same set.
const char* kApp8738 =
    "module App;\n"
    "import Lib;\n"
    "class D: IQ<Num>\n"
    "  public method Z<S>(a: S): int where S: IBox<Num> => 0;\n"
    "end D;\n"
    "class Prog\n"
    "  public static method Main(): int\n"
    "    var d := new D();\n"
    "    Console.WriteLine(1);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Prog;\n";

// The three modules for #8508: the base with a constrained same-shape
// SIBLING, the intermediate override (in another module) of the
// UNCONSTRAINED overload, and the leaf that overrides the intermediate one.
const char* kLib8508 =
    "module Lib;\n"
    "public class B\n"
    "  public virtual method S<T>(a: Array<T>): int => 0;\n"
    "  public virtual method S<T>(k: int): int where T: INumber<T> => 0;\n"
    "end B;\n";

const char* kMid8508 =
    "module Mid;\n"
    "import Lib;\n"
    "public class C: B\n"
    "  public override method S<T>(a: Array<T>): int => 1;\n"
    "end C;\n";

const char* kApp8508 =
    "module App;\n"
    "import Mid;\n"
    "import Lib;\n"
    "extension Object\n"
    "  public method Sum(): int => 4040;\n"
    "end;\n"
    "class D: C\n"
    "  public override method S<T>(a: Array<T>): int => a.Sum();\n"
    "end D;\n"
    "class Prog\n"
    "  public static method Main(): int\n"
    "    var a := new Array<int>();\n"
    "    a.Add(5);\n"
    "    a.Add(6);\n"
    "    var d := new D();\n"
    "    Console.WriteLine(d.S(a));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Prog;\n";

struct TempFile8738 {
    std::string path;
    explicit TempFile8738(std::string p) : path(std::move(p)) {}
    ~TempFile8738() { std::remove(path.c_str()); }
};

void writeSource8738(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

bezel::Dependency depOf(const std::string& obj) {
    bezel::Dependency d;
    d.metadataPath = obj;
    d.objectPath = obj;
    return d;
}

// Builds the library object and the importer (generated-code ASan on for the
// importer), runs the importer and returns its captured stdout. Returns false
// with `err` set when a build step fails.
bool compileImportAndRun8738(const std::string& libSrc,
                              const std::string& appSrc,
                              std::string& stdoutText, std::string& err) {
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path();
    std::string stem = unique_stem("bz8738_");
    TempFile8738 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile8738 aObj((dir / (stem + "_a.o")).string());
    writeSource8738(aSrc.path, libSrc);
    {
        bezel::Driver driver;
        if (!driver.compileObject(aSrc.path, aObj.path).success) {
            err = "library compileObject failed";
            return false;
        }
    }
    TempFile8738 bSrc((dir / (stem + "_b.bzl")).string());
    TempFile8738 bExe((dir / stem).string());
    TempFile8738 outFile((dir / (stem + "_out.txt")).string());
    writeSource8738(bSrc.path, appSrc);
    bezel::Driver driver;
    std::vector<bezel::Dependency> deps{depOf(aObj.path)};
    codegen::CodegenOptions opts;
    opts.sanitizeAddress = true;
    if (!bezel::test::compileFileForTest(driver, bSrc.path, bExe.path, deps,
                                         opts).success) {
        err = "importer compileFile failed";
        return false;
    }
    std::string cmd = bExe.path + " > " + outFile.path;
    int status = std::system(cmd.c_str());
    if (status == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        err = "importer did not exit 0";
        return false;
    }
    std::ifstream in(outFile.path);
    std::ostringstream ss;
    ss << in.rdbuf();
    stdoutText = ss.str();
    return true;
}

// The three-module build for #8508: Lib -> Mid (importing Lib) -> App
// (importing Mid and Lib).
bool compileThreeAndRun8508(std::string& stdoutText, std::string& err) {
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path();
    std::string stem = unique_stem("bz8508_");
    TempFile8738 lSrc((dir / (stem + "_lib.bzl")).string());
    TempFile8738 lObj((dir / (stem + "_lib.o")).string());
    TempFile8738 mSrc((dir / (stem + "_mid.bzl")).string());
    TempFile8738 mObj((dir / (stem + "_mid.o")).string());
    TempFile8738 aSrc((dir / (stem + "_app.bzl")).string());
    TempFile8738 aExe((dir / stem).string());
    TempFile8738 outFile((dir / (stem + "_out.txt")).string());
    writeSource8738(lSrc.path, kLib8508);
    writeSource8738(mSrc.path, kMid8508);
    writeSource8738(aSrc.path, kApp8508);
    {
        bezel::Driver driver;
        if (!driver.compileObject(lSrc.path, lObj.path).success) {
            err = "lib compileObject failed";
            return false;
        }
    }
    {
        bezel::Driver driver;
        std::vector<bezel::Dependency> deps{depOf(lObj.path)};
        if (!driver.compileObject(mSrc.path, mObj.path, deps).success) {
            err = "mid compileObject failed";
            return false;
        }
    }
    {
        bezel::Driver driver;
        std::vector<bezel::Dependency> deps{depOf(mObj.path), depOf(lObj.path)};
        codegen::CodegenOptions opts;
        opts.sanitizeAddress = true;
        if (!bezel::test::compileFileForTest(driver, aSrc.path, aExe.path, deps,
                                             opts).success) {
            err = "app compileFile failed";
            return false;
        }
    }
    std::string cmd = aExe.path + " > " + outFile.path;
    int status = std::system(cmd.c_str());
    if (status == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        err = "app did not exit 0";
        return false;
    }
    std::ifstream in(outFile.path);
    std::ostringstream ss;
    ss << in.rdbuf();
    stdoutText = ss.str();
    return true;
}

}  // namespace

// §14.2 (v0.376): the implementation of an IMPORTED interface may restate
// the interface's constraint set in the equivalent form — read under the
// implemented interface's own type-argument substitution (`IQ<Num>`'s
// `where S: IBox<T>` read as `where S: IBox<Num>`).
// PRE-FIX: compile refusal ("must restate an equivalent `where` clause").
BEZEL_TEST(module_restated_where_imported_iface_8738,
           imported_interface_restatement_is_admitted_14_2_v0376) {
    std::string out, err;
    BEZEL_EXPECT_TRUE(compileImportAndRun8738(kLib8738, kApp8738, out, err));
    BEZEL_EXPECT_EQ(out, std::string("1\n"));
}

// §14.2 (v0.376): an `override` inherits the OVERRIDDEN declaration's
// constraints, and the chain of overridden declarations crosses the module
// boundary: the leaf overrides the IMPORTED intermediate override, which
// overrides the base's UNCONSTRAINED overload. The base's constrained
// same-shape SIBLING contributes nothing, so the leaf's type parameter is
// unconstrained and the user's `extension Object { Sum() }` answers (4040).
// PRE-FIX: compile refusal (the sibling's `where T: INumber<T>` was
// inherited, so the §5 `Sum(): T` candidate applied and `T` is not
// convertible to `int`).
BEZEL_TEST(module_restated_where_imported_mid_8508,
           imported_intermediate_override_keeps_the_overridden_set_14_2_v0376) {
    std::string out, err;
    BEZEL_EXPECT_TRUE(compileThreeAndRun8508(out, err));
    BEZEL_EXPECT_EQ(out, std::string("4040\n"));
}

}  // namespace bezel::module
