// fix #11104, first half, across modules (§22.8, §22.10, v0.377). The
// constructor whose `base(...)` selects the base's primary constructor is in a
// library, and `new D(3)` is in the importer, which does not see that call. So
// the slots of the base are stored by the constructor and not at the `new`
// site. They stayed zero, and the string field was null.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>
#include <vector>

#include "driver/Driver.hpp"
#include "support/driver_run_support.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

namespace fs = std::filesystem;

// Compiles `lib` to an object with metadata, then `app` against it, and runs
// the program. Returns its exit code: -1 for an abnormal end, -2 where a
// compile failed, so that neither reads as a pass.
int runWithLibrary(const std::string& lib, const std::string& app) {
    const fs::path dir = fs::temp_directory_path();
    const std::string stem = unique_stem("bz11104_");
    const std::string libSrc = (dir / (stem + "_lib.bzl")).string();
    const std::string libObj = (dir / (stem + "_lib.o")).string();
    const std::string appSrc = (dir / (stem + "_app.bzl")).string();
    const std::string appExe = (dir / stem).string();
    std::ofstream(libSrc) << lib;
    std::ofstream(appSrc) << app;
    int result = -2;
    bool compiled = false;
    {
        bezel::Driver driver;
        compiled = driver.compileObject(libSrc, libObj).success;
    }
    if (compiled) {
        bezel::Driver driver;
        bezel::Dependency d;
        d.metadataPath = libObj;
        d.objectPath = libObj;
        if (bezel::test::compileFileForTest(driver, appSrc, appExe, {d})
                .success) {
            const int status = bezel::test::runProgramForTest(appExe);
            result = status != -1 && WIFEXITED(status) ? WEXITSTATUS(status)
                                                       : -1;
        }
    }
    for (const std::string& p : {libSrc, libObj, appSrc, appExe})
        std::remove(p.c_str());
    return result;
}

}  // namespace

BEZEL_TEST(xmod_base_call_primary_ctor_beside_others_11104,
           constructor_in_the_library_spec_22_8) {
    BEZEL_EXPECT_EQ(runWithLibrary(R"bzl(module Lib;
import System;
public class K(V: int, W: int := 4)
  public N: int := 5;
  public S: string := $"s{V}";
  public constructor(text: string) this(text.Length, 9); end constructor;
  public method Show(): string => $"{V} {W} {N} {S}";
end K;
public class D: K
  public constructor(z: int) base(z); end constructor;
end D;
)bzl", R"bzl(module M;
import System;
import Lib;
public class Program
  public static method Main(): int
    using var d := new D(3);
    Console.WriteLine(d.Show());
    if d.Show() = "3 4 5 s3" then return 0; end if;
    return 1;
  end Main;
end Program;
)bzl"), 0);
}

}  // namespace bezel::module
