// Rows for #11122: a build that leaves out the artifact of a module that a
// presented artifact refers to is rejected (spec §2.8.3 rule 1, v0.369: "A
// missing member of the closure is a build error naming the missing module and
// the artifact(s) that reference it").
//
// The importer took the unknown type for a 4-byte placeholder and went on: the
// issue's program printed an empty line, and a private field of the unknown type
// corrupted the heap.
//
// ORACLE: `loadDependencies`, the function every compilation reads its
// artifacts through, on artifacts that the driver compiled. It returns the
// diagnostic text that the driver prints.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "driver/Driver.hpp"
#include "module/ModuleLoader.hpp"
#include "sema/SemaContext.hpp"
#include "support/Diagnostic.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

// Compile `source` as a library to `path`.
bool compileLib11122(const std::string& source, const std::string& path,
                     const std::vector<std::string>& depPaths) {
    const std::string src = path + ".bzl";
    std::ofstream(src) << source;
    std::vector<Dependency> deps;
    for (const std::string& p : depPaths) {
        Dependency d;
        d.metadataPath = p;
        d.objectPath = p;
        deps.push_back(d);
    }
    Driver driver;
    const bool ok = driver.compileObject(src, path, deps).success;
    std::remove(src.c_str());
    return ok;
}

struct Closure11122 {
    std::string libA, libM;
    bool built = false;
    explicit Closure11122(const std::string& bodyOfR) {
        const std::string stem =
            (wtScratchDir("wt-11122") / unique_stem("m")).string();
        libA = stem + "_LibA11122.o";
        libM = stem + "_LibM11122.o";
        built = compileLib11122(
                    "module LibA11122; public record Foo(X: int, Name: string);",
                    libA, {}) &&
                compileLib11122("module LibM11122; import LibA11122; "
                                "public class R11122 " + bodyOfR +
                                " end R11122;",
                                libM, {libA});
    }
    ~Closure11122() {
        std::remove(libA.c_str());
        std::remove(libM.c_str());
    }
    // The diagnostic of loading `paths`, or "" when the load succeeds.
    static std::string load(const std::vector<std::string>& paths) {
        DiagnosticEngine diags;
        sema::SemaContext ctx(diags);
        std::string diag;
        return loadDependencies(paths, ctx, &diag) ? "" : "error: " + diag;
    }
};

void expectNamesMissingModule11122(const std::string& bodyOfR) {
    Closure11122 c(bodyOfR);
    BEZEL_EXPECT_TRUE(c.built);
    BEZEL_EXPECT_EQ(Closure11122::load({c.libM, c.libA}), std::string());
    const std::string error = Closure11122::load({c.libM});
    BEZEL_EXPECT_TRUE(error.find("no artifact of module 'LibA11122'") !=
                      std::string::npos);
    BEZEL_EXPECT_TRUE(error.find("'" + c.libM + "'") != std::string::npos);
}

}  // namespace

// §2.8.3 rule 1: the issue's repro, a type of the missing module in a public
// signature.
BEZEL_TEST(missing_closure_member_11122, type_in_a_public_signature_spec_2_8_3) {
    expectNamesMissingModule11122(
        "public static method Mk(): Foo => new Foo(5, \"own\"); ");
}

// §2.8.3 rule 1 / §2.8.2 clause 3: a private field is no part of the public
// surface, but the interface carries its type for the object layout.
BEZEL_TEST(missing_closure_member_11122, type_of_a_private_field_spec_2_8_3) {
    expectNamesMissingModule11122(
        "private _f: Foo := new Foo(1, \"q\"); public Z: int := 7; ");
}

// The visitor reaches a type that only an argument of another type names.
BEZEL_TEST(missing_closure_member_11122, type_in_a_type_argument_spec_2_8_3) {
    expectNamesMissingModule11122(
        "public static method P(f: (Array<Foo>?) -> int): int => 1; ");
}

}  // namespace bezel::module
