#pragma once

// Compilation driver: orchestrates the phases for one invocation of the
// compiler. The pipeline order — lex -> parse -> type-check -> ownership-check
// -> codegen — reflects §2 (Modules and Compilation) and §33 (Program Entry
// Point). Each phase is currently a stub, so the driver wires them together
// but performs no real compilation.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "support/CodegenOptions.hpp"

namespace bezel {

struct CompileResult {
    bool success = false;
    std::size_t errorCount = 0;
};

// §2.5 / §2.6 (issue #328 inc 3): a dependency artifact passed to the importer's
// compilation. `metadataPath` is the artifact whose embedded `.bezel.meta`
// section the loader reads (the dependency's object or executable, §2.6 step 4);
// `objectPath`, if set, is the dependency's native object to link into the
// importer's executable so cross-module calls resolve at link time. When the
// metadata and object live in the same artifact, both fields hold that path.
struct Dependency {
    std::string metadataPath;
    std::string objectPath;
};

// How the executable build links (#6654). `System` is the hosted recipe of
// linkCommandLine: `clang` from PATH against the host's glibc and libstdc++
// (the dev build, the test suite, and --sanitize=address). `SelfContained`
// links a FULLY STATIC executable with the toolchain bundle a release tarball
// ships next to bezelc (selfContainedLinkArgs): a static ld.lld, musl,
// libc++/libc++abi/libunwind, compiler-rt builtins and a libbezel_runtime.a
// built against them, so neither clang nor any -dev package is needed.
enum class LinkMode { System, SelfContained };

class Driver {
public:
    // Select the link recipe linkExecutableObject runs. The default is
    // LinkMode::System, so a Driver nobody configures (every test harness)
    // links exactly as before. `bundleDir` is the self-contained toolchain
    // directory (selfContainedBundleDir() for bezelc itself); it is ignored in
    // System mode.
    void setLinkMode(LinkMode mode, std::string bundleDir = {}) {
        linkMode_ = mode;
        bundleDir_ = std::move(bundleDir);
    }

    // The self-contained toolchain bundle next to this executable:
    // <dir of the real executable>/../lib/bezel/x86_64-linux-musl, or "" when
    // the executable path cannot be determined. Computed in every build; only
    // a release tarball populates it.
    static std::string selfContainedBundleDir();

    // True when selfContainedBundleDir() names an existing directory — the
    // condition under which bezelc defaults to LinkMode::SelfContained.
    static bool selfContainedBundlePresent();

    // The self-contained link as an argv vector (argv[0] is the bundle's
    // ld.lld), the single definition of that recipe. Pure: it reads no file,
    // so a test can build it against any directory.
    static std::vector<std::string> selfContainedLinkArgs(
        const std::string& objectPath, const std::string& exePath,
        const std::vector<std::string>& extraObjects,
        const std::string& bundleDir);

    // Compiles a single source file identified by path. The file is read, then
    // handed through the phase pipeline. Diagnostics are printed to stderr.
    // When `outputPath` is non-empty and the front-end produces no errors, a
    // native executable is emitted there (object via LLVM + link via clang).
    CompileResult compileFile(const std::string& path,
                              const std::string& outputPath = "");

    // §2.5 / §2.6 (issue #328 inc 3): compile `path` as an importer against the
    // given dependency artifacts. Each dependency's `.bezel.meta` is loaded into
    // a cross-module symbol table BEFORE sema runs (so `import`s and cross-module
    // references resolve and type-check, §2.6 steps 2-3); each dependency's
    // object is linked into the final executable so cross-module calls resolve.
    // With an empty `deps`, behaves exactly like compileFile (the import path is
    // additive — single-module compilation is unaffected).
    CompileResult compileFile(const std::string& path,
                              const std::string& outputPath,
                              const std::vector<Dependency>& deps);

    // Overload with explicit codegen options (e.g., --checked-disposal / §28.2).
    CompileResult compileFile(const std::string& path,
                              const std::string& outputPath,
                              const std::vector<Dependency>& deps,
                              const codegen::CodegenOptions& opts);

    // ---- the two halves of the executable build ---------------------------
    // compileFile(path, out, deps, opts) IS
    //     compileExecutableObject(path, out + ".o", deps, opts)
    //   then linkExecutableObject(out + ".o", out, deps, opts),
    // with the object removed afterwards. Exposing the halves lets a caller that
    // caches build products key each half on its OWN inputs (see
    // tests/support/aot_support.hpp): the emitted object depends on this
    // compiler + `opts` + the source text, while the link additionally depends
    // on the runtime archive and nothing else. Because compileFile is literally
    // their composition, the split path and the shipping path cannot drift.

    // The FRONT-END half: run the full executable-build front-end (§2.6, plus
    // the §33.5 entry-point check) and emit the native object at `objectPath`,
    // performing NO link. An empty `objectPath` runs the front-end only, with no
    // codegen and no entry-point check — the `compileFile(path, "")` shape.
    //
    // §2.8.1 rules 3+5 (#1729, v0.188): when `survivingDepPaths` is non-null,
    // it receives the subset of `deps` whose artifacts the loader actually
    // kept (one per moduleName, after the rule-3 dedup). `compileFile` uses
    // it to filter the dependency list passed to the link step so a
    // diamond-assembly duplicate is not double-linked.
    CompileResult compileExecutableObject(const std::string& path,
                                          const std::string& objectPath,
                                          const std::vector<Dependency>& deps,
                                          const codegen::CodegenOptions& opts,
                                          std::vector<std::string>* survivingDepPaths = nullptr);

    // The LINK half: link `objectPath` (plus each dependency's object) into the
    // executable `exePath` with the project's clang recipe. Prints
    // "bezelc: link error" and returns false on failure.
    bool linkExecutableObject(const std::string& objectPath,
                              const std::string& exePath,
                              const std::vector<Dependency>& deps,
                              const codegen::CodegenOptions& opts);

    // The single definition of the link recipe (see Driver.cpp). `runtimeLibPath`
    // is appended verbatim when non-empty; pass runtimeLibraryPath() for the real
    // link, or a placeholder to obtain a path-independent fingerprint.
    static std::string linkCommandLine(const std::string& objectPath,
                                       const std::string& exePath,
                                       const std::vector<std::string>& extraObjects,
                                       bool sanitizeAddress,
                                       const std::string& runtimeLibPath);

    // The on-disk Bezel runtime archive the link consumes ("" if CMake injected
    // no path). This is the ONLY runtime-derived input to a Bezel build: codegen
    // neither includes a runtime header nor reads the archive.
    static std::string runtimeLibraryPath();

    // The linker the link recipe selects with `-fuse-ld=` ("" = clang's
    // default), fixed at configure time. Part of linkRecipeSignature, so a
    // cache keyed on the recipe separates products of different linkers.
    static std::string programLinker();

    // Every auto-imported stdlib prelude source, concatenated (NUL-separated) —
    // the text injected into every compilation unit. A codegen INPUT, so a cache
    // over emitted objects must key on it; see Driver.cpp for why this is
    // exposed rather than left to the compiler archive's identity to cover.
    static std::string preludeSourceFingerprint();

    // linkCommandLine with its per-invocation paths replaced by placeholders —
    // a stable fingerprint of the recipe for cache keying. Every flag, library,
    // and their order appear verbatim; only the object/executable/runtime PATHS
    // are abstracted (a cache keys on the runtime's content instead).
    static std::string linkRecipeSignature(bool sanitizeAddress);

    // §2.4 / §2.6 (issue #328 inc 3): compile `path` to a native OBJECT at
    // `objectPath` (kept, not linked), with its public-interface metadata
    // embedded in the `.bezel.meta` section (§2.6 step 4). This is the
    // dependency-producing path: a module compiled this way is then passed as a
    // Dependency to an importer's compileFile. Unlike the executable path, no
    // `Main` is required (§33.6: a library has no entry point) and no link runs.
    // `deps` lets a dependency itself import further dependencies (acyclic).
    //
    // `opts` is the build's codegen options and this path DERIVES the library
    // build's from it (fix #4488), overriding exactly two fields:
    //   * `isMainModule` is forced false — §33.6, a library has no entry point;
    //   * `sanitizeAddress` is forced false — it is an executable-build option
    //     that needs the final link to add the ASan runtime, and this path does
    //     not link (main.cpp rejects `-c --sanitize=address`). Leak/double-free
    //     coverage of the dependency survives via the executable's runtime.
    // Everything else is carried through, because both checked modes are
    // per-build choices (§28.2, §22.16) whose instrumentation is *emitted*:
    // a dependency built without it has no checks and no link step can add
    // them. Deriving rather than default-constructing is deliberate — a field
    // added to CodegenOptions later is forwarded here by default.
    CompileResult compileObject(const std::string& path,
                                const std::string& objectPath,
                                const std::vector<Dependency>& deps = {},
                                const codegen::CodegenOptions& opts = {});

private:
    LinkMode linkMode_ = LinkMode::System;
    std::string bundleDir_;
};

} // namespace bezel
