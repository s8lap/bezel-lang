// Spec-derived regression test for the CROSS-MODULE half of the built-in
// exception's construction-argument order.
//
// spec §22.5 "Optional parameters and named arguments" — *Evaluation order*
// (v0.377);
// spec §22.10 "Inheritance and base calls" (v0.377);
// spec §31.4 "Standard exception types" (v0.377).
//
// THE SUBJECT. The `base(...)` chain call into a BUILT-IN exception is
// compiled in the module that DECLARES the class; the module that IMPORTS it
// constructs the class. The chain site's §22.5 binding and its textual-order
// evaluation therefore have to survive the module boundary: the imported class
// is built by the importing module, and the arguments the chain call reads
// (the constructor's own parameter `s`, a member read of it) run in the order
// they are WRITTEN.
//
// §22.5 (v0.377): "A call's supplied argument expressions are evaluated in
// call-site textual order — left to right as written, for positional and named
// arguments alike; naming an argument changes which parameter it binds to,
// never when it runs … The order is observable through side-effecting
// arguments … and is normative."
//
// MEASURED on the base of this fix (r49-m72-7233-r2 @ ac9ad0e16, `build/
// bezelc`, AOT): the trace the program below prints was `13` — the MESSAGE
// parameter's argument ran first, because the chain site read its slots in
// parameter order — where §22.5 requires `31`.
//
// ORACLE. The two-module AOT path: the library is compiled to an object
// (`Driver::compileObject`), the application is compiled against it
// (`compileFileForTest` with the dependency), and the application is RUN. The
// program's own value is the exit code (the module harness has no stdout
// channel), so the trace is compared inside the program.
//
// The generated code is compiled with AddressSanitizer and run under
// LeakSanitizer, so a memory error in the imported construction is caught too.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>
#include <vector>

#include "codegen/LlvmBackend.hpp"
#include "driver/Driver.hpp"
#include "support/driver_run_support.hpp"  // #3156: the ONE sanitizer-honouring compileFile wrapper
#include "test_harness.hpp"
#include "support/unique_stem.hpp"

namespace bezel::module {
namespace {

struct TempFile7233 {
    std::string path;
    explicit TempFile7233(std::string p) : path(std::move(p)) {}
    ~TempFile7233() { std::remove(path.c_str()); }
};

void writeSource7233(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

// -2 = the dependency toolchain is unavailable (the test skips); -1 = the app
// did not build/link or did not exit normally. Generated-code ASan is on for
// the importer WITH LeakSanitizer, so a sanitizer report forces a non-zero
// exit and `exit == 0` IS the clean-run assertion.
int compileImportAndRunAsan7233(const std::string& libSrc,
                                 const std::string& appSrc) {
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path();
    std::string stem = unique_stem("bz7233_");
    TempFile7233 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile7233 aObj((dir / (stem + "_a.o")).string());
    writeSource7233(aSrc.path, libSrc);
    {
        bezel::Driver driver;
        if (!driver.compileObject(aSrc.path, aObj.path).success) return -2;
    }
    if (!std::ifstream(aObj.path).good()) return -2;

    TempFile7233 bSrc((dir / (stem + "_b.bzl")).string());
    TempFile7233 bExe((dir / stem).string());
    writeSource7233(bSrc.path, appSrc);
    bezel::Driver driver;
    std::vector<bezel::Dependency> deps;
    bezel::Dependency d;
    d.metadataPath = aObj.path;
    d.objectPath = aObj.path;
    deps.push_back(d);
    codegen::CodegenOptions opts;
    opts.sanitizeAddress = true;
    if (!bezel::test::compileFileForTest(driver, bSrc.path, bExe.path, deps, opts).success)
        return -1;
    int status = std::system(bExe.path.c_str());
    return (status != -1 && WIFEXITED(status)) ? WEXITSTATUS(status) : -1;
}

}  // namespace

BEZEL_TEST(xmod_builtin_exception_base_chain_textual_order_7233,
           imported_base_chain_evaluates_its_arguments_in_textual_order_spec_22_5) {
    // The library declares the exception subclass and its `base(...)` chain;
    // the application imports it and constructs it. `Trace` is a decimal digit
    // per argument expression: `1` = the message argument ran, `3` = the cause
    // argument ran. The chain call is written `cause := s.NewCause(), message
    // := s.Msg` — the TEXTUAL order is cause-then-message, so the trace is
    // `31`.
    const char* lib =
        "module ExLib7233; "
        "public class Src "
        "  public Trace: int := 0; "
        "  public property Msg: string => NoteM(); "
        "  public method NoteM(): string "
        "    Trace := Trace * 10 + 1; "
        "    return \"m\"; "
        "  end NoteM; "
        "  public method NewCause(): owned Exception "
        "    Trace := Trace * 10 + 3; "
        "    return new Exception(\"c\"); "
        "  end NewCause; "
        "end Src; "
        "public class MyEx: Exception "
        "  public constructor(s: Src) base(cause := s.NewCause(), message := s.Msg); end constructor; "
        "end MyEx;";
    const char* app =
        "module ExApp7233; import ExLib7233; "
        "public class C "
        "  public static method Main(): int "
        "    var src := new Src(); "
        "    var ex := new MyEx(src); "
        "    if src.Trace.ToString() <> \"31\" then return 3; end if; "
        "    if ex.Message <> \"m\" then return 4; end if; "
        "    return 0; "
        "  end Main; "
        "end C;";
    int r = compileImportAndRunAsan7233(lib, app);
    if (r == -2) return;  // dependency toolchain unavailable — skip
    BEZEL_EXPECT_EQ(r, 0);
}

}  // namespace bezel::module
