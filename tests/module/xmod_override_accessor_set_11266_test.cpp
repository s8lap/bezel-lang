// #11266 (§12.1, §12.5, v0.376): the accessors of an override whose base class is
// imported. An imported property has no declaration, so its accessors are read from
// the module metadata (§2.8.2). The local rows are in
// tests/sema/override_accessor_set_11266_test.cpp.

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
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

struct TempFile11266 {
    std::string path;
    explicit TempFile11266(std::string p) : path(std::move(p)) {}
    ~TempFile11266() { std::remove(path.c_str()); }
};

void writeSource11266(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

bool compileToObj11266(const std::string& src, const std::string& obj) {
    bezel::Driver driver;
    return driver.compileObject(src, obj).success;
}

// Compile B importing A, capturing the driver's stderr (fd 2) into `err`.
bool compileImportCaptureErr11266(const std::string& bSrc,
                                  const std::string& bExe,
                                  const std::vector<std::string>& aObjs,
                                  std::string& err) {
    namespace fs = std::filesystem;
    std::string errPath = (fs::temp_directory_path() /
                           ("bz11266_err_" + unique_stem("") + ".txt"))
                              .string();

    std::fflush(stderr);
    std::cerr.flush();
    int saved = ::dup(STDERR_FILENO);
    int fd = ::open(errPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    bool success = false;
    if (fd >= 0) ::dup2(fd, STDERR_FILENO);
    {
        bezel::Driver driver;
        std::vector<bezel::Dependency> deps;
        for (const auto& aObj : aObjs) {
            bezel::Dependency d;
            d.metadataPath = aObj;
            d.objectPath = aObj;
            deps.push_back(d);
        }
        success = driver.compileFile(bSrc, bExe, deps).success;
    }
    std::fflush(stderr);
    std::cerr.flush();
    if (fd >= 0) {
        ::close(fd);
        ::dup2(saved, STDERR_FILENO);
    }
    ::close(saved);

    std::ifstream in(errPath);
    err.assign((std::istreambuf_iterator<char>(in)),
               std::istreambuf_iterator<char>());
    std::remove(errPath.c_str());
    return success;
}

}  // namespace

// §12.1: "A missing accessor is not inherited". The getter's slot would be empty.
BEZEL_TEST(xmod_override_accessor_set_11266,
           imported_getset_base_setonly_override_rejected_spec_12_1) {
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path();
    std::string stem = unique_stem("bz11266_");
    TempFile11266 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile11266 aObj((dir / (stem + "_a.o")).string());
    writeSource11266(aSrc.path,
                      "module ImportedGetSetLib11266; "
                      "public class VirtGetSetBase11266 "
                      "  protected _n: int := 0; "
                      "  public virtual property Val: int "
                      "    get => _n; "
                      "    set => _n := value; "
                      "  end; "
                      "end VirtGetSetBase11266;");
    BEZEL_EXPECT_TRUE(compileToObj11266(aSrc.path, aObj.path));
    if (!std::ifstream(aObj.path).good()) return;  // toolchain unavailable

    std::string bSrc =
        "module AppSetOnlyOverride11266; import ImportedGetSetLib11266; "
        "public class SetOnlyOverride11266: VirtGetSetBase11266 "
        "  public override property Val: int "
        "    set => _n := value + 1; "
        "  end; "
        "end SetOnlyOverride11266; "
        "public class C "
        "  public static method Main(): int => 0; "
        "end C;";
    TempFile11266 bSrcFile((dir / (stem + "_b.bzl")).string());
    TempFile11266 bExe((dir / (stem + "_b")).string());
    writeSource11266(bSrcFile.path, bSrc);

    std::string err;
    bool success = compileImportCaptureErr11266(bSrcFile.path, bExe.path,
                                                 {aObj.path}, err);
    BEZEL_EXPECT_TRUE(!success);
    BEZEL_EXPECT_TRUE(err.find("12.1") != std::string::npos);
    BEZEL_EXPECT_TRUE(err.find("override of `Val`") != std::string::npos);
    BEZEL_EXPECT_TRUE(err.find("accessor set") != std::string::npos);
    BEZEL_EXPECT_TRUE(err.find("`get` accessor") != std::string::npos);
}

// §12.5 (v0.376) asks for `abstract` only where an accessor has no
// implementation. `Mid` implements the `internal set` inside its own module; the
// importer's `Leaf` cannot see it and leaves it out (§12.1), and stays concrete.
BEZEL_TEST(xmod_override_accessor_set_11266,
           imported_mid_implements_internal_set_leaf_omits_it_spec_12_5) {
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path();
    std::string stem = unique_stem("bz11266_");
    TempFile11266 aSrc((dir / (stem + "_a.bzl")).string());
    TempFile11266 aObj((dir / (stem + "_a.o")).string());
    writeSource11266(aSrc.path,
                      "module InternalSetLib11266; "
                      "public abstract class Root11266 "
                      "  public abstract property P: int get; internal set; end P; "
                      "end Root11266; "
                      "public abstract class Mid11266: Root11266 "
                      "  protected _n: int := 0; "
                      "  public override property P: int "
                      "    get => _n; "
                      "    internal set => _n := value; "
                      "  end P; "
                      "end Mid11266;");
    BEZEL_EXPECT_TRUE(compileToObj11266(aSrc.path, aObj.path));
    if (!std::ifstream(aObj.path).good()) return;  // toolchain unavailable

    TempFile11266 bSrcFile((dir / (stem + "_b.bzl")).string());
    TempFile11266 bExe((dir / (stem + "_b")).string());
    writeSource11266(bSrcFile.path,
                      "module AppLeaf11266; import InternalSetLib11266; "
                      "public class Leaf11266: Mid11266 "
                      "  public override property P: int get => 7; end P; "
                      "end Leaf11266; "
                      "public class C "
                      "  public static method Main(): int => 0; "
                      "end C;");
    std::string err;
    BEZEL_EXPECT_TRUE(compileImportCaptureErr11266(bSrcFile.path, bExe.path,
                                                   {aObj.path}, err));
    BEZEL_EXPECT_TRUE(err.find("12.5") == std::string::npos);
}

}  // namespace bezel::module
