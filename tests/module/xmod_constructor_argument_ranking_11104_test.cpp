// fix #11104 across modules (§22.6, §5.1, v0.377): the constructors of an
// imported class are ranked as those of a local one, at `new` and at
// `base(...)`. The first declared one ran, with the address of an array where
// it takes a string.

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

BEZEL_TEST(xmod_constructor_argument_ranking_11104,
           new_and_base_call_of_an_imported_class_spec_22_6) {
    BEZEL_EXPECT_EQ(runWithLibrary(R"bzl(module Lib;
import System;
import System.Collections.Generic;
public class K
  public Tag: string;
  public constructor(v: string) Tag := "first"; end constructor;
  public constructor(v: Array<int>) Tag := "second"; end constructor;
end K;
)bzl", R"bzl(module M;
import System;
import System.Collections.Generic;
import Lib;
public class D: K
  public constructor(v: Array<int>) base(v); end constructor;
end D;
public class Program
  public static method Main(): int
    var xs: Array<int> := [1];
    using var k := new K(xs);
    using var d := new D(xs);
    if k.Tag = "second" and d.Tag = "second" then return 0; end if;
    return 1;
  end Main;
end Program;
)bzl"), 0);
}

// §2.8.2: the body of an imported generic class is checked again where it is
// instantiated. `this(...)` there chooses among all the constructors.
BEZEL_TEST(xmod_constructor_argument_ranking_11104,
           this_call_in_an_imported_generic_body_spec_22_6) {
    BEZEL_EXPECT_EQ(runWithLibrary(R"bzl(module Lib;
import System;
public class G<T>
  public Tag: string;
  public constructor(k: int) Tag := $"n{k}"; end constructor;
  public constructor(s: string) this(s.Length); end constructor;
  public method Twin(): owned G<T> => new G<T>(7);
end G;
)bzl", R"bzl(module M;
import System;
import Lib;
public class Program
  public static method Main(): int
    using var a := new G<long>("abc");
    using var b := a.Twin();
    if a.Tag = "n3" and b.Tag = "n7" then return 0; end if;
    return 1;
  end Main;
end Program;
)bzl"), 0);
}

// §22.5: `base(c := 5)` selects the primary constructor of the imported class,
// which has a declared one beside it. The wrong one ran, or the call crashed.
BEZEL_TEST(xmod_constructor_argument_ranking_11104,
           named_base_argument_selects_the_imported_primary_spec_22_5) {
    BEZEL_EXPECT_EQ(runWithLibrary(R"bzl(module Lib;
import System;
public class K(c: int)
  public Tag: string := $"primary {c}";
  public constructor(c: int?, b: int := 41) this(1); Tag := "other"; end constructor;
end K;
)bzl", R"bzl(module M;
import System;
import Lib;
public class D: K
  public constructor() base(c := 5); end constructor;
end D;
public class Program
  public static method Main(): int
    using var d := new D();
    if d.Tag = "primary 5" then return 0; end if;
    return 1;
  end Main;
end Program;
)bzl"), 0);
}

}  // namespace bezel::module
