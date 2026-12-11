// fix #10445 (§2.8.3 rule 3, v0.361): a type's LINKER name must carry the
// type's OWN generic arity, so a module's non-generic `Box` and its generic
// `Box<T>` — TWO DISTINCT types under rule 3 — land in DIFFERENT linker
// namespaces.
//
// THE DEFECT (MEASURED on the base, before this fix).
// `Emitter::mangledTypeName` (`src/codegen/LlvmBackend_impl.hpp`) built a
// type's linker-visible symbol name from `moduleName` + `enclosingTypePath` +
// `name`, with NO arity component. So a module declaring ONLY
// `public class Box<T>` and a module declaring ONLY `public class Box` emitted
// BYTE-IDENTICAL symbol sets (measured with `nm` on the two objects):
//
//     bz$eq$M.Box          bz$hash$M.Box        bz$M.Box$Dispose
//     bz$M.Box$DisposeCore                      bz$tostr$M.Box
//     itmap$M.Box          td$M.Box             vt$M.Box
//
// A module declaring BOTH twins therefore emits two definitions of the
// EXTERNAL `bz$M.Box$Dispose` (and two of `vt$M.Box` / `td$M.Box`): the
// linker sees a duplicate-symbol collision. The ENCLOSING types' arities were
// already carried (`TypeSymbol::arityEnclosingPath()`, §11.6 / #3574); the
// type's OWN was the missing half.
//
// THE ORACLE, AND WHY IT IS TWO COMPILATIONS. The twins cannot be DECLARED in
// one module on the base — §11.3's top-level uniqueness check keys on the bare
// name and refuses the pair ("a top-level type named `Box` is already
// declared in this module"). That refusal is the SEMA half of this defect
// (#9567); this file is the CODEGEN half, and the codegen half is what has to
// keep the two apart once the sema half admits them. So the rows below compile
// the two twins in two SEPARATE translation units — each a legal program of
// its own — and compare their LINKER NAMESPACES. Two namespaces that share a
// name are two types in one namespace (the collision); two namespaces that do
// not are the property §2.8.3 rule 3 asks for.
//
// The rows are RED on the base (the two namespaces are IDENTICAL there) and
// GREEN with the fix.
//
// ROW 3 is the IMPORTER side of the same property: the exporter and every
// importer must compute the SAME linker name for an imported generic type
// (§2.8.2 clause 3), so the importer's reference to the exporter's method
// carries the arity component too.
//
// fix #10625 (§2.7 rule 2, v0.361) FLIPPED the first half of ROW 3: the
// importer now MONOMORPHIZES an imported STATIC method locally (as it
// already did for the imported CONSTRUCTOR and for the BARE spelling), so
// the MODULE-QUALIFIED spelling leaves no reference to the exporter's static
// method any more. ROW 3 now witnesses the importer-side reference with the
// TYPE-ALIAS spelling (which does not instantiate the class at the call
// site) and asserts the qualified spelling's new behaviour beside it. The
// row's own claim — the arity component in the shared name, and the two
// sides agreeing on the whole family — is unchanged.
//
// NOT IN SCOPE. The `ts->name`-based families (`bz$Box$Dispose$spec0`,
// `vt$Box$spec0`, the `descReadableMangle` per-instantiation descriptors
// `td$Box_int`) are a DIFFERENT naming scheme: they are InternalLinkage (the
// linker's namespace is not theirs), they are keyed by the per-type
// specialization counter rather than by the type's name, and the twins do not
// share one (the arity-0 twin has no specialized vtable at all). The
// `descReadableMangle` family is not module-qualified either — a different
// defect (two modules' same-named generic types), filed separately.

#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include "driver/Driver.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"

namespace bezel::codegen {
namespace {

using bezel_test::wtScratchDir;

struct TempFile {
    std::string path;
    explicit TempFile(std::string p) : path(std::move(p)) {}
    ~TempFile() { std::remove(path.c_str()); }
};

void writeSource(const std::string& path, const std::string& src) {
    std::ofstream out(path);
    out << src;
}

// One `nm` line: the symbol's KIND letter ("T", "t", "U", "r", "d", …) and its
// NAME. The name is the last whitespace-separated token of the line.
struct NmSym {
    std::string kind;
    std::string name;
};

std::vector<NmSym> nmSymbols(const std::string& objPath) {
    std::vector<NmSym> out;
    std::string cmd = "nm " + objPath + " 2>/dev/null";
    FILE* fp = popen(cmd.c_str(), "r");
    if (!fp) return out;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        std::size_t end = line.find_last_not_of(" \t");
        if (end == std::string::npos) continue;
        std::size_t start = line.find_last_of(" \t", end);
        if (start == std::string::npos) {
            out.push_back(NmSym{"", line});
            continue;
        }
        std::size_t kindEnd = line.find_last_not_of(" \t", start - 1);
        std::string kind;
        if (kindEnd != std::string::npos) {
            std::size_t kindStart = line.find_last_of(" \t", kindEnd);
            if (kindStart == std::string::npos)
                kind = line.substr(0, kindEnd + 1);
            else
                kind = line.substr(kindStart + 1, kindEnd - kindStart);
        }
        out.push_back(NmSym{kind, line.substr(start + 1, end - start)});
    }
    pclose(fp);
    return out;
}

// The names of the symbols whose name contains `needle`.
std::set<std::string> namesWith(const std::vector<NmSym>& syms,
                                 const std::string& needle) {
    std::set<std::string> out;
    for (const NmSym& s : syms)
        if (s.name.find(needle) != std::string::npos) out.insert(s.name);
    return out;
}

// §2.4 / §2.6: `Driver::compileObject` is the dependency-producing shape (it
// embeds the module's public interface in the artifact's `.bezel.meta`
// section). No `Main` is required — §33.6, a library has no entry point.
bool compileToObject(const std::string& srcPath, const std::string& objPath,
                     const std::vector<bezel::Dependency>& deps = {}) {
    bezel::Driver driver;
    bezel::CompileResult r = driver.compileObject(srcPath, objPath, deps);
    return r.success;
}

// The two twins of the issue, each a legal program of its own.
const char* kGenericTwin =
    "module M; "
    "class Box<T> "
    "  destructor end destructor; "
    "end Box; ";

const char* kNonGenericTwin =
    "module M; "
    "class Box "
    "  destructor end destructor; "
    "end Box; ";

// The same twins with a use that constructs a `Box`. Object emission runs
// GlobalDCE (#10516), so a non-public type's internal descriptors (`vt$`,
// `td$`, `itmap$`) and helpers (`bz$eq$`, `bz$hash$`, `bz$tostr$`) reach the
// object only when the module references them; the issue's twins above
// construct nothing and keep only `bz$<cls>$Dispose` / `$DisposeCore`.
const char* kGenericTwinLive =
    "module M; "
    "class Box<T> "
    "  destructor end destructor; "
    "end Box; "
    "public class Use public static method Make() "
    "  using var b := new Box<int>(); "
    "end Make; end Use; ";

const char* kNonGenericTwinLive =
    "module M; "
    "class Box "
    "  destructor end destructor; "
    "end Box; "
    "public class Use public static method Make() "
    "  using var b := new Box(); "
    "end Make; end Use; ";

}  // namespace
}  // namespace bezel::codegen

// §2.8.3 rule 3 (v0.361): the two twins' LINKER NAMESPACES must be disjoint.
//
// RED on the base: the generic-only module's `M.Box` symbol set and the
// non-generic-only module's are BYTE-IDENTICAL (measured), so every name in
// one is also in the other — one namespace holding two types.
BEZEL_TEST(mangled_generic_arity_import_10445,
           twin_types_land_in_different_linker_namespaces) {
    using namespace bezel::codegen;

    auto dir = wtScratchDir("wt-10445");
    std::string stem = unique_stem("bezel_10445_");
    TempFile genSrc((dir / (stem + "_gen.bzl")).string());
    TempFile genObj((dir / (stem + "_gen.o")).string());
    TempFile nonSrc((dir / (stem + "_nongen.bzl")).string());
    TempFile nonObj((dir / (stem + "_nongen.o")).string());

    writeSource(genSrc.path, kGenericTwin);
    writeSource(nonSrc.path, kNonGenericTwin);

    BEZEL_EXPECT_TRUE(compileToObject(genSrc.path, genObj.path));
    BEZEL_EXPECT_TRUE(compileToObject(nonSrc.path, nonObj.path));

    std::set<std::string> gen = namesWith(nmSymbols(genObj.path), "M.Box");
    std::set<std::string> non = namesWith(nmSymbols(nonObj.path), "M.Box");
    BEZEL_EXPECT_TRUE(!gen.empty());
    BEZEL_EXPECT_TRUE(!non.empty());

    std::vector<std::string> shared;
    for (const std::string& s : gen)
        if (non.count(s)) shared.push_back(s);
    if (!shared.empty()) {
        std::cout << "    link namespace shared by the two twins:";
        for (const std::string& s : shared) std::cout << " " << s;
        std::cout << "\n";
    }
    BEZEL_EXPECT_TRUE(shared.empty());
}

// §2.8.3 rule 3 (v0.361): the GENERIC twin's linker name carries its own
// arity ("M.Box.1" beside "M.Box"), and the NON-generic twin's pinned names
// are UNMOVED. (A generic-only program's names DO move: the coordinator ruling
// on #10445 waives the issue's second constraint, https://github.com/s8lap/bezel-lang/issues/10445#issuecomment-7537393641.)
//
// RED on the base: the generic twin's names carry no arity component.
BEZEL_TEST(mangled_generic_arity_import_10445,
           generic_twin_linker_name_carries_its_own_arity) {
    using namespace bezel::codegen;

    auto dir = wtScratchDir("wt-10445");
    std::string stem = unique_stem("bezel_10445_");
    TempFile genSrc((dir / (stem + "_gen.bzl")).string());
    TempFile genObj((dir / (stem + "_gen.o")).string());
    TempFile nonSrc((dir / (stem + "_nongen.bzl")).string());
    TempFile nonObj((dir / (stem + "_nongen.o")).string());

    writeSource(genSrc.path, kGenericTwin);
    writeSource(nonSrc.path, kNonGenericTwin);

    BEZEL_EXPECT_TRUE(compileToObject(genSrc.path, genObj.path));
    BEZEL_EXPECT_TRUE(compileToObject(nonSrc.path, nonObj.path));

    std::set<std::string> gen = namesWith(nmSymbols(genObj.path), "M.Box");
    std::set<std::string> non = namesWith(nmSymbols(nonObj.path), "M.Box");
    BEZEL_EXPECT_TRUE(!gen.empty());
    BEZEL_EXPECT_TRUE(!non.empty());

    // Every symbol the GENERIC twin emits under its type's name carries the
    // ".<arity>" component — including the families the issue lists:
    // `bz$<cls>$Dispose`, `bz$<cls>$DisposeCore`, `bz$eq$<cls>`,
    // `bz$hash$<cls>`, `bz$tostr$<cls>`, `vt$<cls>`, `td$<cls>`,
    // `itmap$<cls>`.
    for (const std::string& s : gen) {
        if (s.find("M.Box.1") == std::string::npos) {
            std::cout << "    generic twin symbol without the arity component: "
                      << s << "\n";
        }
        BEZEL_EXPECT_TRUE(s.find("M.Box.1") != std::string::npos);
    }

    // The NON-generic twin keeps its pinned spelling — no arity component,
    // and the same names the base emits.
    for (const std::string& s : non) {
        BEZEL_EXPECT_TRUE(s.find("M.Box") != std::string::npos);
        BEZEL_EXPECT_TRUE(s.find("M.Box.1") == std::string::npos);
    }
    BEZEL_EXPECT_TRUE(non.count("bz$M.Box$Dispose") == 1);

    // #10516: the descriptor families are emitted only where referenced, so
    // their spellings are pinned on the twins that construct a `Box`.
    TempFile genLiveSrc((dir / (stem + "_gen_live.bzl")).string());
    TempFile genLiveObj((dir / (stem + "_gen_live.o")).string());
    TempFile nonLiveSrc((dir / (stem + "_nongen_live.bzl")).string());
    TempFile nonLiveObj((dir / (stem + "_nongen_live.o")).string());
    writeSource(genLiveSrc.path, kGenericTwinLive);
    writeSource(nonLiveSrc.path, kNonGenericTwinLive);
    BEZEL_EXPECT_TRUE(compileToObject(genLiveSrc.path, genLiveObj.path));
    BEZEL_EXPECT_TRUE(compileToObject(nonLiveSrc.path, nonLiveObj.path));
    std::set<std::string> genLive =
        namesWith(nmSymbols(genLiveObj.path), "M.Box");
    std::set<std::string> nonLive =
        namesWith(nmSymbols(nonLiveObj.path), "M.Box");
    for (const std::string& s : genLive) {
        if (s.find("M.Box.1") == std::string::npos) {
            std::cout << "    generic twin symbol without the arity component: "
                      << s << "\n";
        }
        BEZEL_EXPECT_TRUE(s.find("M.Box.1") != std::string::npos);
    }
    BEZEL_EXPECT_TRUE(genLive.count("itmap$M.Box.1") == 1);
    BEZEL_EXPECT_TRUE(genLive.count("bz$eq$M.Box.1") == 1);
    for (const std::string& s : nonLive)
        BEZEL_EXPECT_TRUE(s.find("M.Box.1") == std::string::npos);
    BEZEL_EXPECT_TRUE(nonLive.count("vt$M.Box") == 1);
    BEZEL_EXPECT_TRUE(nonLive.count("td$M.Box") == 1);
    BEZEL_EXPECT_TRUE(nonLive.count("itmap$M.Box") == 1);
    BEZEL_EXPECT_TRUE(nonLive.count("bz$M.Box$Dispose") == 1);
}

// §2.8.2 clause 3 / §2.8.3 rule 3 (v0.361): the IMPORTER side. The exporter
// and every importer compute the same linker name for an imported generic
// type, so the importer's reference to the exporter's method carries the arity
// component too — and every name the importer leaves undefined for the
// exporter's type is DEFINED by the exporter (the two sides agree).
//
// RED on the base: the shared name carries no arity component.
//
// fix #10625 (§2.7 rule 2, v0.361) FLIPPED the first half of this row, and
// the row now says so:
//
//   * PRE-#10625, the importer left an UNDEFINED reference to the exporter's
//     STATIC method (`bz$Lib.Box.1$Val`) — the static method was the one
//     member the importer did not reconstruct, because the MODULE-QUALIFIED
//     spelling did not install the class substitution at the call site.
//   * POST-#10625, the importer MONOMORPHIZES that static method locally —
//     exactly as it already did for the imported CONSTRUCTOR
//     (`new Lib.Box<int>(…)`) and for the BARE spelling `Box<int>.Val()`.
//     §2.7 rule 2: the qualified spelling and the bare one name the SAME
//     entity, so they cannot differ in where that entity's code is
//     instantiated.
//
// So the importer-side reference is now witnessed by the TYPE-ALIAS spelling
// (`type B := Lib.Box<int>; B.Val();`), which does NOT instantiate the class
// at the call site — the alias carries no type arguments of its own — and
// THAT reference carries the arity component too, which is what this row
// decides. The MODULE-QUALIFIED spelling is asserted to NOT leave the
// reference any more, and NOT to collide with the exporter's namespace.
BEZEL_TEST(mangled_generic_arity_import_10445,
           imported_generic_type_references_the_arity_keyed_exporter_name) {
    using namespace bezel::codegen;

    auto dir = wtScratchDir("wt-10445");
    std::string stem = unique_stem("bezel_10445_");
    TempFile libSrc((dir / (stem + "_lib.bzl")).string());
    TempFile libObj((dir / (stem + "_lib.o")).string());
    TempFile appSrc((dir / (stem + "_app.bzl")).string());
    TempFile appObj((dir / (stem + "_app.o")).string());
    TempFile aliasSrc((dir / (stem + "_alias.bzl")).string());
    TempFile aliasObj((dir / (stem + "_alias.o")).string());

    writeSource(libSrc.path,
        "module Lib; "
        "public class Box<T> "
        "  public static method Val(): int return 5; end Val; "
        "  destructor end destructor; "
        "end Box; ");
    writeSource(appSrc.path,
        "module App; "
        "import Lib; "
        "class Main "
        "  public static method Main(): int return Lib.Box<int>.Val(); end Main; "
        "end Main; ");
    writeSource(aliasSrc.path,
        "module App; "
        "import Lib; "
        "type B := Lib.Box<int>; "
        "class Main "
        "  public static method Main(): int return B.Val(); end Main; "
        "end Main; ");

    BEZEL_EXPECT_TRUE(compileToObject(libSrc.path, libObj.path));

    std::vector<bezel::Dependency> deps;
    deps.push_back(bezel::Dependency{libObj.path, libObj.path});
    BEZEL_EXPECT_TRUE(compileToObject(appSrc.path, appObj.path, deps));
    BEZEL_EXPECT_TRUE(compileToObject(aliasSrc.path, aliasObj.path, deps));

    std::vector<NmSym> libSyms = nmSymbols(libObj.path);
    std::vector<NmSym> appSyms = nmSymbols(appObj.path);
    std::vector<NmSym> aliasSyms = nmSymbols(aliasObj.path);

    std::set<std::string> libDefined;
    for (const NmSym& s : libSyms)
        if (s.kind != "U") libDefined.insert(s.name);

    // The exporter DEFINES the arity-keyed name ...
    BEZEL_EXPECT_TRUE(libDefined.count("bz$Lib.Box.1$Val") == 1);
    // ... and the importer that crosses the boundary BY NAME REFERENCES the
    // very same name (the TYPE-ALIAS spelling, above).
    bool aliasReferences = false;
    for (const NmSym& s : aliasSyms)
        if (s.kind == "U" && s.name == "bz$Lib.Box.1$Val") aliasReferences = true;
    BEZEL_EXPECT_TRUE(aliasReferences);

    // fix #10625 (§2.7 rule 2, v0.361): the MODULE-QUALIFIED spelling leaves
    // NO reference to the exporter's static method any more — the importer
    // MONOMORPHIZES it locally, as the BARE spelling and the CONSTRUCTOR
    // spelling always did.
    bool appReferences = false;
    for (const NmSym& s : appSyms)
        if (s.kind == "U" && s.name == "bz$Lib.Box.1$Val") appReferences = true;
    BEZEL_EXPECT_FALSE(appReferences);
    // ... and it does not COLLIDE with the exporter's namespace either: the
    // two artifacts stay in different linker namespaces for the one type
    // (§2.8.3 rule 3).
    for (const NmSym& s : appSyms)
        if (s.kind != "U")
            BEZEL_EXPECT_TRUE(s.name != "bz$Lib.Box.1$Val");

    // §2.8.2 clause 3: every name the importer leaves undefined for the
    // exporter's generic type is DEFINED by the exporter — the two sides
    // agree on the whole family, not just on one method.
    for (const std::vector<NmSym>* syms : {&appSyms, &aliasSyms}) {
        for (const NmSym& s : *syms) {
            if (s.kind != "U") continue;
            if (s.name.find("Lib.Box") == std::string::npos) continue;
            if (libDefined.count(s.name) == 0) {
                std::cout << "    importer references an undefined exporter "
                             "name: " << s.name << "\n";
            }
            BEZEL_EXPECT_TRUE(libDefined.count(s.name) == 1);
        }
    }
}
