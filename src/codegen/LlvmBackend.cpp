#include "codegen/LlvmBackend.hpp"
#include "codegen/LlvmBackend_impl.hpp"

#include "llvm/IR/Function.h"
#include "llvm/IR/LegacyPassManager.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/IR/Verifier.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Config/llvm-config.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/CodeGen.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/Transforms/IPO/GlobalDCE.h"
#include "llvm/Transforms/Instrumentation/AddressSanitizer.h"

namespace bezel::codegen {

// The Emitter class is declared in LlvmBackend_impl.hpp; its method
// definitions live in the sibling LlvmBackend_*.cpp translation units. This
// file holds the public entry points.

// fix #4593 (spec §7.2, v0.306): the ONE host TargetMachine both the emitter's
// layout queries and the object emitter derive from. Created once, on first
// use; null when the host target is unavailable (in which case the module keeps
// the empty DataLayout and emitObjectFile reports the lookup failure, exactly
// as before this fix).
//
// The CONFIGURATION is the single source of truth (createHostTargetMachine);
// the shared instance answers layout queries only. Object emission builds a
// FRESH machine from the same configuration on every call — see emitObjectFile
// for why a machine must not be reused across emissions.
static std::unique_ptr<llvm::TargetMachine> createHostTargetMachine() {
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmPrinter();
    llvm::Triple triple(llvm::sys::getDefaultTargetTriple());
    std::string err;
    // LLVM 22+ dropped the string-triple overload; the dev build uses Fedora
    // 45's LLVM 23 and the static release still builds with Alpine's LLVM 21.
#if LLVM_VERSION_MAJOR >= 22
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple, err);
#else
    const llvm::Target* target =
        llvm::TargetRegistry::lookupTarget(triple.str(), err);
#endif
    if (!target) return std::unique_ptr<llvm::TargetMachine>{};
    llvm::TargetOptions opts;
    // fix #7737: a default-constructed TargetOptions leaves UseInitArray off,
    // so the backend lowers `llvm.global_ctors` into the legacy `.ctors`
    // section — which the AOT link (LLD + glibc crt) never runs. Every module
    // constructor this compiler emits (`bz$trackStringDeaths`, per §28.9's
    // runtime-managed lifetime; ASan's `asan.module_ctor`, which registers the
    // generated globals) was therefore dead code, and `main` ran first. Use
    // `.init_array`, which glibc runs before `main` (and which clang itself
    // uses for every ELF target, so the runtime's own C++ TUs already do).
    opts.UseInitArray = true;
    return std::unique_ptr<llvm::TargetMachine>(target->createTargetMachine(
        triple, "generic", "", opts, llvm::Reloc::PIC_));
}

static llvm::TargetMachine* hostTargetMachine() {
    static std::unique_ptr<llvm::TargetMachine> tm = createHostTargetMachine();
    return tm.get();
}

void setHostTargetLayout(llvm::Module& module) {
    llvm::TargetMachine* tm = hostTargetMachine();
    if (!tm) return;
    module.setTargetTriple(tm->getTargetTriple());
    module.setDataLayout(tm->createDataLayout());
}

std::unique_ptr<llvm::Module> emitModule(const ast::SourceFile& src,
                                         sema::SemaContext& ctx,
                                         llvm::LLVMContext& llvmCtx,
                                         const CodegenOptions& opts) {
    // Codegen works off the SemaContext symbol table (each symbol points at
    // its AST decl), so the SourceFile root isn't needed directly; the
    // parameter is kept for API stability / future use.
    (void)src;
    auto m = Emitter(ctx, llvmCtx, opts).run();
    if (m && std::getenv("BEZEL_DUMP_IR")) m->print(llvm::errs(), nullptr);
    return m;
}

// fix #10219 (§28.9, §12.1, §8.6, v0.361): the module's entry in
// the PROGRAM-WIDE vtable index.
//
// The Emitter names every vtable it defines in the `bz.vtables` named
// metadata (finalizeVtableTable). After dead-global elimination this pass
// collects the ones that are still defined into one internal array of
// pointers, `bz$vtable$index`, placed in the `bz_vtables` section. The linker
// concatenates that section over every object of the program and defines
// `__start_bz_vtables` / `__stop_bz_vtables`, so the runtime can answer "is
// this word a vtable of ANY module" (bz_box_release_guarded in
// src/runtime/bezel_runtime_refcounting.cpp) -- the question a module's own
// `bz$vtable$table` cannot answer for a class or a record a later module
// defines.
//
// It is an INDEX of the vtables, not the vtables: they stay where the target
// puts read-only relocated data (RELRO), and their IR is unchanged. It runs
// AFTER GlobalDCE and reads metadata, which does not keep a global alive, so
// it pins nothing #10516 removes. ELF only (the section bounds are an ELF
// linker convention); elsewhere, and in the in-process JIT, there is no
// index and the runtime falls back to the module table.
namespace {
struct VtableIndexPass : llvm::PassInfoMixin<VtableIndexPass> {
    llvm::PreservedAnalyses run(llvm::Module& m,
                                llvm::ModuleAnalysisManager&) {
        llvm::NamedMDNode* named = m.getNamedMetadata("bz.vtables");
        if (!named) return llvm::PreservedAnalyses::all();
        std::vector<llvm::Constant*> live;
        for (const llvm::MDNode* n : named->operands()) {
            if (!n || n->getNumOperands() != 1) continue;
            // A vtable GlobalDCE dropped leaves a null operand behind.
            auto* vm = llvm::dyn_cast_or_null<llvm::ValueAsMetadata>(
                n->getOperand(0).get());
            if (!vm) continue;
            auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(vm->getValue());
            if (gv && !gv->isDeclaration()) live.push_back(gv);
        }
        m.eraseNamedMetadata(named);
        if (live.empty() ||
            !llvm::Triple(m.getTargetTriple()).isOSBinFormatELF())
            return llvm::PreservedAnalyses::none();
        auto* ptrTy = llvm::PointerType::getUnqual(m.getContext());
        auto* arrTy = llvm::ArrayType::get(ptrTy, live.size());
        auto* index = new llvm::GlobalVariable(
            m, arrTy, /*isConstant=*/true, llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(arrTy, live), "bz$vtable$index");
        index->setSection("bz_vtables");
        index->setAlignment(llvm::Align(8));
        return llvm::PreservedAnalyses::none();
    }
};
}  // namespace

bool emitObjectFile(llvm::Module& module, const std::string& objectPath,
                    std::string& error, bool sanitizeAddress) {
    // #506: verify the module before any file I/O or codegen pass runs. A
    // malformed module must not produce a (broken) object file; the driver
    // interprets a false return as a codegen error and stops the pipeline
    // (no link, non-zero exit). This is the AOT-path gate — the JIT path
    // (codegen_support.hpp::runJit) calls emitModule directly and does not
    // go through here, so it is not affected.
    if (llvm::verifyModule(module, &llvm::errs())) {
        error = "IR verification failed (malformed IR emitted; "
                "see report above)";
        return false;
    }

    // fix #4593 (spec §7.2, v0.306): one shared host TargetMachine, so the layout
    // the emitter measured its byte counts against IS the layout this pass
    // lowers `alloca`/GEP with. Re-stamping is idempotent for an Emitter-built
    // module (which stamps itself at construction) and is still required for a
    // module that came from anywhere else.
    //
    // OBJECT REPRODUCIBILITY: the machine that EMITS is a fresh one per call,
    // built from the same configuration as the shared layout machine (so its
    // DataLayout is the one the emitter measured against; checked below). A
    // TargetMachine is not stateless across emissions: its ELF object-file
    // lowering (TargetLoweringObjectFileELF) records every `llvm.used` global
    // of each module it emits in a set of GlobalObject POINTERS that is never
    // cleared. Reusing one machine therefore let a later module's global that
    // happened to be allocated at a freed earlier global's address inherit
    // SHF_GNU_RETAIN and a unique section — so the same program's object
    // depended on the process's allocation history (the AOT test harness forks
    // every compile from a parent that has emitted other objects in-process).
    // A fresh machine starts with an empty set: the object is a function of
    // the module alone.
    if (!hostTargetMachine()) {
        error = "could not create a target machine for the host triple '" +
                llvm::sys::getDefaultTargetTriple() + "'";
        return false;
    }
    setHostTargetLayout(module);
    std::unique_ptr<llvm::TargetMachine> tmOwner = createHostTargetMachine();
    llvm::TargetMachine* tm = tmOwner.get();
    if (!tm || tm->createDataLayout() != module.getDataLayout()) {
        error = "could not create an object-emission target machine matching "
                "the host layout for '" +
                llvm::sys::getDefaultTargetTriple() + "'";
        return false;
    }

    // fix #10516 (§2.8.4 rule 5, v0.361): drop every unreferenced DISCARDABLE
    // definition before lowering. The Emitter's setup defines the same ~116
    // helpers in every module (the `bz$extostr$` / `bz$primtostr$` /
    // `bz$vbeq$` / `bz$boxhash$` ... thunks, `internal` or `linkonce_odr`),
    // most of which no program references, and the backend lowered all of
    // them on every compile: about 70% of codegen time and a third of a test's
    // whole compile-and-link, re-paid by every program.
    //
    // GlobalDCE only removes what is discardable AND unreachable from a root.
    // The roots are every externally visible definition (a library's public
    // surface, which an importer's object references by symbol), `main`, the
    // appending arrays (`llvm.global_ctors`) and `llvm.used` — which pins the
    // otherwise unreferenced `.bezel.meta` interface global
    // (ModuleMetadataBuilder's pinInLlvmUsed), so an artifact's §2.6 step 4
    // metadata survives. It never internalizes: linkage is unchanged.
    //
    // §2.8.4 rule 5 ("one copy per process") holds because a `linkonce_odr`
    // definition is one that EVERY module referencing it defines for itself
    // (the shared generic-instantiation statics, the builtin descriptors, the
    // `bz$mref$` / `bz$qref$` forwarders), so the linker still folds the
    // surviving copies to one address; a module that does not reference one
    // contributes no copy and loses nothing. Runs before the ASan pass below,
    // so ASan instruments only what is emitted.
    //
    // One pass manager serves both passes; the analysis-manager scaffolding is
    // what the new pass manager needs to run any module pass (GlobalDCE drops
    // the cached function analyses of the functions it deletes).
    llvm::LoopAnalysisManager lam;
    llvm::FunctionAnalysisManager fam;
    llvm::CGSCCAnalysisManager cgam;
    llvm::ModuleAnalysisManager mam;
    llvm::PassBuilder pb(tm);
    pb.registerModuleAnalyses(mam);
    pb.registerCGSCCAnalyses(cgam);
    pb.registerFunctionAnalyses(fam);
    pb.registerLoopAnalyses(lam);
    pb.crossRegisterProxies(lam, fam, cgam, mam);
    llvm::ModulePassManager mpm;
    mpm.addPass(llvm::GlobalDCEPass());
    // fix #10219: after the dead vtables are gone, index the live ones.
    mpm.addPass(VtableIndexPass());

    // JIT→AOT test-harness migration §2 (memory net): when requested, run LLVM's
    // AddressSanitizerPass over the generated module so the emitted machine code
    // carries shadow checks on its loads/stores. This closes the WS2 gap: an
    // ASan-instrumented *runtime* + AOT link already catches allocator events
    // (leaks via LSan, double-frees via the free() interceptor), but a
    // use-after-free / out-of-bounds *read* performed by a *generated* load
    // slips because no shadow check is inserted at bezelc's own loads. Guarded so
    // the default AOT path does not instrument: with sanitizeAddress==false the
    // pass is not added.
    //
    // The linked executable must be built with `-fsanitize=address` so the ASan
    // runtime (defining `__asan_report_*` / `asan.module_ctor`) is present; the
    // driver's executable path adds that flag when this option is set.
    if (sanitizeAddress) {
        // (1) The AddressSanitizerPass only instruments functions carrying the
        // `sanitize_address` fn-attr (Clang sets it under -fsanitize=address);
        // tag every defined function bezelc emitted.
        for (llvm::Function& fn : module)
            if (!fn.isDeclaration())
                fn.addFnAttr(llvm::Attribute::SanitizeAddress);

        // (2) Run the module-level AddressSanitizerPass via the new PassManager.
        // In LLVM's new PM (14+) a single module pass, AddressSanitizerPass,
        // subsumes the old split of ModuleAddressSanitizer + the per-function
        // AddressSanitizer legacy passes: it inserts `asan.module_ctor`/globals
        // instrumentation at module scope and the per-function load/store shadow
        // checks in one run over the module.
        mpm.addPass(llvm::AddressSanitizerPass(llvm::AddressSanitizerOptions{}));
    }
    mpm.run(module, mam);

    std::error_code ec;
    llvm::raw_fd_ostream os(objectPath, ec, llvm::sys::fs::OF_None);
    if (ec) {
        error = "could not open '" + objectPath + "': " + ec.message();
        return false;
    }

    llvm::legacy::PassManager pm;
    if (tm->addPassesToEmitFile(pm, os, nullptr,
                                llvm::CodeGenFileType::ObjectFile)) {
        error = "target cannot emit an object file";
        return false;
    }
    pm.run(module);
    os.flush();
    return true;
}

}  // namespace bezel::codegen
