// Regression test for issue #10516: object emission runs GlobalDCE, so the
// runtime helpers the Emitter's setup defines in EVERY module (the
// `bz$primhash$<T>` / `bz$primtostr$<T>` / `bz$vbtostr$<T>` ... thunks,
// `internal` or `linkonce_odr`) are not lowered into a program that never
// references them.
//
// Base (r30-c1 @ 1ca172d17): `emitObjectFile` lowered the module as built, so
// the empty program's object carried all ~116 helpers, `bz$primhash$ushort`
// and `bz$vbtostr$Guid` among them (MEASURED: `nm` lists both as local `t`
// symbols), and every compile paid to lower them.
//
// The same row pins the two ROOTS an over-eager DCE would lose: `main` (the
// executable's entry, externally visible) and the `.bezel.meta` section, whose
// global nothing references and which survives only through `llvm.used`
// (§2.6 step 4: an artifact carries its public interface; §2.8.4 rule 1: an
// executable artifact records its kind there too).

#include "module/ModuleLoader.hpp"
#include "support/aot_harness.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include "llvm/Object/Binary.h"
#include "llvm/Object/ObjectFile.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/MemoryBuffer.h"

#include <set>
#include <string>

namespace {

// Every symbol name in the object at `path` (defined or not, any binding).
// Empty when the file cannot be read as an object.
std::set<std::string> objectSymbolNames(const std::string& path) {
    std::set<std::string> out;
    auto bufOrErr = llvm::MemoryBuffer::getFile(path);
    if (!bufOrErr) return out;
    auto binOrErr = llvm::object::createBinary((*bufOrErr)->getMemBufferRef());
    if (!binOrErr) {
        llvm::consumeError(binOrErr.takeError());
        return out;
    }
    auto* obj = llvm::dyn_cast<llvm::object::ObjectFile>(binOrErr->get());
    if (!obj) return out;
    for (const llvm::object::SymbolRef& sym : obj->symbols()) {
        auto nameOrErr = sym.getName();
        if (!nameOrErr) {
            llvm::consumeError(nameOrErr.takeError());
            continue;
        }
        out.insert(nameOrErr->str());
    }
    return out;
}

}  // namespace

BEZEL_TEST(global_dce_unreferenced_helpers_10516,
           empty_program_object_drops_unreferenced_helpers_keeps_main_and_meta) {
    namespace ad = bezel::test::aot_detail;
    ad::WorkDir wd{ad::makeWorkDir()};
    BEZEL_EXPECT_FALSE(wd.path.empty());
    if (wd.path.empty()) return;
    const std::string src = wd.path + "/empty.bzl";
    const std::string obj = wd.path + "/empty.o";
    BEZEL_EXPECT_TRUE(ad::writeSource(src,
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "  end Main;\n"
        "end Program;\n"));
    const ad::CompileStatus st = ad::forkedCompileObject(
        src, obj, bezel::codegen::CodegenOptions{}, wd.path + "/cc.err");
    BEZEL_EXPECT_TRUE(st.outcome == ad::CompileOutcome::Ok);
    if (st.outcome != ad::CompileOutcome::Ok) return;

    const std::set<std::string> syms = objectSymbolNames(obj);
    // Non-vacuity: the object was read and carries the entry point.
    BEZEL_EXPECT_TRUE(syms.count("main") == 1);
    // The fix: helpers the program never references are not emitted.
    BEZEL_EXPECT_TRUE(syms.count("bz$primhash$ushort") == 0);
    BEZEL_EXPECT_TRUE(syms.count("bz$vbtostr$Guid") == 0);
    BEZEL_EXPECT_TRUE(syms.count("bz$primeq$decimal") == 0);
    // The `llvm.used` root: the interface section survives DCE.
    auto meta = bezel::module::readMetadataSection(obj);
    BEZEL_EXPECT_TRUE(meta.has_value());
    BEZEL_EXPECT_TRUE(meta.has_value() && !meta->empty());
}
