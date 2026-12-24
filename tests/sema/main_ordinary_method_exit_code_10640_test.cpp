// fix #10640 (§33.2 / §33.3 / §33.6 / §2.8.4 rule 1, v0.376): the §33.3
// exit-code check asked "is this method NAMED `Main`?" where §33.3 asks "is
// this the ENTRY POINT?". §33.2 says "A signature outside this set does not
// qualify as an entry point; a method named `Main` with a non-qualifying
// signature is an ordinary method." — so a `public static method Main(n: int)
// is an ORDINARY method, its `int` result is an ordinary `int`, and the 8-bit
// truncation rule of §33.3 does not apply to it.
//
// The check now reads `sema::isQualifyingMain` — the ONE decision on "does
// this method QUALIFY as an entry point" (§33.2), the same predicate §33.5's
// resolution and codegen's `Emitter::isMain` read — AND the ARTIFACT KIND
// (§33.6 / §2.8.4 rule 1): a qualifying `Main` in a LIBRARY compilation is an
// ordinary method too, so the exit-code check must not fire there.
//
// Three shapes are covered here:
//
//   1. an ordinary (non-qualifying) `Main` whose `int` result is 999 — the
//      issue's own repro;
//   2. a `return` inside a LAMBDA body that sits in a qualifying `Main` —
//      §33.3's exit code is `Main`'s OWN return value, and a lambda body is
//      its own function (§27.3), so the lambda's `int` is not an exit code;
//   3. a LIBRARY build (`bezelc -c` / `Driver::compileObject`) of a
//      QUALIFYING `Main` whose `int` result is 999 — §33.6: "A library build
//      has no entry point (§2.8.4); a qualifying `Main` in a library
//      compilation is an ordinary method", and §2.8.4 rule 1: the artifact
//      kind is a property of the BUILD REQUEST, not of the source text.
//
// The CONTROL shape — a QUALIFYING `Main(): int` returning 999 in an
// EXECUTABLE build — is NOT a row here: it is GREEN on the base (a
// qualifying `Main`'s `int` result has always been the exit code, and the
// 8-bit truncation rule has always applied to it), and a row that is green on
// the base pins nothing (lane contract §7). It is a corpus candidate
// instead:
// /var/tmp/bezel-scratch/r49-m43-10640/probes/corpus-candidates/r49_10640_0001.bzl
// (expect: reject, diagnostic: 8-bit). The harvest lane makes it a corpus
// case, and the gate sweeps it.
//
// Every observable value here is > 255, so it travels on STDOUT (a process
// exit status is 8 bits — tests/support/aot_support.hpp's runAotOut).

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "driver/Driver.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

using bezel::test::runAotOut;

namespace {

// The issue's repro, verbatim in shape: a class whose `Main` is NOT one of
// §33.2's eight signatures (`Main(n: int)`), so it is an ordinary method,
// plus the program's real entry point, which prints the ordinary method's
// value. `999` is an ordinary `int` all the way to `Console.WriteLine`.
constexpr const char* kOrdinaryMain =
    "module M; import System; "
    "public class C "
    "  public static method Main(n: int): int "
    "    return 999; "
    "  end Main; "
    "end C; "
    "public class D "
    "  public static method Main(): int "
    "    Console.WriteLine(C.Main(1)); "
    "    return 0; "
    "  end Main; "
    "end D;";

// A block-bodied lambda inside a QUALIFYING `Main(): int`. The lambda's own
// `int` result is 999; the lambda is called and its value printed, so the
// observable is the lambda's value, not an exit code.
constexpr const char* kLambdaInQualifyingMain =
    "module M; import System; "
    "public class Program "
    "  public static method Main(): int "
    "    var f := lambda(): int => do "
    "      return 999; "
    "    end; "
    "    Console.WriteLine(f()); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// The LIBRARY shape (§33.6 / §2.8.4 rule 1): a QUALIFYING `Main(): int`
// whose result is 999, compiled as a LIBRARY artifact (`bezelc -c` — the
// route `Driver::compileObject` drives, the one a dependency module is
// compiled through, §2.5). There is no process here at all, so `999` is an
// ordinary `int` and the §33.3 8-bit range rule has nothing to check.
constexpr const char* kLibraryQualifyingMain =
    "module M; public class Program "
    "  public static method Main(): int "
    "    return 999; "
    "  end Main; "
    "end Program;";

// A per-process unique working dir under the shared scratch base (never
// /tmp — see support/scratch_dir.hpp), reaped at process exit.
std::string writeLibrarySource(const std::string& source,
                               const std::string& stem) {
    namespace fs = std::filesystem;
    fs::path dir = bezel_test::wtScratchDir("wt-10640-library");
    fs::path path = dir / (stem + ".bzl");
    std::ofstream out(path);
    out << source;
    return path.string();
}

}  // namespace

// fix #10640-1: an ORDINARY method named `Main` returns an ordinary `int`;
// the §33.3 exit-code rule does not apply to it, so the program compiles and
// runs. RED on the base (the base refused it with the §33.3 diagnostic).
BEZEL_TEST(main_ordinary_method_exit_code_10640, ordinary_main_int_result_compiles) {
    std::string out = runAotOut(kOrdinaryMain);
    BEZEL_EXPECT_EQ(out, "999");
}

// fix #10640-2: a `return` inside a lambda body is the LAMBDA's value
// (§27.3), not the program's exit code (§33.3). RED on the base.
BEZEL_TEST(main_ordinary_method_exit_code_10640, lambda_return_in_qualifying_main_compiles) {
    std::string out = runAotOut(kLambdaInQualifyingMain);
    BEZEL_EXPECT_EQ(out, "999");
}

// fix #10640-3: a LIBRARY build (§33.6 / §2.8.4 rule 1) has no entry point,
// so a qualifying `Main` in it is an ORDINARY method and its `int` result is
// an ordinary `int` — the §33.3 exit-code range check must not fire. RED on
// the base (the base refused the library build with the §33.3 diagnostic,
// because the base's condition was the method's NAME).
BEZEL_TEST(main_ordinary_method_exit_code_10640, library_build_qualifying_main_int_result_compiles) {
    std::string src = writeLibrarySource(
        kLibraryQualifyingMain, "bezel_10640_lib_" + bezel_test::unique_stem(""));
    std::string obj = src + ".o";

    bezel::Driver driver;
    bezel::CompileResult r = driver.compileObject(src, obj);
    BEZEL_EXPECT_TRUE(r.success);

    std::remove(src.c_str());
    std::remove(obj.c_str());
}
