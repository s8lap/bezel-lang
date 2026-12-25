// Regression test for #11351: an enum member's explicit value that is a
// constant expression but not a literal is IGNORED — and the IMPORTING module
// sees the wrong value too, because the exporter carried the member's
// IMPLICIT number.
//
// Spec §10.2 (v0.376): "Values must be compile-time constants (§17.14) of the
// underlying type." §17.14 (v0.376) lists the constant expressions: an
// integer literal; a reference to a constant; a unary or binary operation
// over constants; and the `(if c then a else b)` whose condition and
// branches are constants.
//
// The value crosses the module boundary through the exporter's metadata
// (`sema::enumDeclaredValues` — the ONE place the §10.2 explicit-value +
// auto-increment-continuation rule lives) and the loader's reconstructed
// `EnumConstantSymbol::value`. Both read the same computation, so the
// importer sees the value the defining module uses.
//
// The rows below are RED on the base compiler (the importer reads 0/1 where
// the defining module declares 3/7) and GREEN on the fix.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>

#include "driver/Driver.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {
namespace fs = std::filesystem;

const fs::path& wtDir11351() { return wtScratchDir("wt-11351"); }

struct TempFile11351 {
    std::string path;
    explicit TempFile11351(std::string p) : path(std::move(p)) {}
    ~TempFile11351() { std::remove(path.c_str()); }
};

void write11351(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

// Compile lib -> object, compile main importing lib -> executable, run.
// The program's stdout, trimmed of the trailing newline. Empty when the
// build or the run failed.
std::string runXmod11351(const std::string& libSrc,
                         const std::string& mainSrc) {
    auto dir = wtDir11351();
    std::string stem = unique_stem("bezel_xmod11351");
    TempFile11351 lSrc((dir / (stem + "_lib.bzl")).string());
    TempFile11351 lObj((dir / (stem + "_lib.o")).string());
    TempFile11351 mSrc((dir / (stem + "_main.bzl")).string());
    TempFile11351 mExe((dir / (stem + "_main")).string());

    write11351(lSrc.path, libSrc);
    write11351(mSrc.path, mainSrc);

    bezel::Driver driver;
    if (!driver.compileObject(lSrc.path, lObj.path).success) return "";

    bezel::Dependency dep;
    dep.metadataPath = lObj.path;
    dep.objectPath = lObj.path;
    std::vector<bezel::Dependency> deps{dep};

    if (!driver.compileFile(mSrc.path, mExe.path, deps).success) return "";

    std::string outPath = mExe.path + ".out";
    std::string cmd = mExe.path + " > " + outPath + " 2>/dev/null";
    int status = std::system(cmd.c_str());
    if (status == -1 || !WIFEXITED(status)) return "";
    std::ifstream in(outPath);
    std::string out;
    std::getline(in, out);
    std::remove(outPath.c_str());
    return out;
}

// The library: an enum whose explicit values are constant EXPRESSIONS.
const char* kLib11351 =
    "module Lib; "
    "import System; "
    "public class BK "
    "  public const G: int := 7; "
    "end BK; "
    "public enum E "
    "  A := (if true then 3 else 4), "
    "  B := BK.G, "
    "  C := 5; "
    "end E; ";

// The importer: it reads the declared values of the imported enum.
const char* kMain11351 =
    "module Main; "
    "import System; "
    "import Lib; "
    "public class P "
    "  public static method Main(): int "
    "    Console.WriteLine($\"{int(Lib.E.A)} {int(Lib.E.B)} {int(Lib.E.C)}\"); "
    "    return 0; "
    "  end Main; "
    "end P; ";

}  // namespace

// §10.2 / §2.5: the importing module sees the DECLARED values — 3, 7 and 5 —
// not the §10.2 implicit numbers.
BEZEL_TEST(xmod_enum_member_constant_expression_11351,
           imported_enum_declares_its_constant_expression_values) {
    BEZEL_EXPECT_EQ(runXmod11351(kLib11351, kMain11351), "3 7 5");
}

// §17.14: the constant of an IMPORTED enum has the value its module gave it,
// named directly or by a class `const` of the program.
BEZEL_TEST(xmod_enum_member_constant_expression_11351,
           imported_enum_constant_is_a_constant_of_the_program) {
    BEZEL_EXPECT_EQ(
        runXmod11351(kLib11351,
                     "module Main; import System; import Lib; "
                     "public class K public const X: int := Lib.E.B; end K; "
                     "public enum E A := Lib.E.B, B, C := K.X; end E; "
                     "public class P public static method Main(): int "
                     "Console.WriteLine($\"{int(E.A)} {int(E.B)} "
                     "{int(E.C)}\"); return 0; end Main; end P; "),
        "7 8 7");
}

// §6.5: an imported operand is evaluated at its own type.
BEZEL_TEST(xmod_enum_member_constant_expression_11351,
           imported_class_constant_is_evaluated_at_its_type) {
    BEZEL_EXPECT_EQ(
        runXmod11351(kLib11351,
                     "module Main; import System; import Lib; "
                     "public enum E: long A := Lib.BK.G << 29; end E; "
                     "public class P public static method Main(): int "
                     "Console.WriteLine($\"{long(E.A)}\"); "
                     "return 0; end Main; end P; "),
        "-536870912");
}

}  // namespace bezel::module
