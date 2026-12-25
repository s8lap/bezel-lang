// Emitter: driving a module's lowering, and the bodies of its members.
// Belongs here: declaring functions and externs, constructors and construction,
// contract clauses, generic member functions, static fields and their initialisation.

#include "codegen/LlvmBackend_impl.hpp"
#include "sema/WithFamily.hpp"  // fix #11371 (round 3): isBuiltinRecordWithComponents — §8.5's built-in record family
#include "codegen/EnumeratorDispatch.hpp"
#include "codegen/InterfaceVariance.hpp"
#include "codegen/ErasedBodyUse.hpp"  // fix #11040: what each member's body compiled with no binding uses
#include "codegen/OwningReturnFaces.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/SymbolQueries.hpp"
#include "codegen/TypeIdentity.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "codegen/WitnessResolver.hpp"
#include "sema/MemberSignatureKey.hpp"  // fix #10630: the ONE member SIGNATURE KEY (§22.6 overload identity) that keys a linkage symbol
#include "sema/GenericParams.hpp"  // fix #3143: the ONE both-sources generic-param walk (§14.1/§12.9/§2.5)

#include "common/OwnershipFacts.hpp"  // #1414 stage 4: shared ownership-facts core
#include "sema/ConstFold.hpp"
#include "sema/EnumValues.hpp"
#include "sema/ImportedConstant.hpp"
#include "sema/RefParamStoreSummary.hpp"  // fix-forward #9457: the narrow cross-module channel for the callee-side store discipline
#include "sema/TypeSpelling.hpp"
#include "sema/TypeResolution.hpp"  // #2069: sema::typeArgRuntimeReified (strict oracle)
#include <llvm/Support/SaveAndRestore.h>

// §4.4 fix #521: decimal compile-time literal parser (defined in bezel_runtime.cpp).
// fix #2273: the declaration must carry the real 4-parameter signature — the
// former 2-parameter spelling made every call here pass uninitialised registers
// as the OverflowException/FormatException vtables, so any literal the parser
// rejects would have called bz_set_exc on a garbage pointer.  Both vtables are
// null at compile time (no exception objects exist yet); the parse simply
// leaves the struct zeroed, and sema's decimalLiteralOutOfRange has already
// reported an out-of-range literal as a compile error.
extern "C" void bz_decimal_parse_cstr(const char* s, void* out,
                                      void* ove_vtable, void* fe_vtable);

namespace bezel::codegen {

using sema::memberSignatureKeySuffix;
using sema::SignatureParam;

// #1309 / §22.13: the constant-literal initializer shapes that constInitForExpr
// can fold into an LLVM Constant for a static field's backing global. Factored
// out of the (previously triplicated) inline dynamic_cast checklist so the
// mutable-vs-readonly bake decision stays consistent across every call site
// (declareStatics, needsRuntimeFieldInit, the sfinit field loop, and
// isSfinitStoredStaticField).
static bool isConstantLiteralStaticInit(const ast::Expr* e) {
    if (!e) return false;
    return dynamic_cast<const ast::IntLiteralExpr*>(e) ||
           dynamic_cast<const ast::BoolLiteralExpr*>(e) ||
           dynamic_cast<const ast::FloatLiteralExpr*>(e) ||
           dynamic_cast<const ast::StringLiteralExpr*>(e) ||
           dynamic_cast<const ast::VerbatimStringExpr*>(e);
}

// #1309 / §22.13: a static field is MUTABLE unless its modifiers include
// `readonly` (a `const` member is a different symbol kind — ConstMemberSymbol —
// and never reaches this path). Only a `readonly` static may have its literal
// initializer baked into the global at compile time: a forward reference from an
// earlier `static readonly` initializer is a compile error (§22.13), so baking
// is sound there. A MUTABLE static must initialize at runtime in textual
// declaration order — otherwise an earlier initializer that reads it would
// silently observe the baked value instead of the not-yet-initialized state the
// partial-state guard exists to protect (§22.13: "Partially-initialized statics
// are never observable").
static bool isReadonlyStaticField(const sema::FieldSymbol* fs) {
    if (!fs) return false;
    for (auto mod : fs->modifiers)
        if (mod == "readonly") return true;
    return false;
}

// #1309 / §22.13: true iff a static field's initializer is baked at compile time
// into its backing global (constInitForExpr) and so needs NO runtime store in the
// textual-order sfinit. Baked iff the initializer is a constant literal AND the
// field is readonly; a mutable static is always runtime-initialized.
static bool isBakedStaticFieldInit(const sema::FieldSymbol* fs,
                                   const ast::Expr* e) {
    return isConstantLiteralStaticInit(e) && isReadonlyStaticField(fs);
}

// fix #2899 (#1309 / §22.13): `constInitForExpr`'s INTEGER arms build their
// llvm::Constant directly against the requested type, which asserts inside LLVM
// when that type is not an integer; every other arm builds its own type and so
// is caught by a caller's `getType() == ty` comparison afterwards. A caller that
// did not itself derive `ty` from the very declaration it is folding must
// therefore check this one shape agreement first. (Sema already guarantees it —
// the initializer typechecked against the field's declared type — so this is a
// belt-and-braces guard that keeps a future divergence a missed bake rather than
// a compiler crash.)
static bool constInitShapeFits(const ast::Expr* e, llvm::Type* ty) {
    if (dynamic_cast<const ast::IntLiteralExpr*>(e) ||
        dynamic_cast<const ast::BoolLiteralExpr*>(e))
        return ty != nullptr && ty->isIntegerTy();
    return true;
}

// fix #10630 (§22.6 / §2.8.3 rule 4, v0.361): the SIGNATURE KEY INPUT of a
// member — its parameters, each with its modifier (§22.3) and its resolved
// type.
//
// The resolved type is read the way the module metadata builder reads it
// (`ModuleMetadataBuilder::convertParam`): the symbol's `resolvedDeclType`
// when it is there, else the resolution of the DECLARATION's own type node.
// The two are the same type — the builder resolves the very same node
// (`convertAstType` → `ctx.resolvedType`) — so the key this builds is the key
// the wire carries, and the importer's reconstruction of it (a field-for-field
// copy of that MetaType) renders the same text.
static std::vector<SignatureParam> signatureParamsOf(
    const std::vector<sema::Symbol*>& params, const sema::SemaContext& ctx) {
    std::vector<SignatureParam> out;
    out.reserve(params.size());
    for (sema::Symbol* p : params) {
        const auto* ps = dynamic_cast<const sema::ParameterSymbol*>(p);
        SignatureParam sp;
        if (!ps) {
            out.push_back(sp);
            continue;
        }
        sp.modifier = ps->modifier;
        sp.type = ps->resolvedDeclType;
        if (!sp.type && ps->declType)
            sp.type = ctx.resolvedType(*ps->declType);
        out.push_back(sp);
    }
    return out;
}

// fix #10630 (§22.6 / §2.8.3 rule 4, v0.361): the LINKAGE NAME of a
// constructor. A constructor is an OVERLOADABLE member (§22.6: the candidate
// set is decided by arity and parameter types), and the plain
// `bz$<Class>$ctor` name cannot say WHICH overload it is — the exporter used
// to let LLVM's uniquifier separate the same-named constructors by a suffix
// assigned in DEFINITION ORDER, which the importer (which sees only the
// EXPORTED surface) could not reproduce, so an imported `new T(args)` could
// reach a DIFFERENT constructor's body. The signature key says which overload
// the symbol IS.
static std::string ctorLinkageName(const std::string& cls,
                                    const std::vector<sema::Symbol*>& params,
                                    const sema::SemaContext& ctx) {
    return "bz$" + cls + "$ctor" +
           memberSignatureKeySuffix(signatureParamsOf(params, ctx));
}

std::string Emitter::functionName(sema::MethodSymbol* ms) {
    if (isMain(ms)) return "main";
    // §26 (#433): an extension method has no parent type — name it after its
    // extended (target) type so distinct `extension`s don't collide and a
    // class method `bz$<Class>$M` never aliases an extension `M`.
    if (isExtensionMethod(ms)) {
        // fix #10630 (§22.6 / §2.8.3 rule 4, v0.361): the signature key
        // suffix — the same suffix the importer's declaration of this member
        // carries, so an imported OVERLOAD reaches its OWN body.
        const std::string keySuffix =
            memberSignatureKeySuffix(signatureParamsOf(ms->params, ctx_));
        // fix #6946 (§26.4 / §26.6 / §2.8.3 rule 3, v0.340): one symbol per
        // extension BLOCK. Mangling by the head name alone gave
        // `extension Box<int>` and `extension Box<long>` (or a module A's
        // `extension L.K` and L's own `extension K`) one `Foo` symbol: across
        // modules a duplicate-symbol link failure, within one module LLVM's
        // uniquifier renaming the second `Foo.2` in DEFINITION order, an order
        // an importer (which sees only the exported blocks) cannot reproduce,
        // so it bound another block's body. The head's ARGUMENT spelling and
        // the extension's own declaring module both enter the name. The
        // spelling reads the resolved TypeRef only (a declared type by its
        // module-qualified mangled name, a built-in head by its last segment,
        // a free block-level variable by its identifier), so the exporter and
        // the importer's synthesized head (ModuleLoader's extension pass)
        // compute the same string; `<`, `,`, `>`, `?` and `@` never occur in
        // an identifier, so it is injective.
        auto argSpelling = [](auto& self,
                              const sema::TypeRef* t) -> std::string {
            if (!t) return "v";
            std::string s;
            if (t->kind == sema::TypeRef::Kind::Named) {
                if (t->declaration) {
                    s = type_identity::mangledTypeName(t->declaration);
                } else {
                    std::string_view h = t->aliasResolvedHead;
                    if (h.empty() && t->astNode && t->astNode->name &&
                        !t->astNode->name->parts.empty())
                        h = t->astNode->name->parts.back();
                    if (h.empty()) h = t->importedName;
                    if (auto dot = h.rfind('.'); dot != std::string_view::npos)
                        h.remove_prefix(dot + 1);
                    s = std::string(h);
                }
                if (!t->genericArgs.empty()) {
                    s += "<";
                    for (std::size_t i = 0; i < t->genericArgs.size(); ++i) {
                        if (i) s += ",";
                        s += self(self, t->genericArgs[i]);
                    }
                    s += ">";
                }
            } else {
                sema::TypeRef bare = *t;
                bare.nullable = false;
                s = type_identity::mangleTypeRefForSymbol(&bare);
            }
            if (t->nullable) s += "?";
            return s;
        };
        std::string extMod;
        if (sema::ExtensionSymbol* extSym =
                ctx_.extensionSymbolOf(ms->extensionDecl))
            extMod = extSym->moduleName;
        std::string tgt = "?";
        std::string args;
        if (const ast::Type* tt = ms->extensionDecl->targetType.get()) {
            const sema::TypeRef* rt = ctx_.resolvedType(*tt);
            if (rt && rt->kind == sema::TypeRef::Kind::Named &&
                !rt->genericArgs.empty()) {
                args = "<";
                for (std::size_t i = 0; i < rt->genericArgs.size(); ++i) {
                    if (i) args += ",";
                    args += argSpelling(argSpelling, rt->genericArgs[i]);
                }
                args += ">";
            }
            // #1488 / fix #2335 (§2.8.3 rule 3 / §26, v0.315): when the target
            // resolves to a real declared type (class/interface/record — anything
            // with a TypeSymbol), qualify by its declaring module so two modules
            // each extending a same-named target don't mangle identically. For a
            // primitive/builtin target (`extension int`) that has no
            // TypeSymbol/module, qualify by the extension's OWN declaring module
            // (tracked via `extensionSymbolOf`) instead of the bare target name,
            // so two modules each declaring `public extension int { method Foo() }`
            // produce distinct `bz$ext$<module>.int$Foo` symbols rather than
            // colliding at link time.
            if (rt && rt->declaration) {
                // fix #6946: an extension declared OUTSIDE the target's module
                // is prefixed `<extModule>@`; the target's own module keeps the
                // historical spelling.
                std::string pre;
                if (!extMod.empty() && extMod != rt->declaration->moduleName)
                    pre = extMod + "@";
                return "bz$ext$" + pre + type_identity::mangledTypeName(rt->declaration) +
                       args + "$" + std::string(ms->name) + keySuffix;
            }
            if (tt->name && !tt->name->parts.empty())
                tgt = std::string(tt->name->parts.back());
            // An importer's synthesized head is a single spelled segment;
            // keep only its head name (the arguments are `args`).
            if (auto lt = tgt.find('<'); lt != std::string::npos)
                tgt.erase(lt);
        }
        // fix #2335: for primitive/builtin targets, qualify with the extension's
        // declaring module (not the target's, which has no module of its own).
        if (!extMod.empty()) tgt = extMod + "." + tgt;
        return "bz$ext$" + tgt + args + "$" + std::string(ms->name) + keySuffix;
    }
    std::string cls = ms->parent ? type_identity::mangledTypeName(ms->parent) : "";
    // fix #10630 (§22.6 / §2.8.3 rule 4, v0.361): the SIGNATURE KEY suffix.
    //
    // The name alone cannot identify an OVERLOAD: two methods of one class may
    // share it, and the exporter used to let LLVM's uniquifier separate them
    // with a suffix assigned in DEFINITION ORDER. The importer sees only the
    // EXPORTED surface, so it cannot reproduce that order — a non-exported
    // sibling declared earlier shifted the exporter's suffixes and the
    // consumer's call reached the WRONG overload's body (a silent wrong
    // value). The suffix is therefore keyed by the member's FULL SIGNATURE
    // (§22.6's overload identity: arity + parameter types), which the
    // exporter and the importer compute identically from the same
    // declaration — never by name, never by declaration order.
    const std::string keySuffix =
        memberSignatureKeySuffix(signatureParamsOf(ms->params, ctx_));
    // §25: an operator's name is empty; build a unique, collision-free
    // name from its token (a type may declare several operators).
    if (ms->isOperator)
        return "bz$" + cls + "$op$" + std::string(ms->operatorToken) +
               keySuffix;
    return "bz$" + cls + "$" + std::string(ms->name) + keySuffix;
}


// §26.1 (#433): the receiver type for an extension method's `this` parameter.
llvm::Type* Emitter::extensionThisType(const sema::MethodSymbol* ms,
                                       bool* byPointer) {
    if (byPointer) *byPointer = false;
    if (!ms || !ms->extensionDecl || !ms->extensionDecl->targetType)
        return nullptr;
    const sema::TypeRef* rt =
        ctx_.resolvedType(*ms->extensionDecl->targetType);
    if (!rt) return nullptr;
    // A class/interface receiver: `this` is the object pointer (like a normal
    // method). A record receiver: pass a pointer to a spilled value so the
    // body's `this.field` reuses the record field-access machinery.
    if (rt->kind == sema::TypeRef::Kind::Named && rt->declaration) {
        auto k = rt->declaration->kind;
        if (k == ast::TypeDeclKind::Class ||
            k == ast::TypeDeclKind::Interface) {
            if (byPointer) *byPointer = true;
            return ptrTy();
        }
        if (k == ast::TypeDeclKind::Record) {
            if (byPointer) *byPointer = true;
            return ptrTy();  // pointer to the record value (spilled at call)
        }
        // enum → underlying integer, by value.
        return lowerTypeRef(rt);
    }
    // Primitive / builtin value receiver — by value (e.g. i32 for `int`).
    // CRITICAL (#433): this is what fixes the `extension int` crash — the
    // receiver is the VALUE, not a GEP'd pointer.
    return lowerTypeRef(rt);
}


// fix #7841 — see the declaration.
bool Emitter::extStringRecvK8Eligible(const sema::MethodSymbol* ms) const {
    if (!ms) return false;
    // SEAM-ACCESSOR: local-path cast; an imported extension method has no
    // `decl`, so `md` is null and the answer is the conservative "not
    // eligible" (false) (fix #7841, §26.7, §28.9).
    const auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
    if (!md || !md->returnType) return false;
    const sema::TypeRef* tr = ctx_.resolvedType(*md->returnType);
    if (!tr || tr->kind != sema::TypeRef::Kind::Named || !tr->declaration)
        return false;
    return isProvablyFreshRecordFactoryMethod(ms, tr->declaration,
                                              /*admitThisPassthrough=*/true);
}

// fix #7841 — see the declaration.
bool Emitter::isStringExtensionMethod(const sema::MethodSymbol* ms) const {
    if (!ms || !ms->extensionDecl || !ms->extensionDecl->targetType)
        return false;
    const sema::TypeRef* rt =
        ctx_.resolvedType(*ms->extensionDecl->targetType);
    return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
           rt->primitive == sema::PrimitiveType::String && !rt->nullable;
}


void Emitter::declareExterns() {
    for (const auto& sym : ctx_.symbols()) {
        auto* xb = dynamic_cast<const sema::ExternBlockSymbol*>(sym.get());
        if (!xb) continue;
        for (sema::Symbol* d : xb->decls) {
            auto* xd = dynamic_cast<sema::ExternDeclSymbol*>(d);
            if (!xd || !xd->externDecl) continue;
            const ast::ExternDecl* ed = xd->externDecl;
            llvm::Type* retTy = ed->returnType
                                    ? lowerType(ed->returnType.get())
                                    : llvm::Type::getVoidTy(llvm_);
            std::vector<llvm::Type*> paramTys;
            // §32.11 (v0.333): `variadic(N)` declares "the named symbol is a
            // C-variadic function whose fixed parameters are the first N
            // declared parameters; the remaining declared parameters pass in
            // the symbol's variadic slots". So only the first N declared
            // parameters become FIXED slots of the emitted signature; the rest
            // are passed as varargs and are not declared at all.
            //
            // Declaring ALL declared parameters fixed was wrong twice over:
            //  - it misstates the symbol's signature (§32.11's own model), and
            //  - it made two declarations binding ONE symbol but of different
            //    arity (spec: "Several declarations, of any mix of shapes, may
            //    bind one symbol") produce DIFFERENT LLVM function types. The
            //    second reused the first via getFunction() below, and the call
            //    site's arity check then failed — degrading the call to a
            //    silent `store i32 0` (measured, #5687).
            // Keyed on the Bezel parameter index, not the slot index: a
            // `RawBytes` or by-ref parameter in a FIXED position still occupies
            // two slots / a pointer slot respectively.
            const uint32_t varargN = xd->variadicN;  // UINT32_MAX = not variadic
            for (std::size_t pi = 0; pi < ed->params.size(); ++pi) {
                if (varargN != UINT32_MAX && pi >= varargN) break;
                const auto& p = ed->params[pi];
                // per §32.5 *Boundary `out` and `ref`* (v0.306): "`ref p: T` —
                // C sees `T*`, receiving the **address of the caller's
                // storage**"; `out p: T` is "same address passing". The slot's
                // C type is therefore a pointer, NOT the lowered value type.
                // Kept in lockstep with lowerExternCall's matching by-address
                // argument marshalling — a value-here/address-there mismatch
                // is exactly the silent wrong-code this fixes.
                if (isByRefMod(p.modifier)) {
                    paramTys.push_back(ptrTy());
                    continue;
                }
                // fix #1720 (§32.5, v0.186): a `RawBytes` parameter — of an
                // extern method or FFI function type — occupies TWO consecutive
                // C argument slots: the buffer pointer (const void*) then the
                // length (size_t). Lower it as (ptr, i64) so the extern's
                // C-ABI signature matches the two-argument marshalling emitted
                // at the call site (lowerExternCall). `RawBytes?` is the same
                // two slots (NULL/0 for null). Kept in step with the call site:
                // an inconsistent 1-slot-here/2-slot-there lowering would
                // corrupt the ABI for every following argument.
                if (isRawBytesFfiType(p.type.get())) {
                    paramTys.push_back(ptrTy());
                    paramTys.push_back(i64());
                    continue;
                }
                paramTys.push_back(lowerType(p.type.get()));
            }
            // per §32 / issue #496: if the module already contains a function
            // with this name (e.g. malloc/calloc/free declared internally by
            // the codegen runtime), REUSE it instead of creating a second
            // declaration. LLVM renames a conflicting second declaration
            // (malloc → malloc.1), producing a dangling symbol at link time.
            // The call site in lowerExternCall coerces argument widths so the
            // canonical internal signature is always used at the LLVM level.
            // §32.11: use symbolAlias if present, else the Bezel method name.
            std::string symbolName(xd->symbolAlias.empty() ? xd->name : xd->symbolAlias);
            if (auto* existing = module_->getFunction(symbolName)) {
                externFns_[xd] = existing;
                continue;
            }
            // §32.11: variadic(N) marks the LLVM function as vararg; the N
            // fixed parameters are declared explicitly, the rest are variadic.
            bool isVararg = xd->variadicN != UINT32_MAX;
            auto* fnTy = llvm::FunctionType::get(retTy, paramTys, isVararg);
            externFns_[xd] = llvm::Function::Create(
                fnTy, llvm::Function::ExternalLinkage,
                symbolName, module_.get());
        }
    }
}


// §10 / #482 fix A: populate enumValue_ for all constants of a single enum
// TypeSymbol whose AST TypeDecl is available. Extracted so it can be called
// both for module-level enums (via the symbols() walk) and for enums nested
// inside a class (via computeEnumValues's second pass below). The values are
// those of sema and of the exporter (sema::enumDeclaredValues).
void Emitter::populateEnumValuesFromDecl(const sema::TypeSymbol* ts) {
    for (const auto& [name, value] : sema::enumDeclaredValues(*ts).constants)
        for (const sema::Symbol* m : ts->members)
            if (dynamic_cast<const sema::EnumConstantSymbol*>(m) &&
                m->name == name) {
                enumValue_[m] = value;
                break;
            }
}

void Emitter::computeEnumValues() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || ts->kind != ast::TypeDeclKind::Enum) continue;
        populateEnumValuesFromDecl(ts);
    }
    // §10 / #482 fix A: module-level class symbols may contain NESTED enum
    // types (NestedTypeSymbol members whose ->type->kind == Enum). The loop
    // above only visits module-level TypeSymbols, so nested enums' constants
    // were never entered in enumValue_ — making every nested-enum constant
    // lower to 0 regardless of its declared value. Walk every class TypeSymbol
    // and populate nested-enum constants exactly like the module-level case.
    // per §10: a nested enum has the same underlying-integer semantics as a
    // top-level enum; its constants are accessible as Outer.Inner.Constant.
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || ts->kind == ast::TypeDeclKind::Enum) continue;
        for (const sema::Symbol* m : ts->members) {
            if (auto* nts = dynamic_cast<const sema::NestedTypeSymbol*>(m)) {
                if (nts->type &&
                    nts->type->kind == ast::TypeDeclKind::Enum) {
                    populateEnumValuesFromDecl(nts->type);
                }
            }
        }
    }
    // §10/§10.2 (issue #328 FINDING [1]): an IMPORTED enum has no AST TypeDecl,
    // so the loop above skips it (the `if (!td) continue;` guard) and its
    // constants would otherwise lower to 0. The dependency metadata carried each
    // constant's underlying value, which the loader stored on the reconstructed
    // EnumConstantSymbol::value. Mirror it into enumValue_ so the SAME value
    // lookup used by `int(enum)`, enum equality, and `case` arms resolves for
    // imported enums exactly as for local ones. Imported symbols live in a list
    // separate from symbols() (see SemaContext), hence the extra walk.
    for (const sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* ec = dynamic_cast<const sema::EnumConstantSymbol*>(sym);
        if (!ec) continue;
        enumValue_[ec] = ec->value;
    }
}


llvm::Value* Emitter::enumConstant(const ast::Expr& e) {
    auto* sym = ctx_.exprSymbol(e);
    if (!dynamic_cast<sema::EnumConstantSymbol*>(sym)) return nullptr;
    auto it = enumValue_.find(sym);
    if (it == enumValue_.end()) return nullptr;
    // §10.3 (#740): materialize at the enum's underlying width (default i32),
    // so a `: long` enum constant keeps all 64 bits instead of truncating.
    return llvm::ConstantInt::get(
        enumLlvmType(enumOfConstant(sym)),
        static_cast<std::uint64_t>(it->second), /*isSigned=*/true);
}


const sema::TypeSymbol* Emitter::enumTypeOf(const ast::Expr& e) {
    // CG30: `this` inside an enum instance method — sema does not set
    // an exprType for `this`; use currentEnumMethod_ instead.
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
        if ((id->name == "this" || id->name == "base") && currentEnumMethod_)
            return currentEnumMethod_;
    }
    const sema::TypeRef* rt = ctx_.exprType(e);
    if (!rt) {
        sema::Symbol* sym = ctx_.exprSymbol(e);
        if (auto* loc = dynamic_cast<sema::LocalSymbol*>(sym))
            rt = loc->declType;
        else if (auto* par = dynamic_cast<sema::ParameterSymbol*>(sym))
            rt = par->declType ? ctx_.resolvedType(*par->declType)
                               : nullptr;
    }
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return nullptr;
    const sema::TypeSymbol* ts = rt->declaration;
    if (ts && ts->kind == ast::TypeDeclKind::Enum) return ts;
    return nullptr;
}

// §35 (v0.200, #2045): recover the choice TypeSymbol of a scrutinee/value
// expression — the parallel of enumTypeOf for choice-typed scrutinees.
// Returns null when the expr's resolved type is not a choice. Used by the
// CaseStmt/CaseExpr match lowering (to look up case tag indices) and by
// the choice-construction path.
const sema::TypeSymbol* Emitter::choiceTypeOf(const ast::Expr& e) {
    // §35.2 (v0.200, #2047): `this` inside a choice instance method — sema does
    // NOT set an exprType for `this` in a named-type method (the same posture as
    // a record `this`), so recover the receiver choice from the method currently
    // being emitted, mirroring enumTypeOf's `currentEnumMethod_` recovery and
    // currentReceiverRecordType's reverse-lookup. Without this, `case this of …`
    // in `Result.IsOk` finds no scrutinee choice type and the match arm lowers
    // to a no-op (statement) / unterminated `case.end` (expression).
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
        if (id->name == "this" || id->name == "base") {
            if (currentFn_) {
                for (const auto& [ms, fn] : methodFns_)
                    if (fn == currentFn_ && ms->parent &&
                        ms->parent->kind == ast::TypeDeclKind::Choice)
                        return ms->parent;
            }
            if (currentSpecMethodSymbol_ && currentSpecMethodSymbol_->parent &&
                currentSpecMethodSymbol_->parent->kind ==
                    ast::TypeDeclKind::Choice)
                return currentSpecMethodSymbol_->parent;
            // fix #4113 (§35.2/§35.5, v0.295): a choice PROPERTY's getter
            // (inlined expression-bodied read, block-bodied accessor
            // function, or property-as-function-value thunk) reaches this
            // with `currentFn_` set to neither a methodFns_ entry nor
            // currentSpecMethodSymbol_ — those two recover only a genuine
            // choice METHOD body (#2047). currentChoiceMethod_ is the
            // enum-precedent (currentEnumMethod_/CG30) workaround: the
            // three property-accessor call sites set it around the
            // getter's evaluation, exactly as they already do for enum.
            if (currentChoiceMethod_) return currentChoiceMethod_;
            // fix #6318 (§35.2 / §27.3, v0.340): inside a LAMBDA body
            // `currentFn_` is the lambda's own function, which none of the
            // recoveries above can reverse-map to a choice, while the lambda's
            // captured `this` is restored from its env as the receiver. The
            // lambda's lexically enclosing type (#5226, recorded by sema for
            // every lambda formed in a member body) is the receiver choice, so
            // recover it from there, as currentReceiverRecordType's #6320 arm
            // does for a record. Without this, `case this of …` in such a lambda
            // gets no scrutinee type, patternMatches' choice branch never fires,
            // and the lambda's `case.end` is left unterminated (IR verification
            // failure). Non-generic only, as that arm is: a generic receiver's
            // layout could not be recomputed here.
            if (currentFn_) {
                auto lit = lambdaFnEnclosingType_.find(currentFn_);
                if (lit != lambdaFnEnclosingType_.end() && lit->second &&
                    lit->second->kind == ast::TypeDeclKind::Choice &&
                    lit->second->genericParams.empty())
                    return lit->second;
            }
        }
    }
    const sema::TypeRef* rt = ctx_.exprType(e);
    if (!rt) {
        sema::Symbol* sym = ctx_.exprSymbol(e);
        if (auto* loc = dynamic_cast<sema::LocalSymbol*>(sym))
            rt = loc->declType;
        else if (auto* par = dynamic_cast<sema::ParameterSymbol*>(sym))
            rt = par->declType ? ctx_.resolvedType(*par->declType)
                               : nullptr;
    }
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return nullptr;
    const sema::TypeSymbol* ts = rt->declaration;
    if (ts && ts->kind == ast::TypeDeclKind::Choice) return ts;
    return nullptr;
}

// §35.3 (v0.200, #2045): materialize a PAYLOAD-FREE choice case access
// (`Opt.None`) as the choice struct constant `{ tag: <caseIndex>, ... }`.
// The payload slots for non-active cases are `undef` (only the tag and the
// active case's slot are read; choice values carry no per-slot moved-from
// state per §35.4). Returns null when `e` is not a choice-case access or
// the case is payload-carrying (the call form `Opt.Some(42)` is lowered in
// LlvmBackend_Calls2.cpp's lowerCall, not here — this is the bare value
// form `Opt.None`).
llvm::Value* Emitter::choiceCaseConstant(const ast::Expr& e) {
    auto* sym = ctx_.exprSymbol(e);
    if (!sym) return nullptr;
    auto* cc = dynamic_cast<sema::ChoiceCaseSymbol*>(sym);
    if (!cc) return nullptr;
    // The qualified-name form `Opt.None` resolves the MemberAccess to the
    // ChoiceCaseSymbol but the exprType is the choice type (sema,
    // `ExprTC::resolveMemberAccess`). Recover the choice TypeSymbol from
    // the case's parent (a more authoritative source than exprType, which
    // may be null in early codegen paths).
    auto* choiceTy = dynamic_cast<sema::TypeSymbol*>(cc->parent);
    if (!choiceTy || choiceTy->kind != ast::TypeDeclKind::Choice) return nullptr;
    // Payload-carrying cases do not materialize here — they are the call
    // form (`Opt.Some(42)`) and lowered by lowerCall. Only payload-free
    // cases reach value position as a bare `Opt.None`-style access.
    if (cc->caseDecl && !cc->caseDecl->payload.empty()) return nullptr;
    std::size_t tag = 0;
    if (!choiceCaseByName(choiceTy, cc->name, &tag)) return nullptr;
    // fix §35.3 / §14.1 (v0.334): a payload-free case access on a CONCRETE
    // generic instantiation (`Res<int>.Bad`) must materialize the SAME
    // specialized struct the type-annotation side produces. `choiceStruct` here
    // ran with no substitution active (a non-generic body such as `Main`), so it
    // took its unspecialized arm and returned the ERASED `%choice.Res` — a
    // structurally identical but NOMINALLY DISTINCT LLVM type from the
    // `%choice.Res$spec0` that lowerTypeRef's concrete-choice branch
    // (LlvmBackend_Layout.cpp) gives the same choice as a callee parameter or a
    // declared result. The two then disagreed at the boundary and verifyModule
    // rejected the whole module: "Call parameter type does not match function
    // signature!" when the value was passed to a method specialized on the
    // choice, "Function return type does not match operand type of return inst!"
    // when a `(): Res<int>` returned one. This is the choice twin of the record
    // defect the same branch's `allUnbound` rule records (`%record.Box$spec0` vs
    // `%record.Box`), and the fix is the same one — route through lowerTypeRef so
    // the case value and its annotation share a single spelling, including that
    // branch's all-unbound-template-args guard, which keeps an unspecialized
    // generic template body on the base struct.
    //
    // WHERE the instantiation is recovered. §35.3 requires the type arguments to
    // be WRITTEN at the construction, and for a generic receiver the parser puts
    // them on the qualifier identifier (`IdentifierExpr::typeArgs`, §14.1 / §22.12
    // issue #520). But this function's OWN exprType cannot supply them: sema's
    // choice-case member-access arm types the access as the BARE parent
    // declaration — `ct->declaration = cc->parent`, with `genericArgs` left empty
    // (src/sema/ExprTypecheck_Calls.cpp, the `ChoiceCaseSymbol` arm) — which is
    // exactly why the payload-carrying form, typed by `typeCall` from the same
    // qualifier and installed through `recordBindings`'s `choiceCtorSubst`
    // (LlvmBackend_Calls2.cpp), worked while only the payload-free form aborted.
    // The QUALIFIER's own resolved type does carry them (measured: this expr's
    // type has `genericArgs.size() == 0` while `ma->target`'s has 1, both naming
    // the same declaration), so read the instantiation from there.
    //
    // Guarded on the qualifier naming this same choice non-nullably:
    // lowerTypeRef routes a nullable value type to nullableValueStructTy and a
    // null/foreign type to the i32 default, neither of which is the choice struct.
    // The `choiceStruct(choiceTy)` fallback preserves the pre-existing behavior
    // for those shapes, for an unqualified access, and for every non-generic
    // choice (where lowerTypeRef's own choice branch returns choiceStruct
    // unchanged).
    const sema::TypeRef* inst = nullptr;
    if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e);
        ma && ma->target)
        inst = ctx_.exprType(*ma->target);
    if (!inst) inst = ctx_.exprType(e);
    llvm::StructType* st = nullptr;
    if (inst && !inst->nullable && inst->kind == sema::TypeRef::Kind::Named &&
        inst->declaration == choiceTy)
        st = llvm::dyn_cast_or_null<llvm::StructType>(lowerTypeRef(inst));
    if (!st) st = choiceStruct(choiceTy);
    // Build the struct constant: tag = caseIndex, all payload slots undef.
    std::vector<llvm::Constant*> fields;
    fields.push_back(llvm::ConstantInt::get(i32(), tag));
    auto cases = choiceCasesOf(choiceTy);
    for (std::size_t i = 0; i < cases.size(); ++i) {
        auto* payloadTy = st->getElementType(i + 1);
        fields.push_back(llvm::UndefValue::get(payloadTy));
    }
    return llvm::ConstantStruct::get(st, fields);
}


llvm::Value* Emitter::enumConstantOfPatternExpr(const ast::Expr& e,
                                       const sema::TypeSymbol* enumTy) {
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e))
        return enumConstantByName(enumTy, ma->member);
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e))
        return enumConstantByName(enumTy, id->name);
    return nullptr;
}


llvm::Value* Emitter::enumConstantByName(const sema::TypeSymbol* enumTy,
                                std::string_view name) {
    if (!enumTy) return nullptr;
    for (const sema::Symbol* m : enumTy->members) {
        if (m->name != name) continue;
        if (!dynamic_cast<const sema::EnumConstantSymbol*>(m)) continue;
        auto it = enumValue_.find(m);
        if (it == enumValue_.end()) return nullptr;
        // §10.3 (#740): materialize at the enum's underlying width.
        return llvm::ConstantInt::get(
            enumLlvmType(enumTy), static_cast<std::uint64_t>(it->second),
            /*isSigned=*/true);
    }
    return nullptr;
}


llvm::Value* Emitter::constMemberValue(const ast::Expr& e) {
    auto* cs = dynamic_cast<sema::ConstMemberSymbol*>(ctx_.exprSymbol(e));
    if (!cs) return nullptr;
    // fix #4865 / §17.14 / §22.12 (v0.307): defensive backstop against a
    // cyclic class-level const initializer. Sema's `checkConstInitCycles`
    // rejects the cycle with a diagnostic; if a future fold change reopens
    // a cycle here, this guard converts the unbounded recursion that would
    // overflow the stack (SIGSEGV) into a clean null return that
    // `lowerExpr`'s caller treats as a low-value expression. The cycle
    // remains the bug — sema's diagnostic carries the user-facing message.
    if (!constMemberLoweringStack_.insert(cs).second) return nullptr;
    struct PopGuard {
        std::unordered_set<const sema::ConstMemberSymbol*>& s;
        const sema::ConstMemberSymbol* k;
        ~PopGuard() { s.erase(k); }
    } pop{constMemberLoweringStack_, cs};
    // SEAM-ACCESSOR: the local-path cast; the imported fallback (all
    // primitive kinds via foldImportedConstText) is the `if (!cd)
    // return importedConstValue(e, cs);` line just below. #3152
    auto* cd = dynamic_cast<const ast::ConstDecl*>(cs->decl);
    if (cd && cd->value) {
        llvm::Value* v = lowerExpr(*cd->value);
        if (!v) return nullptr;
        // fix #3217 (§4.2 / §5.1, v0.254): a negative integer literal
        // initializer is folded at the literal's natural width — §4.2 typed
        // an unsuffixed `-40` literal as `int`, and lowerUnary's §6.1 fold
        // emits `-40` as `i32` (== 0xFFFFFFD8). When the const member is
        // declared at a WIDER integer width (`long`, `ulong`), the §5.1
        // implicit conversion ("constant narrowing" — a compile-time
        // constant converts to any integer type whose range contains its
        // value) must be performed HERE, sign-aware. Without this, the `i32
        // -40` reaches an `i64` consumer and reads 4294967256 — LLVM global
        // init coercion / a later CreateZExt widens unsigned, so the negative
        // sign is dropped. Sext the source (always signed — the literal's
        // natural type is `int`) to the const's declared width. The
        // unsigned-target case (-40 → ulong) is rejected by sema because
        // -40 does not fit ulong's range, so we never reach here for it.
        const sema::TypeRef* ct = ctx_.exprType(e);
        if (ct && ct->kind == sema::TypeRef::Kind::Primitive) {
            llvm::Type* wantTy = lowerPrimitive(ct->primitive);
            llvm::Type* gotTy = v->getType();
            if (wantTy != gotTy && wantTy->isIntegerTy() &&
                gotTy->isIntegerTy() &&
                wantTy->getIntegerBitWidth() >
                    gotTy->getIntegerBitWidth()) {
                if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(v)) {
                    // Re-materialize the integer at the target type, preserving
                    // the SIGN of the source: getSExtValue reads the source as
                    // signed (so the high bit is treated as sign), and
                    // ConstantInt::getSigned builds a target-width signed
                    // constant of the same value. This is exactly a sext for
                    // a compile-time-constant source.
                    v = llvm::ConstantInt::getSigned(
                        llvm::cast<llvm::IntegerType>(wantTy),
                        ci->getSExtValue());
                }
            }
        }
        return v;
    }
    // §22.12 (issue #328 FINDING [3] BUG A): an IMPORTED const has no AST decl —
    // its compile-time value was carried textually in the dependency metadata.
    // A class-level const initializer "must be a compile-time-constant
    // expression" (§22.12), so the library emitted NO storage symbol for it; we
    // FOLD the value here rather than load it from a (non-existent) global.
    if (!cd) return importedConstValue(e, cs);
    return nullptr;
}

llvm::Value* Emitter::importedConstValue(const ast::Expr& e,
                                         sema::ConstMemberSymbol* cs) {
    const std::string* text = ctx_.importedConstValue(cs);
    if (!text || text->empty()) {
        ctx_.diagnostics().report(
            Severity::Error, e.span.begin,
            "internal: the metadata of the module that declares const `" +
                std::string(cs->name) + "` does not carry its value (§22.12)");
        return nullptr;
    }
    // The const's primitive type drives how the textual value is parsed and what
    // LLVM constant is emitted. Prefer the read site's resolved type, then the
    // imported member's recorded type (§22.12 / issue #328 inc 3 side table).
    const sema::TypeRef* rt = ctx_.exprType(e);
    if (!rt || rt->kind != sema::TypeRef::Kind::Primitive)
        rt = ctx_.importedMemberType(cs);
    return foldImportedConstText(*text, rt);
}

// §2.8.2 / §22.5 / §22.8 / §22.12: the value of a constant's metadata text at
// its declared type: an imported const, an omitted argument, a replayed field
// initializer. The text is read by its own type and converted by §5.1
// (sema/ImportedConstant.hpp), then wrapped for a nullable `declTy`. A text that
// does not read COMPLETELY at `declTy` is an internal error, never a value.
llvm::Value* Emitter::foldImportedConstText(const std::string& text,
                                            const sema::TypeRef* declTy) {
    using P = sema::PrimitiveType;
    if (declTy && text.compare(0, 8, "default(") == 0)
        return llvm::Constant::getNullValue(lowerTypeRef(declTy));
    const sema::TypeRef* type = resolveTypeParamRef(declTy);
    llvm::Value* value = nullptr;
    if (type && type->nullable && text == "null") {
        value = llvm::ConstantPointerNull::get(ptrTy());
    } else if (const auto* constant = sema::importedEnumConstant(text, type)) {
        value = enumConstantByName(type->declaration, constant->name);
    } else if (type && type->kind == sema::TypeRef::Kind::Primitive) {
        // A `string` is an `Object` as it stands; a value type would need a
        // box (§8.6), which a constant cannot be.
        const bool stringAsObject =
            type->primitive == P::Object && !text.empty() &&
            (text[0] == '"' || text[0] == '@');
        if (const auto constant = sema::importedConstantAt(
                text, stringAsObject ? P::String : type->primitive)) {
            switch (constant->type) {
                case P::Float:
                case P::Double:
                    value = llvm::ConstantFP::get(lowerPrimitive(constant->type),
                                                  constant->binary);
                    break;
                case P::Decimal:
                    value = runtimeTypes_.decimalConstant(constant->decimal);
                    break;
                case P::String:
                    value = lowerStringLiteralConst(
                        constant->literal, constant->literal.front() == '@');
                    break;
                default:
                    value = llvm::ConstantInt::getSigned(
                        lowerPrimitive(constant->type),
                        static_cast<std::int64_t>(constant->bits()));
                    break;
            }
        }
    }
    if (value) return coerceReturnToNullableValue(value, declTy);
    ctx_.diagnostics().report(
        Severity::Error, fullExprLoc_,
        "internal: the constant `" + text +
            "` from a dependency's metadata cannot be read as " +
            (declTy ? "`" + sema::spellTypeRefWithArgs(declTy) + "`"
                    : std::string("a value")) +
            " (§5.1, §22.5, §22.12)");
    return nullptr;
}

// fix #3178 (§22.5, v0.254 — family M5 of umbrella #3152). See the contract on
// the declaration in LlvmBackend_impl.hpp.
//
// The rule is sema's `ExprTC::bindArgsToParams` restated over the imported
// formal list: positional arguments fill formals in order, a named argument
// fills the formal of that name, no formal is filled twice, and every formal
// with no default must end up filled. It is deliberately NOT a third copy of the
// DIAGNOSTICS — codegen reports nothing here, because sema has already run the
// real binder over the same `sema::FormalsView` and rejected every shape this
// declines. The only thing codegen needs is the resulting ORDER.
std::vector<int> Emitter::importedFormalToArg(
    const sema::MethodSymbol& ms,
    const std::vector<ast::CallArgument>& args) {
    auto identity = [&]() {
        std::vector<int> ident(args.size());
        for (std::size_t i = 0; i < args.size(); ++i)
            ident[i] = static_cast<int>(i);
        return ident;
    };
    const std::size_t n = sema::formalParamCount(ms);
    // A discard (`out _`) has no ast::Expr to lower and is handled by the
    // caller's own `!a.value` bail; leave that path exactly as it was.
    for (const auto& a : args)
        if (a.isDiscard) return identity();
    std::vector<int> map(n, -1);
    std::size_t pos = 0;
    for (std::size_t ai = 0; ai < args.size(); ++ai) {
        const ast::CallArgument& a = args[ai];
        std::size_t idx = n;
        if (a.name.empty()) {
            idx = pos++;
        } else {
            for (std::size_t j = 0; j < n; ++j)
                if (sema::formalParamName(ms, j) == a.name) { idx = j; break; }
        }
        if (idx >= n || map[idx] != -1) return identity();
        map[idx] = static_cast<int>(ai);
    }
    for (std::size_t j = 0; j < n; ++j)
        if (map[j] == -1 && !sema::formalParamHasDefault(ms, j))
            return identity();
    return map;
}

// fix #3268 (§22.5 / §2.8.2, v0.244): the IMPORTED-CONSTRUCTOR twin of the
// method `importedFormalToArg` above. The rule is byte-identical — every
// `sema::formalParam*` accessor the method version consults is itself
// overloaded for `ConstructorSymbol` (Symbol.hpp's `formalParam*` accessors),
// so the only
// difference is the symbol kind. Sema's `checkImportedNewExprArgs` now
// publishes the same `bindArgsToParams` binding on the
// `SemaContext::setNewExprPositionalBinding` side table (#3196's machinery),
// and the matching lowering here mirrors the existing method-arm semantics.
// Returns `sema::formalParamCount(cs)` entries: `[j] =` the index into `args`
// that fills formal `j`, or −1 when formal `j` takes its declared default.
// Identity fallback for any shape this cannot bind, matching the method
// version's defensive posture (a discard, unknown parameter name, double
// binding, unfilled required formal). Sema's `checkImportedNewExprArgs`
// rejects every such shape (§22.5, #3213, #3082); the fallback keeps an
// error-recovery lowering identical to what it was — never silently zeroing
// the construction.
std::vector<int> Emitter::importedFormalToArg(
    const sema::ConstructorSymbol& cs,
    const std::vector<ast::CallArgument>& args) {
    auto identity = [&]() {
        std::vector<int> ident(args.size());
        for (std::size_t i = 0; i < args.size(); ++i)
            ident[i] = static_cast<int>(i);
        return ident;
    };
    const std::size_t n = sema::formalParamCount(cs);
    for (const auto& a : args)
        if (a.isDiscard) return identity();
    std::vector<int> map(n, -1);
    std::size_t pos = 0;
    for (std::size_t ai = 0; ai < args.size(); ++ai) {
        const ast::CallArgument& a = args[ai];
        std::size_t idx = n;
        if (a.name.empty()) {
            idx = pos++;
        } else {
            for (std::size_t j = 0; j < n; ++j)
                if (sema::formalParamName(cs, j) == a.name) { idx = j; break; }
        }
        if (idx >= n || map[idx] != -1) return identity();
        map[idx] = static_cast<int>(ai);
    }
    for (std::size_t j = 0; j < n; ++j)
        if (map[j] == -1 && !sema::formalParamHasDefault(cs, j))
            return identity();
    return map;
}

llvm::Value* Emitter::importedDefaultArgValue(const sema::MethodSymbol& ms,
                                              std::size_t pos) {
    const sema::TypeRef* pt = sema::formalParamResolvedType(ms, pos);
    const std::string text(sema::formalParamDefaultText(ms, pos));
    // fix #10554 (§22.5 / §15.4, v0.361): a COLLECTION-LITERAL default.
    //
    // The default crosses the boundary as TEXT, and a collection literal has
    // no constant-folded form — §15.4 makes the PARAMETER's declared type the
    // literal's target type, so the importer LOWERs it rather than folding a
    // constant. The module loader re-parsed the wire text into the literal's
    // SYNTAX and published it beside the imported parameter
    // (`SemaContext::importedParamDefaultExpr`), so this arm materializes it
    // against the formal's declared type — through the very helpers the
    // same-module twin's literal goes through.
    //
    // It runs BEFORE the materializability backstop below, because that
    // backstop is a TEXT test (`importedDefaultTextIsMaterializable`) and a
    // collection literal is not a foldable text.
    if (const ast::Expr* defaultExpr = sema::formalParamDefaultExpr(ctx_, ms, pos)) {
        const auto* lit =
            dynamic_cast<const ast::CollectionLiteralExpr*>(defaultExpr);
        if (!lit) {
            ctx_.diagnostics().report(
                Severity::Error, fullExprLoc_,
                std::string("call to imported `") + std::string(ms.name) +
                    "` omits parameter `" +
                    std::string(sema::formalParamName(ms, pos)) +
                    "`, whose default the dependency's metadata carried as a "
                    "collection literal that did not re-parse as one — pass the "
                    "argument explicitly (§22.5, §15.4, #10554)");
            return nullptr;
        }
        llvm::Value* v = importedCollectionLiteralForFormal(
            lit, pt, sema::formalParamModifier(ms, pos));
        if (v) return v;
        ctx_.diagnostics().report(
            Severity::Error, fullExprLoc_,
            std::string("call to imported `") + std::string(ms.name) +
                "` omits parameter `" +
                std::string(sema::formalParamName(ms, pos)) +
                "`, whose collection-literal default cannot be materialized "
                "against the parameter's declared type — pass the argument "
                "explicitly (§22.5, §15.4, #10554)");
        return nullptr;
    }
    // Backstop, not the gate: sema's `checkImportedCallArity` refuses the
    // omission for exactly the texts this cannot fold, using the SAME predicate
    // (`sema::importedDefaultTextIsMaterializable`). Reaching here with an
    // unusable text means a call path that skipped that check, so say so loudly
    // — a bare null return would abandon the whole call with no diagnostic.
    if (!sema::importedDefaultTextIsMaterializable(text, pt)) {
        ctx_.diagnostics().report(
            Severity::Error, fullExprLoc_,
            std::string("call to imported `") + std::string(ms.name) +
                "` omits parameter `" +
                std::string(sema::formalParamName(ms, pos)) +
                "`, whose default the dependency's metadata did not carry as a "
                "compile-time value — pass the argument explicitly (§22.5, "
                "#3213)");
        return nullptr;
    }
    return foldImportedConstText(text, pt);
}

// fix #3082 (§22.5 / §2.8.2, v0.244): the imported-CONSTRUCTOR twin of
// `importedDefaultArgValue`. The data source is the SAME
// `ParameterSymbol::defaultText` the method-call version reads; only the
// enclosing symbol kind differs, so the fold path is byte-identical. Sema's
// `checkImportedNewExprArgs` already filtered out texts that cannot fold
// (using `sema::importedDefaultTextIsMaterializable`); reaching this backstop
// means a call path skipped that check, so say so loudly — a bare null
// return would abandon the whole construction with no diagnostic.
llvm::Value* Emitter::importedCtorDefaultArgValue(
        const sema::ConstructorSymbol& cs, std::size_t pos,
        const sema::TypeRef* formalTy) {
    const sema::TypeRef* pt =
        formalTy ? formalTy : sema::formalParamResolvedType(cs, pos);
    const std::string text(sema::formalParamDefaultText(cs, pos));
    // fix #10559 (§22.5 / §15.4, v0.361): a COLLECTION-LITERAL default.
    //
    // The default crosses the boundary as TEXT, and a collection literal has
    // no constant-folded form — §15.4 makes the PARAMETER's declared type the
    // literal's target type, so the importer LOWERs it rather than folding a
    // constant. The module loader re-parsed the wire text into the literal's
    // SYNTAX and published it beside the imported parameter
    // (`SemaContext::importedParamDefaultExpr`), so this arm materializes it
    // against the formal's declared type — through the very helpers the
    // same-module twin's literal goes through, and through the SAME helper
    // the §22.5 METHOD-parameter channel uses (`importedDefaultArgValue`,
    // #10554), so the two channels cannot drift.
    //
    // It runs BEFORE the materializability backstop below, because that
    // backstop is a TEXT test (`importedDefaultTextIsMaterializable`) and a
    // collection literal is not a foldable text.
    if (const ast::Expr* defaultExpr =
            sema::formalParamDefaultExpr(ctx_, cs, pos)) {
        const auto* lit =
            dynamic_cast<const ast::CollectionLiteralExpr*>(defaultExpr);
        if (!lit) {
            ctx_.diagnostics().report(
                Severity::Error, fullExprLoc_,
                std::string("call to imported `new ") +
                    std::string(cs.parent ? cs.parent->name
                                          : std::string_view()) +
                    "` omits parameter `" +
                    std::string(sema::formalParamName(cs, pos)) +
                    "`, whose default the dependency's metadata carried as a "
                    "collection literal that did not re-parse as one — pass "
                    "the argument explicitly (§22.5, §15.4, #10559)");
            return nullptr;
        }
        llvm::Value* v = importedCollectionLiteralForFormal(
            lit, pt, sema::formalParamModifier(cs, pos));
        if (v) return v;
        ctx_.diagnostics().report(
            Severity::Error, fullExprLoc_,
            std::string("call to imported `new ") +
                std::string(cs.parent ? cs.parent->name
                                      : std::string_view()) +
                "` omits parameter `" +
                std::string(sema::formalParamName(cs, pos)) +
                "`, whose collection-literal default cannot be materialized "
                "against the parameter's declared type — pass the argument "
                "explicitly (§22.5, §15.4, #10559)");
        return nullptr;
    }
    if (!sema::importedDefaultTextIsMaterializable(text, pt)) {
        ctx_.diagnostics().report(
            Severity::Error, fullExprLoc_,
            std::string("call to imported `new ") + std::string(cs.parent ? cs.parent->name : std::string_view()) +
                "` omits parameter `" +
                std::string(sema::formalParamName(cs, pos)) +
                "`, whose default the dependency's metadata did not carry as "
                "a compile-time value — pass the argument explicitly (§22.5, "
                "#3082)");
        return nullptr;
    }
    return foldImportedConstText(text, pt);
}

// fix #3202 (§22.10 "primary constructors" / §22.5 "Optional parameters and
// named arguments" / §2.8.3 rule 4, v0.254): the imported POSITIONAL-FIELD
// half of `importedDefaultArgValue`. Where `importedDefaultArgValue` reads the
// default off a method-parameter's `defaultText`, this one reads it off a
// §22.10 primary-ctor parameter's `posParam->defaultText` — the textual
// default the encoder shipped via #3202's REC_POSPARAM_DEFAULT.
//
// The fold logic is deliberately the SAME as `importedDefaultArgValue`'s:
// null, `default(T)`, and constant fold go through one path each, with the
// field's resolved type (read off the posParam's TYPE_BLOCK carriage, not
// the imported MemberSymbol's `fieldTypes_` table — the positional field
// uses `storageComponentType` for the same reason the local posParam's type
// lookup is gated on `posParam->type`). The diagnostic shape matches
// `importedDefaultArgValue`'s, naming the parameter, the source class, and
// §22.5/#3202 as the references.
llvm::Value* Emitter::lowerImportedPositionalDefault(
        const sema::FieldSymbol& fs) {
    if (!fs.posParam) return nullptr;
    const std::string& text = fs.posParam->defaultText;
    const sema::TypeRef* pt = storageComponentType(&fs, ctx_);
    // Backstop (same shape as importedDefaultArgValue's): sema refuses the
    // omission for exactly the texts this cannot fold, so reaching here with
    // an unusable text means a call path that skipped that check.
    if (!sema::importedDefaultTextIsMaterializable(text, pt)) {
        ctx_.diagnostics().report(
            Severity::Error, fullExprLoc_,
            std::string("call to imported `new ") +
                std::string(fs.parent ? fs.parent->name : std::string_view()) +
                "` omits primary-constructor parameter `" +
                std::string(fs.name) +
                "`, whose default the dependency's metadata did not carry as "
                "a compile-time value — pass the argument explicitly (§22.5, "
                "#3202)");
        return nullptr;
    }
    return foldImportedConstText(text, pt);
}


void Emitter::declareStatics() {
    for (const auto& sym : ctx_.symbols()) {
        auto* fs = dynamic_cast<const sema::FieldSymbol*>(sym.get());
        if (!fs || !isStaticField(fs)) continue;
        // SEAM-ACCESSOR: this loop walks ctx_.symbols() only (never
        // imported); the separate importedSymbols() loop just below
        // (using ctx_.importedMemberType) handles the cross-module case. #3152
        auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
        llvm::Type* ty = fd ? lowerType(fd->type.get()) : i32();
        std::string cls = fs->parent ? type_identity::mangledTypeName(fs->parent) : "";
        // §2.5 / §2.6 step 4 (issue #328 FINDING [3] BUG B): a static field's
        // storage global is part of the module's exported, externally-linkable
        // surface — an importer references it by its mangled name. Emit it with
        // EXTERNAL linkage so the symbol is global (not module-local `d`), so a
        // cross-module read binds to THIS definition at link time. The
        // definition (with its initializer) lives in the exporting module only.
        // #1309 / §22.13: a MUTABLE static is NOT compile-time-baked — it is
        // initialized at runtime in textual declaration order (its initializer is
        // stored by the synthesized sfinit), so a forward reference to it from an
        // earlier initializer observes the not-yet-stored state and the
        // partial-state guard fires rather than silently reading a baked value.
        // Only a `readonly` static keeps its literal baked in the global (forward
        // refs among readonly are a compile error per §22.13, so baking is sound).
        //
        // fix #10777 (§8.6 / §22.13, v0.362): a readonly static's literal is
        // baked ONLY when the folded constant IS the slot's own type.  A
        // VALUE-typed literal at an `Object` / interface slot is §8.6's BOXING
        // — a heap allocation made at RUN time — so it has no compile-time
        // constant to bake: the global starts null and the synthesized sfinit
        // stores the boxed value in textual order, exactly like any other
        // non-constant initializer.  The type-agreement test is the one the
        // generic-instantiation path already applies
        // (getOrCreateGenericInstStaticGlobal, #2899's "a caller's
        // `getType() == ty` comparison").
        llvm::Constant* fieldInitC = nullptr;
        bool baked = false;
        if (isReadonlyStaticField(fs) && fd && fd->initializer &&
            isConstantLiteralStaticInit(fd->initializer.get())) {
            llvm::Constant* folded = constInitFor(fd, ty);
            if (folded && folded->getType() == ty) {
                fieldInitC = folded;
                baked = true;
            }
        }
        if (!fieldInitC) fieldInitC = llvm::Constant::getNullValue(ty);
        // §22.13 / #10777: the bake decision is recorded here — declareStatics
        // is the ONE site that knows each slot's LLVM type — and every site
        // that must agree with it (the sfinit field/property skip tests,
        // needsRuntimeFieldInit, the init-progress slot numbering) reads this
        // answer instead of re-deriving it.
        staticInitBaked_[fs] = baked;
        auto* gv = new llvm::GlobalVariable(
            *module_, ty, /*isConstant=*/false,
            llvm::GlobalValue::ExternalLinkage,
            fieldInitC,
            "bz$" + cls + "$" + std::string(fs->name));
        staticGlobals_[fs] = gv;
    }

    // §23.1 (#743): a STATIC auto-property's backing storage is a module-level
    // global (instance auto-properties use field storage). Without it the
    // implicit get/set had nowhere to read/write — the getter returned 0 and
    // the setter was discarded. Allocate one global per static auto-property
    // (keyed on the PropertySymbol); the implicit get/set route to it via
    // staticFieldGlobal, exactly like a static field.
    for (const auto& sym : ctx_.symbols()) {
        auto* ps = dynamic_cast<const sema::PropertySymbol*>(sym.get());
        if (!ps || !isStaticAutoProperty(ps)) continue;
        // SEAM-ACCESSOR: this loop walks ctx_.symbols() only (never
        // imported -- SemaContext.hpp keeps importedSymbols_ separate), so
        // this symbol is always local and its `decl` is never null for an
        // imported one. #3152
        auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
        llvm::Type* ty = (pd && pd->type) ? lowerType(pd->type.get()) : i32();
        std::string cls = ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
        // §23.1 (#1146): a static auto-property may carry an inline initializer
        // (`static readonly property Total: int := 42`). Encode a CONSTANT
        // initializer as the global's LLVM initializer (mirroring a static
        // field's constInitFor) — without this the global was always
        // getNullValue and the property read 0. A NON-constant initializer is
        // emitted as a runtime store during static init (the loop below).
        //
        // fix #10777 (§8.6 / §22.13, v0.362): the same type-agreement rule the
        // static FIELD arm above applies — a value-typed literal at an
        // `Object` / interface slot is §8.6's runtime BOXING, not a
        // compile-time constant, so it is stored at runtime instead.  A static
        // auto-property bakes any constant-literal initializer regardless of
        // `readonly` (unlike a field), so the bake test here is the fold's
        // type agreement alone.
        llvm::Constant* initC = nullptr;
        bool baked = false;
        if (pd && pd->autoInitializer &&
            isConstantLiteralStaticInit(pd->autoInitializer.get())) {
            llvm::Constant* folded =
                constInitForExpr(pd->autoInitializer.get(), ty);
            if (folded && folded->getType() == ty) {
                initC = folded;
                baked = true;
            }
        }
        if (!initC) initC = llvm::Constant::getNullValue(ty);
        staticInitBaked_[ps] = baked;
        auto* gv = new llvm::GlobalVariable(
            *module_, ty, /*isConstant=*/false,
            llvm::GlobalValue::ExternalLinkage,
            initC,
            "bz$" + cls + "$" + std::string(ps->name) + "$prop");
        staticGlobals_[ps] = gv;
    }

    // §24 (#477 B6): a STATIC event's backing EventSource<T> is a static
    // owned field — give it a `ptr` global, null until program start. It is
    // allocated (bz_event_source_new) in Main's prologue alongside the static
    // constructors (§22.7) and read by eventSourcePtr. Synchronous events only
    // (async deferred, mirroring collectInstanceStorage). The global is
    // INTERNAL: a static event's backing source is not part of the cross-module
    // surface (external code reaches it only through the declaring class's
    // static accessor methods, not the field), and program-start init is
    // single-module here.
    for (const auto& sym : ctx_.symbols()) {
        auto* es = dynamic_cast<const sema::EventSymbol*>(sym.get());
        if (!es) continue;
        // SEAM-ACCESSOR: this loop walks ctx_.symbols() only (never
        // imported -- SemaContext.hpp keeps importedSymbols_ separate), so
        // this symbol is always local and its `decl` is never null for an
        // imported one. #3152
        auto* ed = dynamic_cast<const ast::EventDecl*>(es->decl);
        if (!ed || !ed->isStatic || ed->isAsync) continue;
        std::string cls = es->parent ? std::string(es->parent->name) : "";
        auto* gv = new llvm::GlobalVariable(
            *module_, ptrTy(), /*isConstant=*/false,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantPointerNull::get(ptrTy()),
            "bz$" + cls + "$" + std::string(es->name) + "$evt");
        staticEventGlobals_[es] = gv;
    }

    // §2.5 / §2.6 step 4 (issue #328 FINDING [3] BUG B): declare each IMPORTED
    // static field as an EXTERNAL global (declaration, no initializer) bound to
    // the dependency's exact mangled name (`bz$<Class>$<field>`, matching the
    // exporter above), so a cross-module read LOADS from the linked definition
    // rather than a fresh zero copy. This is the storage analogue of
    // declareImportedFunctions for methods; like it, it engages only when
    // imports were loaded, leaving the single-module path untouched.
    if (!ctx_.hasImports()) return;
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
        if (!fs || !isStaticField(fs) || staticGlobals_.count(fs)) continue;
        sema::TypeRef* tr = ctx_.importedMemberType(fs);
        llvm::Type* ty = tr ? lowerTypeRef(tr) : i32();
        std::string cls = fs->parent ? type_identity::mangledTypeName(fs->parent) : "";
        auto* gv = new llvm::GlobalVariable(
            *module_, ty, /*isConstant=*/false,
            llvm::GlobalValue::ExternalLinkage,
            /*Initializer=*/nullptr,  // external declaration: no definition here
            "bz$" + cls + "$" + std::string(fs->name));
        staticGlobals_[fs] = gv;
    }
}


llvm::Constant* Emitter::constInitFor(const ast::FieldDecl* fd, llvm::Type* ty) {
    return constInitForExpr(fd ? fd->initializer.get() : nullptr, ty);
}

llvm::Constant* Emitter::constInitForExpr(const ast::Expr* e, llvm::Type* ty) {
    // fix #2903 (§7.2 / §22.13 / §5.1, v0.240): a `readonly` STATIC field or
    // auto-property of nullable VALUE type BAKES its literal into the global's
    // LLVM initializer, and that slot is §7.2's tagged `{i8 hasValue; T}` struct
    // — but every literal arm below builds a constant of `ty` DIRECTLY, and
    // `ConstantInt::get` on a struct type is an unchecked `cast<IntegerType>`.
    // Measured on c7404bf, `public static readonly SQ: byte? := 200;` aborted
    // the compile: "Global variable initializer type does not match global
    // variable type! ptr @bz$…$SQ". Build the constant at the PAYLOAD type and
    // wrap it PRESENT, mirroring what the runtime store paths do
    // (coerceInitializerToSlot + wrapNullableValue). The shape test is #2888's
    // exact one (a LITERAL two-element struct tagged by the i8 hasValue byte —
    // every class/record/choice is a NAMED struct).
    //
    // The gate is `isConstantLiteralStaticInit` — the SAME predicate that
    // decides whether an initializer is baked at all — and not "`e` is not
    // `null`". Every other initializer (a `null` literal, a char literal, an
    // enum member access, `new …`) matches no arm below and falls through to
    // `getNullValue(ty)`, which for a tagged slot is exactly §7.2's `null`, and
    // whose textual-order RUNTIME store then supplies the real value
    // (`isBakedStaticFieldInit` is this same predicate). Wrapping those PRESENT
    // would bake a present-zero over §7.2's `null`.
    if (e && isConstantLiteralStaticInit(e)) {
        if (auto* nst = llvm::dyn_cast<llvm::StructType>(ty)) {
            if (nst->isLiteral() && nst->getNumElements() == 2 &&
                nst->getElementType(0) == nullablePrimHasValTy()) {
                llvm::Constant* pay =
                    constInitForExpr(e, nst->getElementType(1));
                if (pay && pay->getType() == nst->getElementType(1))
                    return llvm::ConstantStruct::get(
                        nst, {llvm::ConstantInt::get(nullablePrimHasValTy(), 1),
                              pay});
                // A payload shape no arm produced keeps §7.2's `null` rather
                // than a mistyped (verifier-rejected) constant.
                return llvm::Constant::getNullValue(ty);
            }
        }
    }
    if (e) {
        if (auto* lit = dynamic_cast<const ast::IntLiteralExpr*>(e)) {
            // fix #10777 (§8.6 / §22.13, v0.362): the INTEGER arms build their
            // constant against the REQUESTED type, and `ConstantInt::get` on a
            // non-integer type is an unchecked `cast<IntegerType>` inside LLVM
            // — so a literal at a slot that is NOT an integer type produced a
            // MISTYPED constant and the module failed the verifier ("Global
            // variable initializer type does not match global variable type!",
            // the `Object` case of #10777). `constInitShapeFits` is the guard
            // the generic-instantiation path already uses (#2899): when the
            // literal does not fit this slot there is NO constant to fold, and
            // the caller stores the initializer at RUNTIME instead. For an
            // `Object` / interface slot that runtime store is §8.6's BOXING.
            if (!constInitShapeFits(e, ty)) return nullptr;
            return llvm::ConstantInt::get(
                ty, static_cast<std::uint64_t>(parseIntLiteral(lit->text)),
                /*isSigned=*/true);
        }
        if (auto* b = dynamic_cast<const ast::BoolLiteralExpr*>(e)) {
            if (!constInitShapeFits(e, ty)) return nullptr;  // #10777, as above
            return llvm::ConstantInt::get(ty, b->value ? 1 : 0);
        }
        // CG24: float/double/decimal literal initializer for static float fields.
        if (auto* fl = dynamic_cast<const ast::FloatLiteralExpr*>(e)) {
            // §4.4 fix #521: a decimal literal (m/M suffix) → parse into the
            // .NET-compatible bz_decimal_t struct constant.
            if (!fl->text.empty()) {
                char last = fl->text.back();
                if (last == 'm' || last == 'M') {
                    std::string digits;
                    for (char c : fl->text) {
                        if (c == '_' || c == 'm' || c == 'M') continue;
                        digits.push_back(c);
                    }
                    uint32_t dec[4] = {0, 0, 0, 0};
                    bz_decimal_parse_cstr(digits.c_str(), dec, nullptr, nullptr);
                    llvm::StructType* dst = runtimeTypes_.decimalStructType();
                    return llvm::ConstantStruct::get(dst, {
                        llvm::ConstantInt::get(i32(), dec[0]),
                        llvm::ConstantInt::get(i32(), dec[1]),
                        llvm::ConstantInt::get(i32(), dec[2]),
                        llvm::ConstantInt::get(i32(), dec[3])
                    });
                }
            }
            std::string digits;
            for (char c : fl->text) {
                if (c == '_' || c == 'f' || c == 'F' || c == 'd' ||
                    c == 'D') continue;
                digits.push_back(c);
            }
            double v = digits.empty() ? 0.0 : std::strtod(digits.c_str(), nullptr);
            if (ty->isFloatTy())
                return llvm::ConstantFP::get(llvm::Type::getFloatTy(llvm_), (float)v);
            if (ty->isDoubleTy())
                return llvm::ConstantFP::get(llvm::Type::getDoubleTy(llvm_), v);
            // fix #10777 (§8.6 / §22.13, v0.362): the literal does not fit this
            // slot — there is NO constant to fold, and the caller stores the
            // initializer at runtime (a boxed value at an `Object` slot is
            // §8.6's runtime allocation, not a compile-time constant).
            return nullptr;
        }
        // CG27a: string literal initializer for static string fields.
        if (auto* sl = dynamic_cast<const ast::StringLiteralExpr*>(e)) {
            // lowerStringLiteral creates globals and returns a GV*.
            // Since we're in declareStatics (before emitMethod bodies),
            // the builder's insert point is not set — set it temporarily
            // to avoid assertion errors in CreateStore etc. The string
            // literal only creates globals (no instruction emission needed).
            if (!currentFn_) {
                // Create a temporary function context so lowerStringLiteral
                // can use builder_ safely (though it doesn't emit instructions).
                auto* strGV = lowerStringLiteralConst(sl->text, false);
                return strGV;
            }
            auto* strGV = lowerStringLiteralConst(sl->text, false);
            return strGV;
        }
        if (auto* vs = dynamic_cast<const ast::VerbatimStringExpr*>(e)) {
            auto* strGV = lowerStringLiteralConst(vs->text, true);
            return strGV;
        }
    }
    return llvm::Constant::getNullValue(ty);
}


llvm::Constant* Emitter::lowerStringLiteralConst(std::string_view text, bool verbatim) {
    auto cps = common::decodeStringLiteral(text, verbatim);
    uint8_t width = codePointsWidth(cps);
    llvm::Constant* dataArr = makeCodePointArray(cps, width);
    unsigned id = stringLiteralIdx_++;
    auto* dataGV = new llvm::GlobalVariable(
        *module_, dataArr->getType(), /*isConstant=*/true,
        llvm::GlobalValue::PrivateLinkage, dataArr,
        ".bz.str.data." + std::to_string(id));
    dataGV->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    dataGV->setAlignment(llvm::Align(width));
    auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
    llvm::Constant* lenC = llvm::ConstantInt::get(i64(), cps.size());
    llvm::Constant* widC = llvm::ConstantInt::get(i8Ty, width);
    // #422: constant global literal — SENTINEL rc (never retained/freed).
    llvm::Constant* strVal = llvm::ConstantStruct::get(
        runtimeTypes_.stringType(), {dataGV, lenC, widC, stringRcSentinel()});
    auto* strGV = new llvm::GlobalVariable(
        *module_, runtimeTypes_.stringType(), /*isConstant=*/true,
        llvm::GlobalValue::PrivateLinkage, strVal,
        ".bz.str." + std::to_string(id));
    return strGV;  // Constant pointer to the bz_string struct
}


// §22.12 / #738 (v0.361): mangle ONE type argument to the name fragment the
// per-instantiation static storage is keyed on (`bz$Counter$int$n`). A Named
// generic argument encodes its OWN type arguments recursively — otherwise
// `Counter<Box<int>>` and `Counter<Box<string>>` would both mangle their arg
// to "Box" and collide on a single `bz$Counter$Box$n` global, so writes to one
// instantiation would clobber the other (§22.12: "each distinct instantiation
// has its own static state").
//
// fix #7635: this lives in a member function (not in staticFieldGlobal's own
// lambda) so the per-instantiation-ensureinit site — buildSpecializedMethodFn,
// which must run the instantiation's lazy initialization before a static
// method's body — can compute the SAME fragment. The two MUST agree:
// an ensureinit keyed under a different fragment would be a SECOND guard over
// the same cell, and the initializer would run twice (§22.12 rule 1).
std::string Emitter::mangleTypeArgName(const sema::TypeRef* t) const {
    if (!t) return "t";
    if (t->kind == sema::TypeRef::Kind::Named && t->declaration) {
        std::string s(t->declaration->name);
        for (const sema::TypeRef* inner : t->genericArgs)
            s += "_" + mangleTypeArgName(inner);
        return s;
    }
    if (t->kind == sema::TypeRef::Kind::Primitive) {
        switch (t->primitive) {
            case sema::PrimitiveType::Bool:    return "bool";
            case sema::PrimitiveType::Char:    return "char";
            case sema::PrimitiveType::String:  return "string";
            case sema::PrimitiveType::Byte:    return "byte";
            case sema::PrimitiveType::SByte:   return "sbyte";
            case sema::PrimitiveType::Short:   return "short";
            case sema::PrimitiveType::UShort:  return "ushort";
            case sema::PrimitiveType::Int:     return "int";
            case sema::PrimitiveType::UInt:    return "uint";
            case sema::PrimitiveType::Long:    return "long";
            case sema::PrimitiveType::ULong:   return "ulong";
            case sema::PrimitiveType::Float:   return "float";
            case sema::PrimitiveType::Double:  return "double";
            case sema::PrimitiveType::Decimal: return "decimal";
            default:                           return "prim";
        }
    }
    return "t";
}


// fix #7635 / §22.12 / §22.13 (v0.361): the per-instantiation substitution for
// `ts` under the ACTIVE substitution — the tuple staticFieldGlobal's Path (A)
// computes (the llvm type, the identity token and the sema TypeRef of each of
// `ts`'s own type parameters) plus the recursive type-argument mangle.
//
// The tuple is RECORDED in genericInstArgsOf_, which is where
// genericInstSfinitFn looks up the instantiation's types when it lowers this
// instantiation's field initializers and materializes this instantiation's
// per-field globals.  Without the record, the per-instantiation sfinit — which
// runs BEFORE any field access (fix #7635: it runs in the specialized
// method's root scope, before the body) — has no other source for the instantiation's types and
// materializes the globals under an EMPTY substitution, while the body's own
// access later materializes them under the full one: TWO cells with the same
// name (LLVM renames the second), the initializer writing one and the body
// reading the other.  MEASURED: `G<int>.Run()` printing the static field
// printed 0, not the initializer's 9.
//
// Returns the type-argument mangle, or "" when the active substitution does
// not bind every one of `ts`'s type parameters CONCRETELY (Path (A)'s own
// allConcrete guard) — in that case the access falls back to the TEMPLATE-level
// global, which the PER-TYPE initializer owns, and there is no
// per-instantiation cell to guard.
std::string Emitter::registerGenericInstSubst(const sema::TypeSymbol* ts) {
    if (!ts) return {};
    std::vector<llvm::Type*> substTypes;
    std::vector<const void*> substIds;
    std::vector<const sema::TypeRef*> substSemaTys;
    std::string mangle;
    for (const sema::Symbol* gp : ts->genericParams) {
        auto sit = subst_.llvmTypes().find(gp->name);
        if (sit == subst_.llvmTypes().end()) continue;
        auto semaSit = subst_.semaTypes().find(gp->name);
        const sema::TypeRef* semaTy =
            (semaSit != subst_.semaTypes().end()) ? semaSit->second : nullptr;
        // The llvm type comes from subst_ (NOT lowerTypeRef), matching
        // Path (A)'s own choice — the per-instantiation key scheme is built on
        // it, and a different llvm type would key a DIFFERENT cell.
        substTypes.push_back(sit->second);
        substIds.push_back(type_identity::typeRefIdentityToken(semaTy));
        substSemaTys.push_back(semaTy);
        if (!mangle.empty()) mangle += "_";
        mangle += mangleTypeArgName(semaTy);
    }
    if (substTypes.empty()) return {};
    const bool allConcrete =
        std::all_of(substIds.begin(), substIds.end(),
                    [](const void* id) { return id != nullptr; });
    if (!allConcrete) return {};
    genericInstArgsOf_[GenericInstKey{ts, mangle}] =
        GenericInstArgs{substTypes, substIds, substSemaTys};
    return mangle;
}


llvm::GlobalVariable* Emitter::staticFieldGlobal(const ast::Expr& e) {
    // A static field reached either bare (`Count`) or qualified
    // (`Type.Count`, a member access) resolves to the same backing
    // global. Match on the field symbol; only static fields are in
    // staticGlobals_, so an instance field's FieldSymbol misses here
    // (and is handled by fieldAddr instead).
    auto* sym_raw = ctx_.exprSymbol(e);
    // §23.1 (#743): a static auto-property reads/writes its backing global
    // (keyed on the PropertySymbol), exactly like a static field. No generic
    // per-instantiation handling here (a generic static auto-property is a
    // separate, rarer case — the FieldSymbol path below covers generic fields).
    if (isStaticAutoProperty(sym_raw)) {
        auto it = staticGlobals_.find(sym_raw);
        return it == staticGlobals_.end() ? nullptr : it->second;
    }
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym_raw);
    if (!fs) return nullptr;

    // §22.12 / #536 / #697 / #701: each distinct instantiation of a generic class
    // must use its own static-field global (per §22.12: "each distinct
    // instantiation has its own static state"). The base declareStatics() global
    // is named `bz$Counter$n` and is shared — redirect to a per-instantiation
    // global named `bz$Counter$int$n` / `bz$Counter$string$n` etc.
    //
    // Two sources of type-argument information (tried in priority order):
    //   (B) The access is a MemberAccessExpr whose target carries CONCRETE type
    //       args in its sema-resolved TypeRef (kind=Named, genericArgs
    //       populated). Extract them FIRST, regardless of subst_ state.
    //       This handles: non-generic context (#697), AND a generic method body
    //       that accesses a DIFFERENT generic class's static (e.g. Wrapper<U>
    //       accessing Counter<int>.n: param "T" ∉ subst_.llvmTypes(){U→…}).
    //       #701.
    //   (A) Fallback (only when B found nothing): subst_ is active and
    //       the access is bare (unqualified, inside the owning class's own
    //       method body, e.g. `_count` from Counter<T>.Inc()).  Resolve via
    //       subst_ param-name lookup.  Per §22.12 / #536.
    if (fs->parent && !fs->parent->genericParams.empty()) {
        // Collect (llvmType, identityToken, mangleName) for each of the parent
        // class's generic params, from whichever source is active.
        std::vector<llvm::Type*> substTypes;
        std::vector<const void*> substIds;
        // #1116: also collect the sema TypeRef* for each arg so we can
        // recompute the concrete LLVM type for the field below.
        std::vector<const sema::TypeRef*> substSemaTys;
        std::string typeArgMangle;

        // §22.12 (#738): mangle one type argument to a name fragment. A Named
        // generic argument must encode its OWN type arguments recursively —
        // otherwise `Counter<Box<int>>` and `Counter<Box<string>>` both mangle
        // their arg to "Box" and collide on a single `bz$Counter$Box$n` global,
        // so writes to one instantiation clobber the other (§22.12: "each
        // distinct instantiation has its own static state").
        //
        // fix #7635: the fragment itself lives in `mangleTypeArgName` now, so
        // the per-instantiation-ensureinit site (buildSpecializedMethodFn)
        // can compute the SAME fragment for the same instantiation. The
        // two MUST agree: a per-instantiation ensureinit keyed under a
        // different fragment would be a SECOND guard over the same cell, and
        // the initializer would run twice (§22.12 rule 1).
        std::function<std::string(const sema::TypeRef*)> mangleTy =
            [&](const sema::TypeRef* t) -> std::string {
            return mangleTypeArgName(t);
        };

        // Helper: append one type argument (semaTy) to the four key vectors.
        auto appendTypeArg = [&](const sema::TypeRef* semaTy) {
            llvm::Type* llTy = semaTy ? lowerTypeRef(semaTy) : i32();
            substTypes.push_back(llTy);
            substIds.push_back(type_identity::typeRefIdentityToken(semaTy));
            substSemaTys.push_back(semaTy);  // #1116: track sema type for instTy
            if (!typeArgMangle.empty()) typeArgMangle += "_";
            typeArgMangle += mangleTy(semaTy);
        };

        // Path (B): §22.12 / #697 / #701: the access is a MemberAccessExpr
        // whose target IdentifierExpr carries CONCRETE type args in its
        // sema-resolved TypeRef (kind=Named, genericArgs populated).  Extract
        // those first — unconditionally, regardless of whether subst_ is
        // active.  This covers:
        //   • non-generic context (e.g. static Main): Counter<int>.n → #697.
        //   • generic method body with DIFFERENT param names (e.g. Wrapper<U>
        //     accessing Counter<int>.n): Path (A) would miss because "T" ∉
        //     subst_.llvmTypes(){U→string} — #701 fix.
        // The extraction is identical to the original #697 path; only the guard
        // `!subst_.llvmTypes().empty()` has been removed so it is reachable in
        // both contexts.
        {
            const sema::TypeRef* targetTR = nullptr;
            const ast::MemberAccessExpr* targetMa =
                dynamic_cast<const ast::MemberAccessExpr*>(&e);
            if (targetMa && targetMa->target)
                targetTR = ctx_.exprType(*targetMa->target);
            // §22.12 (v0.309, #5152): a BARE, non-generic type name used as
            // the qualifier (`E._c`, `class E: B<string>`) carries no
            // exprType at all — exprType is populated for a value
            // expression, and a plain type-name qualifier with no generic
            // argument list is never one (unlike `B<string>`, whose
            // argument list makes sema resolve and record a proper Named
            // TypeRef so the branch above already works). The established
            // fallback other inherited-member dispatch sites use for this
            // exact shape (LlvmBackend_Setup.cpp's
            // resolveSynthesizedDeserializeCallTarget,
            // `Emitter::tryLowerBuiltinClassCall`, `Emitter::lowerExprInner`)
            // is to
            // resolve the qualifier's SYMBOL instead and check whether it is
            // a TypeSymbol; synthesize a bare TypeRef (declaration only, no
            // generic args) from it, exactly as computeAncestorGenericSubst's
            // own `this`/`base`-keyword and bare-identifier callers already
            // do (LlvmBackend_Calls2.cpp's `synth` receivers above).
            sema::TypeRef bareTargetSynth;
            if (!targetTR && targetMa && targetMa->target) {
                if (auto* ts = dynamic_cast<sema::TypeSymbol*>(
                        ctx_.exprSymbol(*targetMa->target))) {
                    bareTargetSynth.kind = sema::TypeRef::Kind::Named;
                    bareTargetSynth.declaration = ts;
                    targetTR = &bareTargetSynth;
                }
            }
            // #723: a qualified self-type access `Box<T>.n` inside the
            // monomorphized body carries the UNRESOLVED param `T` (Named,
            // declaration==nullptr) as the target's genericArg, so appendTypeArg
            // would see a no-token type and Path (B) would fall through to the
            // template-level global — distinct from the external `Box<int>.n`'s
            // per-instantiation global. Resolve a bare param through the active
            // substitution (subst_.semaTypes()) first, mirroring
            // recordMemberTypeResolved; a genuinely unbound param (no active
            // substitution, e.g. the #715 sfinit case) still falls through.
            auto resolveArg = [&](const sema::TypeRef* arg) -> const sema::TypeRef* {
                if (!arg || subst_.semaTypes().empty()) return arg;
                if (arg->kind != sema::TypeRef::Kind::Named || arg->declaration)
                    return arg;
                if (arg->astNode && arg->astNode->name &&
                    arg->astNode->name->parts.size() == 1) {
                    auto it = substSemaFind(arg);
                    if (it != subst_.semaTypes().end() && it->second)
                        return it->second;
                }
                if (!arg->importedName.empty()) {
                    auto it = subst_.semaTypes().find(arg->importedName);
                    if (it != subst_.semaTypes().end() && it->second)
                        return it->second;
                }
                return arg;
            };
            if (targetTR && targetTR->kind == sema::TypeRef::Kind::Named &&
                    targetTR->declaration == fs->parent &&
                    targetTR->genericArgs.size() ==
                        fs->parent->genericParams.size()) {
                for (std::size_t i = 0; i < fs->parent->genericParams.size(); ++i)
                    appendTypeArg(resolveArg(targetTR->genericArgs[i]));
            } else if (targetTR && targetTR->kind == sema::TypeRef::Kind::Named &&
                    targetTR->declaration && targetTR->declaration != fs->parent) {
                // §22.12 (v0.309, #5152 — resolves the #4974 spec question): a
                // static field declared on a base class, named through a
                // DERIVED type (`D<string>._c` where `_c` is declared on
                // `B<T>` and `class D<T>: B<T>`), names the DECLARING type's
                // cell "at the substitution the base clause supplies" — "the
                // two spellings are one cell". Walk the base-clause chain from
                // the derived receiver (`targetTR`, e.g. `D<string>`) to
                // `fs->parent` (`B`) via the shared #2840
                // `computeAncestorGenericSubst` helper (the same vehicle
                // #4950's itable patch and every inherited-member dispatch
                // site use) and key the per-instantiation cell on THAT
                // substitution, so `D<string>._c` and `B<string>._c` resolve
                // to the same global.
                std::unordered_map<std::string_view, llvm::Type*> ancSubst;
                std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
                if (computeAncestorGenericSubst(targetTR, fs->parent, ancSubst,
                                                 ancSema)) {
                    const std::vector<std::string_view> parentParams =
                        sema::genericParamNames(fs->parent);
                    bool allBound = !parentParams.empty();
                    for (auto pn : parentParams) {
                        if (!ancSema.count(pn) || !ancSema[pn]) {
                            allBound = false;
                            break;
                        }
                    }
                    if (allBound) {
                        for (auto pn : parentParams)
                            appendTypeArg(ancSema[pn]);
                    }
                }
            }
        }

        if (substTypes.empty() && !subst_.llvmTypes().empty()) {
            // Path (A): fallback — inside a monomorphized generic method/class
            // body, and the access is bare (no MemberAccessExpr target, e.g.
            // `_count` from inside Counter<T>'s own method body).  Resolve each
            // of the parent's type params via subst_.  This path is only
            // reached when Path (B) found nothing, which happens exactly when the
            // access does NOT carry its own concrete type args (bare unqualified
            // access inheriting the enclosing instantiation).  Per §22.12 / #536.
            for (const sema::Symbol* gp : fs->parent->genericParams) {
                auto sit = subst_.llvmTypes().find(gp->name);
                if (sit == subst_.llvmTypes().end()) continue;
                auto semaSit = subst_.semaTypes().find(gp->name);
                const sema::TypeRef* semaTy =
                    (semaSit != subst_.semaTypes().end())
                        ? semaSit->second : nullptr;
                // Override llvmType from subst_ (not lowerTypeRef) to
                // match the original per-instantiation key scheme.
                substTypes.push_back(sit->second);
                substIds.push_back(type_identity::typeRefIdentityToken(semaTy));
                substSemaTys.push_back(semaTy);  // #1116: track sema type for instTy
                if (!typeArgMangle.empty()) typeArgMangle += "_";
                typeArgMangle += mangleTy(semaTy);  // #738: recursive
            }
        }

        // Only redirect if we found at least one bound parent type param AND
        // every type argument is a concrete (resolved) type — not an unresolved
        // generic type parameter.  An unresolved parameter produces a null
        // substId (typeRefIdentityToken returns nullptr when the TypeRef has
        // kind==Named but declaration==nullptr, which is exactly how a
        // GenericParamSymbol is encoded: GenericParamSymbol is not a TypeSymbol,
        // so TypeRef::declaration is left null).
        //
        // This guards against the #715 bug: inside a generic class's sfinit
        // body (emitStaticConstructorBody), a self-qualified access such as
        // `Registry<T>.seed` reaches Path (B) above with T still an unresolved
        // param.  Without this guard, a spurious per-instantiation global
        // `bz$Registry$t$seed` is created with zero-init and is never stored
        // into, producing the stale-zero read.  The template-level global
        // (returned by the fall-through below) IS correctly initialised first
        // in the sfinit sequence, so reading it is safe.  Per §22.12 / #715.
        bool allConcrete = std::all_of(substIds.begin(), substIds.end(),
                                       [](const void* id) { return id != nullptr; });
        if (!substTypes.empty() && allConcrete) {
            return getOrCreateGenericInstStaticGlobal(
                fs, substTypes, substIds, substSemaTys, typeArgMangle);
        }
    }

    auto it = staticGlobals_.find(fs);
    return it == staticGlobals_.end() ? nullptr : it->second;
}


// #1513 / §2.8.3 rule 4 / §2.8.4 rule 5: get-or-create the SHARED, LinkOnceODR,
// per-instantiation static-field global for `fs` under substitution
// (substTypes, substIds, substSemaTys, typeArgMangle) — the exact redirect
// condition/key staticFieldGlobal's generic branch computes. Factored out (of
// what used to be inline in staticFieldGlobal) so genericInstSfinitFn can also
// materialize a SIBLING field's per-instantiation global: one instantiation has
// ONE ensureinit covering every static field of that instantiation, mirroring
// the per-type design where one ensureinit covers a whole type's fields.
llvm::GlobalVariable* Emitter::getOrCreateGenericInstStaticGlobal(
        const sema::FieldSymbol* fs,
        const std::vector<llvm::Type*>& substTypes,
        const std::vector<const void*>& substIds,
        const std::vector<const sema::TypeRef*>& substSemaTys,
        const std::string& typeArgMangle) {
    // #738: include the recursive type-arg mangle in the key so nested
    // instantiations (Counter<Box<int>> vs Counter<Box<string>>), which
    // share llvm type `ptr` AND the per-declaration `Box` identity token,
    // resolve to DISTINCT per-instantiation globals (§22.12).
    auto key = std::make_pair(
        static_cast<const sema::Symbol*>(fs),
        std::make_pair(std::make_pair(substTypes, substIds), typeArgMangle));
    auto git = genericInstStaticGlobals_.find(key);
    if (git != genericInstStaticGlobals_.end()) {
        // #1513: refresh the instantiation bookkeeping even on a cache hit — a
        // SIBLING field may be the first to need genericInstArgsOf_ (touched
        // later than this field), and genericInstGlobalKeyOf_ is consulted at
        // every static-access call site to route to the right ensureinit.
        if (fs->parent) {
            GenericInstKey ik{fs->parent, typeArgMangle};
            genericInstArgsOf_[ik] = GenericInstArgs{substTypes, substIds,
                                                      substSemaTys};
            genericInstGlobalKeyOf_[git->second] = ik;
        }
        return git->second;
    }

    // First access for this (field, instantiation) pair — check
    // staticGlobals_ has the template-level global so we can copy its
    // type and initializer.
    auto baseIt = staticGlobals_.find(fs);
    if (baseIt == staticGlobals_.end()) return nullptr;
    llvm::GlobalVariable* base = baseIt->second;

    // #1513 / §2.8.3 rule 3: module-qualify the class component via #1488's
    // mangledTypeName ("<declaring-module>.<TypeName>") — required now that
    // this global is LinkOnceODR (below): two DIFFERENT modules each
    // declaring an unrelated generic class of the same bare name (two
    // libraries each declaring `public class Reg<T>`, say) must not
    // collide/merge just because both instantiate `<int>`. (An EARLIER
    // revision of this fix, written before rebasing onto the main that
    // carries #1488, used the bare name here as a documented interim step;
    // now that #1488's TypeSymbol::moduleName and type_identity::mangledTypeName
    // are available, use them directly — mirrors every other cross-module
    // symbol #1488 already qualifies.)
    // Name: bz$GBase.Reg$int$Hits — insert the type-arg mangle between the
    // module-qualified class name and the field name.
    std::string cls = type_identity::mangledTypeName(fs->parent);
    std::string fname = std::string(fs->name);
    std::string gname = "bz$" + cls + "$" + typeArgMangle + "$" + fname;

    // Create the per-instantiation global with the correct concrete type.
    //
    // §22.12 / #1116: the template-level global's LLVM type was lowered
    // from the field's UNSPECIALIZED type in declareStatics (no active
    // substitution there), so e.g. `owned T?` (T class-constrained) maps
    // to the placeholder {i8,i32} nullable-value-struct instead of the
    // concrete `ptr` for T=Cell.  Storing a class reference (ptr) into a
    // {i8,i32} global then loading it as {i8,i32} silently miscompiles
    // the pointer — the null-check reads the pointer's low byte (zero for
    // any heap-aligned alloc) as the hasValue tag, and the unwrapped
    // "value" is a 32-bit fragment of the address.  Recompute the
    // concrete LLVM type by temporarily installing the type-arg
    // substitution and calling lowerType, mirroring how a monomorphized
    // method body would see the field.  Per §22.12 / §28.5.
    llvm::Type* instTy = base->getValueType();
    auto* fieldDecl = dynamic_cast<const ast::FieldDecl*>(fs->decl);
    if (fieldDecl && fs->parent &&
        substSemaTys.size() == fs->parent->genericParams.size()) {
        auto savedSubst     = std::move(subst_.unscopedWrite().llvmTypes);
        auto savedSubstSema = std::move(subst_.unscopedWrite().semaTypes);
        for (std::size_t i = 0; i < fs->parent->genericParams.size(); ++i) {
            subst_.unscopedWrite().llvmTypes[fs->parent->genericParams[i]->name] =
                substTypes[i];
            if (substSemaTys[i])
                subst_.unscopedWrite().semaTypes[fs->parent->genericParams[i]->name] =
                    substSemaTys[i];
        }
        instTy = lowerType(fieldDecl->type.get());
        subst_.unscopedWrite().llvmTypes     = std::move(savedSubst);
        subst_.unscopedWrite().semaTypes = std::move(savedSubstSema);
    }
    //
    // §22.12 / #684: for an imported generic, the template-level global
    // is an external declaration created in declareStatics with nullptr
    // initializer (ExternalLinkage, no definition here). Calling
    // base->getInitializer() on such a global asserts in LLVM because
    // external declarations have no initializer. Use zero-init for the
    // per-instantiation copy — every module that touches this instantiation
    // computes the SAME zero-init deterministically (ODR-safe to merge, next).
    // Any non-trivial constant initializer only occurs for locally-defined
    // generics (non-imported), where base->hasInitializer() is always true.
    // When instTy differs from base->getValueType() (e.g. ptr vs
    // {i8,i32}), the base's typed initializer cannot be reused — use a
    // fresh null of the concrete type instead.
    const bool copiedFromBase =
        (instTy == base->getValueType() && base->hasInitializer());
    llvm::Constant* instInit = copiedFromBase
            ? base->getInitializer()
            : llvm::Constant::getNullValue(instTy);
    // fix #2899 (§22.12 rule 1 / §22.13 / §2.8.2 clause 2, v0.240): the
    // paragraph above is right that an imported generic's template-level global
    // has no initializer to copy — but "use zero-init" then SILENTLY DROPS the
    // one initializer shape that never reaches the runtime store either. A
    // `readonly` static's constant-literal initializer is BAKED into the backing
    // global (isBakedStaticFieldInit, #1309), and genericInstSfinitFn skips its
    // store for exactly that reason. Locally that composes: `base` carries the
    // baked constant and it is copied here. For an IMPORT both halves decline —
    // nothing to copy, and no store — so the field reads its zero forever.
    //
    // MEASURED on c7404bf, real two-module builds, single-module control = 107
    // in every row: `static readonly S: int := 107` read 0; `: bool := true`
    // read false; `: double := 107.5` read 0.0; `: long := 107` read 0; and
    // `: string := "abcdefg"` read a NULL string and SIGSEGV'd on `.Length`.
    // Generic RECORD and generic CLASS behaved identically, and the plain
    // `static` (mutable) spelling was correct throughout — so the axis is
    // `static` vs `static readonly`, not the record-vs-class one #2871 named.
    //
    // Restoring the bake here — rather than dropping the sfinit skip — is what
    // keeps the LinkOnceODR merge sound. `bz$<Cls>$<args>$<field>` and
    // `bz$...$sfinit` are BOTH LinkOnceODR and are merged INDEPENDENTLY, so a
    // program where the declaring module also instantiates this type can link
    // one module's global against the other module's sfinit. Making the sfinit
    // store instead would leave the pairing {importer's zero global, declaring
    // module's store-free sfinit} reading zero; baking makes EVERY module's
    // definition of the global carry the value, so every pairing is correct.
    //
    // The ODR-determinism claim below is preserved exactly for an
    // int/bool/float/decimal literal (the constants are byte-identical). For a
    // STRING literal the baked constant is a pointer to a module-private,
    // immutable, sentinel-refcount literal (lowerStringLiteralConst), so the
    // merged definitions are content-identical rather than byte-identical —
    // every merge outcome is the same string value, where today the outcomes
    // differ between the right string and a null dereference.
    if (!copiedFromBase && fieldDecl &&
        isBakedStaticFieldInit(fs, fieldDecl->initializer.get()) &&
        constInitShapeFits(fieldDecl->initializer.get(), instTy)) {
        if (llvm::Constant* baked =
                constInitForExpr(fieldDecl->initializer.get(), instTy);
            baked != nullptr && baked->getType() == instTy)
            instInit = baked;
    }
    // #1513 / §2.8.3 rule 4 / §2.8.4 rule 5: LinkOnceODR (not Internal) — "a
    // process contains exactly ONE copy of ... each type's ... static state
    // ... exactly one runtime identity ... regardless of how many compilations
    // emitted code for the type." Before this fix each importing module's
    // independent compilation created its OWN InternalLinkage `bz$Reg$int$Hits`
    // — two private, never-synchronized copies (#1513's "0/0, not even 1/1"
    // repro: neither copy is ever the ONE process-wide instance the runtime
    // initializer described below actually populates). ODR-safety: `instInit`
    // is deterministic from (fs, the concrete substitution) alone — every
    // consuming module's independently-compiled copy lowers the SAME field
    // declaration under the SAME substTypes to the SAME instTy/instInit, so
    // the merge is byte-identical (never an arbitrary pick among differing
    // definitions — the §2.8.3 rule 4 closing sentence's "duplicate code
    // copies ... permitted only where observationally indistinguishable"
    // requirement). The address stays significant (no unnamed_addr) — mirrors
    // the btd$<name> LinkOnceODR precedent above: every reader must land on
    // the SAME storage, not merely an equal-valued copy.
    auto* gv = new llvm::GlobalVariable(
        *module_, instTy, /*isConstant=*/false,
        llvm::GlobalValue::LinkOnceODRLinkage,
        instInit,
        gname);
    genericInstStaticGlobals_[key] = gv;
    if (fs->parent) {
        GenericInstKey ik{fs->parent, typeArgMangle};
        genericInstArgsOf_[ik] = GenericInstArgs{substTypes, substIds,
                                                  substSemaTys};
        genericInstGlobalKeyOf_[gv] = ik;
    }
    return gv;
}


// #1513 / §22.13: lazily build (once per instantiation, LinkOnceODR) the
// "sfinit" function that stores every one of `ts`'s non-constant static field
// initializers into instantiation `typeArgMangle`'s per-instantiation globals
// — the generic-instantiation counterpart of emitStaticConstructorBody's field
// loop (LlvmBackend_Setup.cpp, the "fix #582 / §22.13" loop), duplicated rather
// than reused because that function assumes a LOCAL, single-compilation-unit
// type and targets the TEMPLATE-level staticGlobals_ storage; this one targets
// the per-instantiation globals and is itself LinkOnceODR so every consumer's
// independently-compiled copy converges on ONE definition, matching
// getOrCreateGenericInstStaticGlobal's linkage above. T-independent
// initializers only (mirrors the #709 loop's own limitation: an initializer
// whose VALUE depends on the instantiation's type argument needs per-
// instantiation lowering that is not yet supported — tracked exactly like the
// existing local-generic limitation, not a new gap this fix introduces).
llvm::Function* Emitter::genericInstSfinitFn(const sema::TypeSymbol* ts,
                                             const std::string& typeArgMangle) {
    GenericInstKey key{ts, typeArgMangle};
    auto cached = genericInstSfinitFns_.find(key);
    if (cached != genericInstSfinitFns_.end()) return cached->second;

    // #1513: matches getOrCreateGenericInstStaticGlobal's naming choice above
    // — module-qualified via #1488's mangledTypeName.
    std::string base = type_identity::mangledTypeName(ts) + "$" + typeArgMangle;
    auto* voidFnTy = llvm::FunctionType::get(
        llvm::Type::getVoidTy(llvm_), {}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(
        voidFnTy, llvm::GlobalValue::LinkOnceODRLinkage,
        "bz$" + base + "$sfinit", module_.get());
    genericInstSfinitFns_[key] = fn;

    // This runs LAZILY, mid-emission of whatever body first touched this
    // instantiation's static state (e.g. while lowering an inlined generic
    // method's body) — unlike the per-type sfinit, which the top-level
    // declareStaticInitializers/run() pipeline builds before any method body
    // is emitted. Save the FULL caller context and restore it below, mirroring
    // LlvmBackend_Calls2.cpp's specialized-method-body lazy-build save/restore.
    llvm::Function* savedFn = currentFn_;
    llvm::BasicBlock* savedInsert = builder_.GetInsertBlock();
    llvm::Value* savedThis = currentThis_;
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRef = refParams_;
    auto savedOutOwned = outOwnedRecipients_;
    auto savedDispose = disposeStack_;
    // fix #8827 (§27.5 / §28.3, v0.359): the first touch of `G<Arg>`'s static
    // state can be an ARGUMENT of a caller's call, after a lambda argument
    // whose capture cells are pending in `lastLambdaCapturedCells_`; this
    // body's own calls must not consume them (disposeStack_ is empty here).
    PendingLambdaCellsScope pendingLambdaCells(*this);
    auto savedLoop = loopStack_;
    auto savedFinally = finallyStack_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::string_view savedCaughtName = currentCaughtName_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;
    const ast::Type* savedRetNode = currentReturnTypeNode_;
    auto savedSubst = subst_.llvmTypes();
    auto savedSubstSema = subst_.semaTypes();

    // Fresh per-function state, mirroring emitStaticConstructorBody's reset.
    currentFn_ = fn;
    currentReturnTypeNode_ = nullptr;
    currentThis_ = nullptr;
    locals_.clear();
    paramSlots_.clear();
    refParams_.clear();
    outOwnedRecipients_.clear();
    disposeStack_.clear();
    loopStack_.clear();
    finallyStack_.clear();
    propagateBB_ = nullptr;
    unwindTarget_ = nullptr;
    currentCaughtExc_ = nullptr;
    currentCaughtName_ = {};
    unwindScopeDepth_ = 0;
    diverged_ = false;

    // Install this instantiation's type-parameter substitution — every field
    // initializer below lowers under it (mirrors staticFieldGlobal's #1116
    // instTy recomputation / getOrCreateGenericInstStaticGlobal above).
    auto argsIt = genericInstArgsOf_.find(key);
    subst_.unscopedWrite().llvmTypes.clear();
    subst_.unscopedWrite().semaTypes.clear();
    if (argsIt != genericInstArgsOf_.end() &&
        argsIt->second.substTypes.size() == ts->genericParams.size()) {
        for (std::size_t i = 0; i < ts->genericParams.size(); ++i) {
            subst_.unscopedWrite().llvmTypes[ts->genericParams[i]->name] =
                argsIt->second.substTypes[i];
            if (argsIt->second.substSemaTys[i])
                subst_.unscopedWrite().semaTypes[ts->genericParams[i]->name] =
                    argsIt->second.substSemaTys[i];
        }
    }

    // §22.7 / §22.13: mirror emitStaticConstructorBody's propagate-block
    // preamble — any exception escaping the field initializers below is
    // wrapped in TypeInitializationException before returning, so
    // genericInstEnsureInitFn (which calls this function as an opaque callee,
    // exactly like emitEnsureInitFns calls the per-type sfinit) can rely on
    // bz_exc already holding a TIE on the failure path.
    auto* entryBB = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entryBB);
    propagateBB_ = llvm::BasicBlock::Create(llvm_, "sinit.propagate", fn);
    {
        auto* savedInsertLocal = builder_.GetInsertBlock();
        builder_.SetInsertPoint(propagateBB_);
        llvm::Value* origExc = builder_.CreateLoad(ptrTy(), emitExcSlot());
        auto vit = builtinVtable_.find("TypeInitializationException");
        if (vit != builtinVtable_.end()) {
            auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
            auto* retBB     = llvm::BasicBlock::Create(llvm_, "sinit.prop.ret",  fn);
            auto* notNullBB = llvm::BasicBlock::Create(llvm_, "sinit.prop.nn",   fn);
            auto* wrapBB    = llvm::BasicBlock::Create(llvm_, "sinit.prop.wrap", fn);
            llvm::Value* isNull = builder_.CreateICmpEQ(
                origExc, llvm::ConstantPointerNull::get(ptrTy()));
            builder_.CreateCondBr(isNull, retBB, notNullBB);

            builder_.SetInsertPoint(notNullBB);
            llvm::Value* vt = builder_.CreateLoad(ptrTy(), origExc);
            llvm::Value* isTie = builder_.CreateICmpEQ(vt, vit->second);
            builder_.CreateCondBr(isTie, retBB, wrapBB);

            builder_.SetInsertPoint(wrapBB);
            llvm::Value* tie = builder_.CreateCall(
                callocFn(),
                {builder_.getInt64(1), builder_.getInt64(kExcObjSize)});
            builder_.CreateStore(vit->second, tie);
            llvm::Value* innerSlot = builder_.CreateGEP(
                i8Ty, tie, builder_.getInt64(kExcInnerOffset));
            builder_.CreateStore(origExc, innerSlot);
            builder_.CreateStore(tie, emitExcSlot());
            builder_.CreateBr(retBB);

            builder_.SetInsertPoint(retBB);
            builder_.CreateRetVoid();
        } else {
            builder_.CreateRetVoid();
        }
        builder_.SetInsertPoint(savedInsertLocal);
    }

    // Store this instantiation's non-constant static field initializers into
    // the per-instantiation globals, in textual declaration order (§22.13).
    //
    // #1513 fix (a regression the gate caught, corrected here): this loop
    // USED TO discover fields by scanning genericInstStaticGlobals_ for
    // entries already created for (ts, typeArgMangle) — but that map only
    // contains whichever field(s) staticFieldGlobal had ALREADY redirected by
    // the moment this sfinit function is lazily built (on the FIRST touch of
    // ANY field of this instantiation, which caches the ensureinit/sfinit
    // pair for every SUBSEQUENT touch too). A generic class with TWO static
    // fields accessed in the same expression — e.g. `Mixed<int>.literal * 100
    // + Mixed<int>.computed` — touches `literal` first, which lazily builds
    // (and closes over) sfinit's body seeing ONLY `literal`'s entry;
    // `computed`'s per-instantiation global is created moments later by its
    // OWN access, but genericInstSfinitFn has already been finalized and
    // cached, so `computed`'s initializer is silently never stored — exactly
    // the "the non-constant field's initializer never runs" shape the gate's
    // canary (codegen_generic_static_nonconst_init_709 /
    // codegen_generic_static_sameclass_715, run alongside another producer
    // touching the same file) exposed. Iterating ts->members instead
    // discovers EVERY static field of the type upfront, regardless of touch
    // order, and getOrCreateGenericInstStaticGlobal below materializes each
    // one's per-instantiation global on demand (idempotent — a cache hit for
    // a field some OTHER access already redirected, a fresh creation
    // otherwise), closing the gap.
    //
    // Identity note: for a LOCALLY-declared generic (this loop's only
    // currently-supported case with a non-null fs2->decl, see the KNOWN GAP
    // below), ts->members holds the EXACT SAME FieldSymbol objects
    // declareStatics()/staticGlobals_ and every staticFieldGlobal redirect
    // are keyed by — SymbolCollection populates both from the one AST, no
    // reconstruction involved. For an IMPORTED generic, ts->members'
    // FieldSymbol objects come straight from ModuleLoader's metadata
    // reconstruction (the SAME objects staticGlobals_'s importedSymbols()
    // loop above uses) — also consistent identity; the KNOWN GAP below is
    // about decl being null for an import, a property of the FieldSymbol
    // itself, not an identity mismatch between collections.
    //
    // #1513 KNOWN GAP (tracked, not silently dropped — see the follow-up
    // filed alongside this fix): fs2->decl is null for every field reached
    // through an IMPORTED TypeSymbol. Field metadata
    // (ModuleMetadataBuilder::convertMember, "Static fields are exported as
    // EXTERNAL storage globals... they need no valueText here") never
    // carried the initializer EXPRESSION text across the artifact boundary —
    // only ctorBodyText/methodBodyText exist for that (§14/#662c, §14.1/
    // #783). So for an imported field this loop finds the entry but
    // fd/fd->initializer below are null and the store is skipped — the
    // per-instantiation global stays at its getOrCreateGenericInstStaticGlobal
    // zero-init. Consequence: the LINKAGE half of #1513 is fixed here (one
    // shared global, one shared guard, process-wide — verified: two
    // importers write/read the SAME storage), but a generic static's field
    // INITIALIZER only actually runs when the field is first touched from
    // the DECLARING module's own compilation (or, for a mutable field,
    // whenever any module first WRITES a real value into it) — exactly like
    // a same-module generic, where fs2->decl is populated and this loop's
    // store fires (verified). Closing this fully needs a metadata extension
    // mirroring ctorBodyText/methodBodyText for a generic class's static
    // field initializers; filed as a follow-up.
    std::vector<std::pair<int, std::pair<const sema::FieldSymbol*,
                                         llvm::GlobalVariable*>>> ordered;
    for (const sema::Symbol* m : ts->members) {
        auto* fs2 = dynamic_cast<const sema::FieldSymbol*>(m);
        if (!fs2 || !isStaticField(fs2)) continue;
        llvm::GlobalVariable* instGV2 = getOrCreateGenericInstStaticGlobal(
            fs2,
            argsIt != genericInstArgsOf_.end() ? argsIt->second.substTypes
                                                : std::vector<llvm::Type*>{},
            argsIt != genericInstArgsOf_.end() ? argsIt->second.substIds
                                                : std::vector<const void*>{},
            argsIt != genericInstArgsOf_.end()
                ? argsIt->second.substSemaTys
                : std::vector<const sema::TypeRef*>{},
            typeArgMangle);
        if (!instGV2) continue;  // no template-level global — nothing to init
        ordered.push_back({staticFieldInitIndex(fs2), {fs2, instGV2}});
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const auto& a, const auto& b) {
                         return a.first < b.first;
                     });
    for (auto& [idx, entry] : ordered) {
        const sema::FieldSymbol* fs2 = entry.first;
        llvm::GlobalVariable* instGV = entry.second;
        auto* fd = dynamic_cast<const ast::FieldDecl*>(fs2->decl);
        if (!fd || !fd->initializer) continue;
        const ast::Expr* initExpr = fd->initializer.get();
        // fix #10777 (§8.6 / §22.13, v0.362): the recorded bake decision — a
        // literal that does not fold into the slot's own type (a boxed value
        // at an `Object` slot) is NOT baked, so the per-instantiation global
        // needs this store exactly as the template-level one does.
        if (staticInitBaked(fs2)) continue;

        // #1513: collection-literal / inline-array static initializers are NOT
        // yet supported on the cross-module per-instantiation path (mirrors
        // the T-independent-only scope note above) — left zero-initialized
        // rather than risk a malformed store. A follow-up can extend this loop
        // exactly as emitStaticConstructorBody's #709 loop does for the local-
        // generic path, if/when a real case needs it.
        if (dynamic_cast<const ast::CollectionLiteralExpr*>(initExpr)) continue;

        llvm::Value* val = lowerExpr(*initExpr);
        if (!val) {
            // #2375 / #1386: this path used to SILENTLY `continue` when
            // lowerExpr could not lower an initializer kind, leaving the
            // per-instantiation global at its zero-init default — a silent
            // miscompile. The sibling per-type path (emitStaticConstructorBody's
            // own #1386 handling) reports an internal-error diagnostic for the
            // same shape; mirror it here so an unsupported initializer is a
            // clean compile error rather than a wrong value. This is the safety
            // net for #2375's sibling-type coverage extension: a class-typed
            // sibling (`new Box(42)`) lowers fine, but a sibling RECORD type's
            // reconstructed construction is not yet lowerable in this path
            // (sema reconstructs it cleanly; codegen cannot) — that shape now
            // errors here instead of silently zeroing the field, and is tracked
            // separately for proper support.
            ctx_.diagnostics().report(
                Severity::Error, initExpr->span.begin,
                "internal: lowerExpr returned null for an imported generic "
                "static field initializer — the initializer kind is not yet "
                "supported on the cross-module per-instantiation path (#1386)");
            continue;
        }
        // fix #4544 (§7.2 / §7.8 / §22.13, v0.306): mirror
        // emitStaticConstructorBody's #2903 coercion (this file, the "fix
        // #2903" comment ahead of its own field-init loop) here. For a
        // LOCALLY-declared generic class this loop is the ONLY runtime store
        // that ever reaches a per-instantiation static global: per the block
        // comment above genericInstSfinitFn, the template-level #709 loop
        // runs BEFORE any per-instantiation global exists (those are created
        // lazily on first touch, during method-body emission), so its own
        // genericInstStaticGlobals_ walk finds nothing to store into — this
        // lazily-built per-instantiation sfinit is what actually populates
        // `PK<int>.SF`. Without the §7.2 tagged-slot wrap, a nullable-VALUE-
        // typed field (`int?`, the two-field `{i8 hasValue; T}` aggregate)
        // receives a bare `lowerExpr` result (a plain `i32` for the literal
        // `105`) whose LLVM type never equals instGV's aggregate type, so the
        // #1116 guard just below silently skipped the store and the field
        // read back as the zero-initialized `{0, 0}` — `null` — exactly
        // issue #4544's `NullReferenceException` on `SF!`. Measured: fails
        // identically whether `SF` is mutable or `static readonly` with a
        // non-constant initializer (both take this same runtime-store path);
        // a non-nullable `int` sibling was unaffected (`i32` already equals
        // the slot type, so the pre-fix bare store was already correct).
        {
            const sema::TypeRef* fRt2 =
                fd->type ? ctx_.resolvedType(*fd->type) : nullptr;
            // fix #10777 (§8.6 / §22.13, v0.362): §8.6's BOXING — the §8.6
            // helper every sibling path uses (the instance-field initializer
            // path calls boxForTarget with the field's own declared type; the
            // local-decl, assignment, call-argument and return paths call it
            // with theirs).  It is a no-op unless the slot is an `Object` /
            // interface one, so every other shape here is untouched; for such a
            // slot it converts a value-typed initializer into its box, and a
            // function value into its object view (fix #5978 — the conversion
            // fnValForObjectTarget made on its own).
            val = boxForTarget(val, fRt2, initExpr);
            val = coerceInitializerToSlot(val, instGV->getValueType(),
                                          isUnsignedTargetExpr(*initExpr));
            if (fRt2 && isNullableValueTy(fRt2))
                val = coerceReturnToNullableValue(
                    val, fRt2, isUnsignedTargetExpr(*initExpr));
        }
        // #1116 guard, mirrors the #709 loop's getValueType() check: a
        // T-DEPENDENT initializer whose value type doesn't match this
        // instantiation's field type is skipped rather than mis-stored.
        if (val->getType() != instGV->getValueType()) continue;
        builder_.CreateStore(val, instGV);
        // fix #5884 (§22.12 rule 1 / §22.13, v0.334): record that THIS
        // instantiation's own once-guarded sfinit owns this field's cell, so
        // the #709 loop in emitStaticConstructorBody can stand down for it
        // rather than writing the same cell a second time under the per-TYPE
        // guard. See genericInstSfinitStored_'s declaration for the measured
        // shape (#5884) and why the two guards cannot both initialize.
        genericInstSfinitStored_[key].insert(
            static_cast<const sema::Symbol*>(fs2));
        // §22.13 (#1212): register an owned class/interface field for
        // program-exit disposal, exactly as emitStaticConstructorBody's #709
        // loop does. This runs exactly once (the guard in
        // genericInstEnsureInitFn ensures this whole function's body executes
        // exactly once process-wide), so registration cannot double-fire.
        if (isOwnedReferenceField(fs2) || isOwnedBuiltinExceptionField(fs2)) {
            // #5472: pass slot address. Phase A of bz_dispose_static_owned's
            // two-phase drain nulls it BEFORE Phase B frees, breaking external
            // reachability so a skipped disposal is a direct leak and visible to LSan.
            auto* regFn = runtime_.declare("bz_register_static_owned",
                                           llvm::Type::getVoidTy(llvm_),
                                           {ptrTy(), ptrTy()->getPointerTo()});
            auto* slotAddr = builder_.CreatePointerCast(
                instGV, ptrTy()->getPointerTo());
            builder_.CreateCall(regFn, {val, slotAddr});
        }
    }
    builder_.CreateRetVoid();

    // --- Restore the caller's context ---
    currentFn_ = savedFn;
    if (savedInsert) builder_.SetInsertPoint(savedInsert);
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals);
    paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRef);
    outOwnedRecipients_ = std::move(savedOutOwned);
    disposeStack_ = std::move(savedDispose);
    pendingLambdaCells.restore();  // fix #8827
    loopStack_ = std::move(savedLoop);
    finallyStack_ = std::move(savedFinally);
    propagateBB_ = savedProp;
    unwindTarget_ = savedUnwind;
    currentCaughtExc_ = savedCaught;
    currentCaughtName_ = savedCaughtName;
    unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    currentReturnTypeNode_ = savedRetNode;
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSubstSema);

    return fn;
}


// #1513 / #1391 / §22.12 rule 1 / §22.13: lazily build (once per instantiation,
// LinkOnceODR) the ensureinit function for generic type `ts`'s instantiation
// `typeArgMangle` — the generic-instantiation counterpart of emitEnsureInitFns,
// now brought to FULL parity with that function's #1391 hardening (atomic CAS
// + cross-domain blocking), per owner review: this guard's state is
// LinkOnceODR (genuinely shared cross-domain, unlike a per-process-private
// state), so a racing double-init here is REACHABLE, not theoretical, and
// §22.12 rule 1 ("a type's static initializer runs exactly once process-wide
// ... blocks until initialization completes") applies to it exactly as it
// does to the per-type case below.
//
// The guard's state/exc/owner globals are LinkOnceODR + module-and-
// instantiation-qualified (matching getOrCreateGenericInstStaticGlobal's
// static-STATE globals above), so the GUARD and the STATE it guards are
// deduplicated by the SAME linker merge — avoiding the "one shared state cell
// but two independent init flags" failure mode (each importer's own guard
// independently deciding to run the shared sfinit against an already-
// initialized shared cell — an ABA-style double-init that would silently
// violate §22.12 rule 1's "exactly once" in a NEW way even after the state
// global itself was fixed).
//
// bz_static_init_wait/notify (bezel_runtime_concurrency.cpp) are keyed by the
// STATE GLOBAL'S OWN ADDRESS in a process-wide registry (not by TypeSymbol or
// any compile-time identity) — this instantiation's LinkOnceODR `stateGV`
// merges to one address process-wide exactly like the per-type case's, so
// reusing the SAME wait/notify pair here (no new runtime entry points needed)
// is correct with no further plumbing: every domain touching THIS
// instantiation, in any importing module, resolves to the SAME registry entry.
llvm::Function* Emitter::genericInstEnsureInitFn(
        const sema::TypeSymbol* ts, const std::string& typeArgMangle) {
    GenericInstKey key{ts, typeArgMangle};
    auto cached = genericInstEnsureInitFns_.find(key);
    if (cached != genericInstEnsureInitFns_.end()) return cached->second;

    // #1513: matches getOrCreateGenericInstStaticGlobal's naming choice above
    // — module-qualified via #1488's mangledTypeName.
    std::string base = type_identity::mangledTypeName(ts) + "$" + typeArgMangle;
    auto* i8Ty = llvm::Type::getInt8Ty(llvm_);

    auto* stateGV = new llvm::GlobalVariable(
        *module_, i8Ty, /*isConstant=*/false,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantInt::get(i8Ty, 0), "bz$" + base + "$initstate");
    auto* excGV = new llvm::GlobalVariable(
        *module_, ptrTy(), /*isConstant=*/false,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantPointerNull::get(ptrTy()), "bz$" + base + "$initexc");
    // #1391 / §22.13 (v0.181): owner-thread tracking — the per-instantiation
    // counterpart of emitEnsureInitFns's ownerTidGV, same role: set (plain
    // store — same-thread-scoped use only, matching the per-type comment) by
    // whichever thread's CAS wins the uninit->in-progress claim, read back to
    // tell a same-thread re-entrant touch from a genuine cross-domain one.
    auto* ownerTidGV = new llvm::GlobalVariable(
        *module_, i64(), /*isConstant=*/false,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantInt::get(i64(), 0), "bz$" + base + "$initowner");
    auto* voidFnTy = llvm::FunctionType::get(
        llvm::Type::getVoidTy(llvm_), {}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(
        voidFnTy, llvm::GlobalValue::LinkOnceODRLinkage,
        "bz$" + base + "$ensureinit", module_.get());
    // fix #2948 / §22.13: publish the partially-built ensureinit BEFORE
    // genericInstSfinitFn lowers field initializers. A sibling static read in
    // an earlier initializer recursively asks for this same ensureinit; caching
    // only after sfinit was built created a second guard (`ensureinit.4`) with
    // independent state, which ran sfinit twice and overwrote First from 107 to
    // 200 after Second had been assigned. One instantiation has one guard.
    genericInstEnsureInitFns_[key] = fn;

    llvm::Function* sfinitFn = genericInstSfinitFn(ts, typeArgMangle);

    // #1391: the same process-wide runtime entry points emitEnsureInitFns
    // uses — a runtime function is declared once per module, so
    // whichever of the two functions runs first in a given compilation just
    // wins the declaration; both resolve to the SAME external symbol either
    // way (bezel_runtime_concurrency.cpp defines each exactly once).
    llvm::Function* tidFn = runtime_.declare("bz_current_thread_id", i64(), {});
    llvm::Function* waitFn =
        runtime_.declare("bz_static_init_wait", i8Ty, {ptrTy()});
    llvm::Function* notifyFn =
        runtime_.declare("bz_static_init_notify", llvm::Type::getVoidTy(llvm_), {ptrTy()});

    llvm::Function* savedFn = currentFn_;
    auto* savedInsert = builder_.GetInsertBlock();

    currentFn_ = fn;
    // Block layout mirrors emitEnsureInitFns exactly (entry/chkfail/tryclaim/
    // chkold/chkoldfail/chksame/crosswait/doinit/setfail/setdone/reraise/ret).
    auto* entry        = llvm::BasicBlock::Create(llvm_, "entry",      fn);
    auto* chkFailed     = llvm::BasicBlock::Create(llvm_, "chkfail",    fn);
    auto* tryClaim      = llvm::BasicBlock::Create(llvm_, "tryclaim",   fn);
    auto* chkOld        = llvm::BasicBlock::Create(llvm_, "chkold",     fn);
    auto* chkOldFailed  = llvm::BasicBlock::Create(llvm_, "chkoldfail", fn);
    auto* chkSameThread = llvm::BasicBlock::Create(llvm_, "chksame",    fn);
    auto* crossWait     = llvm::BasicBlock::Create(llvm_, "crosswait",  fn);
    auto* initB         = llvm::BasicBlock::Create(llvm_, "doinit",     fn);
    auto* failB         = llvm::BasicBlock::Create(llvm_, "setfail",    fn);
    auto* doneB         = llvm::BasicBlock::Create(llvm_, "setdone",    fn);
    auto* reraiseB      = llvm::BasicBlock::Create(llvm_, "reraise",    fn);
    auto* retB          = llvm::BasicBlock::Create(llvm_, "ret",        fn);

    // entry: fast DONE check — atomic ACQUIRE load, pairs with the RELEASE
    // stores in doneB/failB (#1391) so a domain observing state==2 also
    // observes every static-field write sfinit performed before that release.
    builder_.SetInsertPoint(entry);
    llvm::LoadInst* sLI = builder_.CreateLoad(i8Ty, stateGV, "state");
    sLI->setAlignment(llvm::Align(1));
    sLI->setAtomic(llvm::AtomicOrdering::Acquire);
    llvm::Value* s = sLI;
    llvm::Value* isDone =
        builder_.CreateICmpEQ(s, llvm::ConstantInt::get(i8Ty, 2));
    builder_.CreateCondBr(isDone, retB, chkFailed);

    builder_.SetInsertPoint(chkFailed);
    llvm::Value* isFailed =
        builder_.CreateICmpEQ(s, llvm::ConstantInt::get(i8Ty, 3));
    builder_.CreateCondBr(isFailed, reraiseB, tryClaim);

    // tryclaim: #1391 pattern — the UNINIT/IN-PROGRESS cases collapse to a
    // single atomic compare-exchange (0->1, strong, AcquireRelease-on-success
    // / Acquire-on-failure), closing the TOCTOU race a plain "load; if==0,
    // store 1" pair would have: two domains racing to first-touch this SAME
    // instantiation could otherwise both observe state==0 and both run
    // genericInstSfinitFn's function — a double-init, and (for an owned
    // field) a double bz_register_static_owned call. At most one domain's CAS
    // observes old==0 and wins (becomes the sole initializer, initB); every
    // other domain's CAS necessarily fails and dispatches on the ACTUAL
    // current value (never stale), exactly like the done/failed checks above.
    builder_.SetInsertPoint(tryClaim);
    llvm::Value* zero8 = llvm::ConstantInt::get(i8Ty, 0);
    llvm::Value* one8  = llvm::ConstantInt::get(i8Ty, 1);
    llvm::AtomicCmpXchgInst* cas = builder_.CreateAtomicCmpXchg(
        stateGV, zero8, one8, llvm::MaybeAlign(1),
        llvm::AtomicOrdering::AcquireRelease,
        llvm::AtomicOrdering::Acquire);
    llvm::Value* won = builder_.CreateExtractValue(cas, 1, "cas.won");
    builder_.CreateCondBr(won, initB, chkOld);

    builder_.SetInsertPoint(chkOld);
    llvm::Value* old = builder_.CreateExtractValue(cas, 0, "cas.old");
    llvm::Value* oldDone =
        builder_.CreateICmpEQ(old, llvm::ConstantInt::get(i8Ty, 2));
    builder_.CreateCondBr(oldDone, retB, chkOldFailed);

    builder_.SetInsertPoint(chkOldFailed);
    llvm::Value* oldFailed =
        builder_.CreateICmpEQ(old, llvm::ConstantInt::get(i8Ty, 3));
    builder_.CreateCondBr(oldFailed, reraiseB, chkSameThread);

    // chksame: old==1 (in-progress). §22.12 rule 1 / #1391: a SAME-thread
    // re-entrant touch (this instantiation's own initializer, transitively,
    // touching itself again — e.g. one static field's initializer reading a
    // sibling static of the SAME instantiation) proceeds immediately; a
    // genuine CROSS-domain touch on a DIFFERENT thread BLOCKS.
    builder_.SetInsertPoint(chkSameThread);
    llvm::Value* ownerTidLoad =
        builder_.CreateLoad(i64(), ownerTidGV, "cw.owner");
    llvm::Value* curTid = builder_.CreateCall(tidFn, {}, "cw.self");
    llvm::Value* sameThread = builder_.CreateICmpEQ(ownerTidLoad, curTid);
    builder_.CreateCondBr(sameThread, retB, crossWait);

    // crosswait: genuine cross-domain touch of an in-progress init — BLOCK
    // (§22.12 rule 1's second clause) until the owning thread's initializer
    // completes or fails, via bz_static_init_wait. The returned state is
    // always terminal (2 or 3); the wait loop never returns 1.
    builder_.SetInsertPoint(crossWait);
    llvm::Value* waited = builder_.CreateCall(waitFn, {stateGV}, "cw.state");
    llvm::Value* waitedFailed =
        builder_.CreateICmpEQ(waited, llvm::ConstantInt::get(i8Ty, 3));
    builder_.CreateCondBr(waitedFailed, reraiseB, retB);

    // doinit: state is already 1 (the winning CAS above set it); record the
    // owner thread (plain store — same-thread-scoped use only, matching the
    // per-type comment), then run sfinit with the same pre/post bz_exc
    // snapshot discipline as before.
    builder_.SetInsertPoint(initB);
    builder_.CreateStore(builder_.CreateCall(tidFn, {}, "owntid"), ownerTidGV);
    llvm::Value* preExc = builder_.CreateLoad(ptrTy(), emitExcSlot(), "gi.preexc");
    builder_.CreateCall(sfinitFn, {});
    llvm::Value* postExc = builder_.CreateLoad(ptrTy(), emitExcSlot(), "gi.postexc");
    llvm::Value* thrown = builder_.CreateICmpNE(preExc, postExc);
    builder_.CreateCondBr(thrown, failB, doneB);

    builder_.SetInsertPoint(doneB);
    // #1391: RELEASE store — publishes every static-field write sfinit just
    // performed together with the state transition, so another domain's
    // Acquire-ordered observation of state==2 is guaranteed to see the
    // completed initialization, not a torn or reordered view.
    {
        llvm::StoreInst* doneSI =
            builder_.CreateStore(llvm::ConstantInt::get(i8Ty, 2), stateGV);
        doneSI->setAlignment(llvm::Align(1));
        doneSI->setAtomic(llvm::AtomicOrdering::Release);
    }
    // #1391: wake any thread parked in bz_static_init_wait for this
    // instantiation — MUST come after the release store and before return.
    builder_.CreateCall(notifyFn, {stateGV});
    builder_.CreateBr(retB);

    // setfail: bz_exc holds the TypeInitializationException genericInstSfinitFn's
    // own propagate block already wrapped. #5872: cache the TIE itself and mark
    // it RUNTIME-OWNED (bz_exc_mark_runtime_owned, not bz_mark_exc_borrowed —
    // see emitEnsureInitFns's failB comment for why the thread-local borrowed
    // set is the wrong mechanism) — §22.7 requires this exact instance to be
    // rethrown on every later access, and the runtime-owned mark is what keeps
    // a catch-arm disposer from reclaiming it out from under the next access.
    builder_.SetInsertPoint(failB);
    llvm::Value* tie0 = builder_.CreateLoad(ptrTy(), emitExcSlot());
    builder_.CreateStore(tie0, excGV);
    builder_.CreateCall(
        runtime_.declare("bz_exc_mark_runtime_owned", llvm::Type::getVoidTy(llvm_),
                         {ptrTy()}),
        {tie0});
    // #1391: RELEASE store, same rationale as doneB — publishes the excGV
    // write just above (and the failed state itself) to any domain that
    // later observes state==3 via an Acquire load or bz_static_init_wait.
    {
        llvm::StoreInst* failSI =
            builder_.CreateStore(llvm::ConstantInt::get(i8Ty, 3), stateGV);
        failSI->setAlignment(llvm::Align(1));
        failSI->setAtomic(llvm::AtomicOrdering::Release);
    }
    // #1391: wake any waiter — an initializer that THREW still must publish
    // the failed state to every blocked cross-domain waiter, or they would
    // block forever.
    builder_.CreateCall(notifyFn, {stateGV});
    builder_.CreateBr(retB);

    // reraise: failed state — raise the CACHED TypeInitializationException
    // (§22.7 identity, #5872), mirroring emitEnsureInitFns's failedB. Reached
    // both from the fast chkfail path (state was already 3) and from crosswait
    // (bz_static_init_wait returned 3) — both leave excGV already populated
    // (by whichever domain's failB ran first), so both raise the SAME instance.
    builder_.SetInsertPoint(reraiseB);
    {
        // §31.2 (v0.357) "The chain is per raise, not per instance": the
        // owner's re-raise of the cached TIE clears its `SupersededChain`
        // first, so it records only the supersessions of this raise.
        llvm::Value* cachedTie = builder_.CreateLoad(ptrTy(), excGV);
        builder_.CreateCall(
            runtime_.declare("bz_exc_superseded_clear", llvm::Type::getVoidTy(llvm_),
                             {ptrTy()}),
            {cachedTie});
        builder_.CreateStore(cachedTie, emitExcSlot());
    }
    builder_.CreateBr(retB);

    builder_.SetInsertPoint(retB);
    builder_.CreateRetVoid();

    currentFn_ = savedFn;
    if (savedInsert) builder_.SetInsertPoint(savedInsert);
    return fn;
}


// #1513 / §22.13: emit a call to the per-instantiation ensureinit for `key`
// (found via genericInstGlobalKeyOf_ from a global staticFieldGlobal
// returned), then route a possible TypeInitializationException through the
// current unwind target — the generic-instantiation counterpart of
// emitEnsureStaticInit(TypeSymbol*); same pre/post bz_exc snapshot so a
// PRE-EXISTING in-flight exception (e.g. an unwind touching this instantiation
// mid-propagation) is never misattributed to this access.
void Emitter::emitEnsureGenericInstStaticInit(const GenericInstKey& key) {
    llvm::Function* fn = genericInstEnsureInitFn(key.first, key.second);
    llvm::Value* preExc =
        builder_.CreateLoad(ptrTy(), emitExcSlot(), "gsi.preexc");
    builder_.CreateCall(fn, {});
    llvm::Value* postExc =
        builder_.CreateLoad(ptrTy(), emitExcSlot(), "gsi.postexc");
    emitPendingCheckIf(builder_.CreateICmpNE(preExc, postExc, "gsi.raised"));
}


void Emitter::declareStructs() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (ts && ts->kind == ast::TypeDeclKind::Class) classStruct(ts);
    }
}


void Emitter::declareFunctions() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(sym.get());
        if (!ms) continue;
        // §14.1 / §2.5 / #783: an IMPORTED method must NOT be emitted as a
        // defined function here. Its template body lives (compiled) in the
        // defining module — emitting `bz$<Class>$<M>` again would multiply-define
        // that symbol at link time. Generic-class imported methods now carry a
        // re-parsed ast::MethodDecl (schema v5 methodBodyText) so callableInfo
        // succeeds, but that decl is for PER-INSTANTIATION inline monomorphization
        // at the call site (emitInlineGenericMethod), not for a standalone
        // definition. Skip every imported method (matching the pre-#783 behaviour,
        // which relied on callableInfo failing for the no-decl case).
        if (ctx_.isImported(ms)) continue;
        CallableInfo ci;
        if (!callableInfo(ms, ci) ||
            ci.bodyKind == ast::MethodBodyKind::Abstract)
            continue;

        // fix #6870 (§14.2 / §11.8, v0.343): the ERASED TEMPLATE's
        // signature must use the SAME representation of a reference-constrained
        // type parameter as its body (see lowerTypeRef's erased-template
        // fallback and pushErasedRefScope). The scope is pushed for this
        // method and popped afterwards, so a nested computation cannot see a
        // stale one.
        struct ErasedRefParamsGuard {
            Emitter& e;
            ErasedRefParamsGuard(Emitter& em, const sema::MethodSymbol* m) : e(em) {
                e.pushErasedRefScope(m);
            }
            ~ErasedRefParamsGuard() { e.popErasedRefScope(); }
        } erasedRefGuard(*this, ms);

        llvm::Type* retTy = isMain(ms) ? i32()
                                       : lowerType(ci.returnType);
        std::vector<llvm::Type*> paramTys;
        if (!symbol_queries::isStaticMethod(ms)) {
            // §26.1 (#433): an extension method's `this` is the EXTENDED type
            // — by value for a primitive/value receiver (i32 for `extension
            // int`, fixing the malformed-IR crash), by pointer for a class
            // (object pointer) or record (spilled value pointer).
            if (isExtensionMethod(ms)) {
                llvm::Type* thisTy = extensionThisType(ms, /*byPointer=*/nullptr);
                paramTys.push_back(thisTy ? thisTy : ptrTy());
            } else {
                // CG30 / §10.3 (#740): enum instance methods take the enum value
                // (its underlying integer, default i32) as `this`, not a pointer
                // — enums are value types.
                bool isEnumMethod = ms->parent &&
                    ms->parent->kind == ast::TypeDeclKind::Enum;
                paramTys.push_back(
                    isEnumMethod ? enumLlvmType(ms->parent) : ptrTy());
            }
        }
        // fix #633 / §33.4: Main(args: Array<string>) must match the C ABI
        // entry-point signature `int main(int argc, char** argv)`, NOT the
        // Bezel-typed `int main(ptr args)`.  The OS/C runtime passes `argc`
        // as an i32 and `argv` as a ptr; any other signature silently receives
        // the integer `argc` where the ptr is expected → immediate SIGSEGV.
        // The args Array<string> is constructed from (argc, argv) in the
        // function prolog (see emitMethodBody below) via bz_args_array.
        if (isMain(ms) && !ci.params->empty()) {
            paramTys.push_back(i32());  // argc
            paramTys.push_back(ptrTy());  // argv (char**)
        } else {
            for (const auto& p : *ci.params) {
                // fix #3095 / §4.7: lowerParamType, not lowerType — a `()`
                // parameter would otherwise be typed LLVM `void`, which
                // bindParameters' alloca turns into a SIGILL.
                paramTys.push_back(isByRefMod(p.modifier)
                                       ? ptrTy()  // CG50: ref/out by reference
                                       : lowerParamType(p.type.get()));
            }
        }
        auto* fnType = llvm::FunctionType::get(retTy, paramTys,
                                               /*isVarArg=*/false);
        // #2047: a method of a SYNTHESIZED auto-imported decl (`Result`, injected
        // into every unit) uses INTERNAL linkage — each module carries a private
        // copy, so external linkage collides (`multiple definition`) when modules
        // link. A user method keeps external linkage (the cross-module ABI).
        auto linkage = llvm::Function::ExternalLinkage;
        if (ms->parent)
            if (auto* ptd = dynamic_cast<const ast::TypeDecl*>(ms->parent->decl))
                if (ptd->isSynthesizedPrelude)
                    linkage = llvm::Function::InternalLinkage;
        auto* fn = llvm::Function::Create(
            fnType, linkage, functionName(ms), module_.get());
        methodFns_[ms] = fn;
    }

    // CG10: declare each instance constructor — `void(this, params...)`.
    for (const auto& sym : ctx_.symbols()) {
        auto* cs = dynamic_cast<sema::ConstructorSymbol*>(sym.get());
        if (!cs || cs->isStatic) continue;
        // SEAM-ACCESSOR: this loop walks ctx_.symbols() only (never
        // imported -- SemaContext.hpp keeps importedSymbols_ separate), so
        // this symbol is always local and its `decl` is never null for an
        // imported one. #3152
        auto* cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl);
        if (!cd) continue;
        std::vector<llvm::Type*> paramTys;
        paramTys.push_back(ptrTy());  // this
        for (const auto& p : cd->params) {
            // CG50 / §22.3 (#967): a `ref`/`out` constructor parameter is passed
            // by reference — the caller (lowerNew) passes the storage address, so
            // its slot type is a pointer, exactly as for a method ref/out param
            // (above). Without this the signature declared the value type while
            // lowerNew passed a pointer and bindParameters read through it as a
            // ref param → malformed IR.
            // fix #3095 / §4.7: lowerParamType — see the method loop above.
            paramTys.push_back(isByRefMod(p.modifier)
                                   ? ptrTy()
                                   : lowerParamType(p.type.get()));
        }
        auto* fnType = llvm::FunctionType::get(
            llvm::Type::getVoidTy(llvm_), paramTys, /*isVarArg=*/false);
        std::string cls = cs->parent ? type_identity::mangledTypeName(cs->parent) : "";
        auto* fn = llvm::Function::Create(
            fnType, llvm::Function::ExternalLinkage, ctorLinkageName(cls, cs->params, ctx_),
            module_.get());
        ctorFns_[cs] = fn;
    }

    // CG47 / fix #582 / §22.13: declare static initialisers.
    //
    // Two kinds exist per type (in order):
    //  (a) A synthesized "sfinit" void() function — emitted when the type has
    //      ≥1 non-constant static field initializer.  Evaluates those
    //      initializers in textual declaration order and stores each result
    //      into its backing global.  §22.13: "Within a single type, static
    //      fields are initialized in textual declaration order."
    //  (b) The user-written "cctor" void() function (§22.7) — emitted when
    //      the source declares `static constructor()`.  §22.13: "The static
    //      constructor, if any, runs after all static field initializers
    //      complete."
    //
    // We iterate ctx_.symbols() in declaration order so that, across types,
    // an earlier-declared type's sfinit+cctor always precede a later type's.
    // Within a single type, sfinit (if any) is inserted BEFORE cctor (if
    // any), satisfying the §22.13 ordering guarantee.  This works because
    // SymbolCollection adds a class's TypeSymbol BEFORE its member symbols
    // (constructors, fields), so the TypeSymbol and the synthesized sfinit
    // entry for it always precede the user-written ConstructorSymbol entry.
    //
    // Helper: does `t` have any static field OR static auto-property whose
    // initializer is NOT a compile-time constant (i.e. not handled by
    // constInitFor / constInitForExpr)?  Those need a runtime store emitted
    // by the synthesized sfinit function.
    //
    // fix #3749 (§23.1 / §22.13, v0.286): the auto-property arm was ENTIRELY
    // ABSENT — this helper only ever inspected `sema::FieldSymbol` members, so
    // a type whose only static state was a property-only `static readonly
    // property X: int := H.Get();` (no static FIELD at all) reported
    // "no runtime init needed", no sfinit function was ever created for it,
    // and the initializer never ran at module init OR on first access — the
    // static cell stayed at its §7.9 zero default forever (#3749's own
    // measured single-module repro, unrelated to import/export carriage).
    // The CONSTANT-foldable case (`:= 42`) already worked (#1146): it is
    // baked straight into the backing global's LLVM initializer by
    // declareStatics's constInitForExpr call, unconditionally — a static
    // auto-property bakes a constant literal regardless of `readonly`,
    // unlike isBakedStaticFieldInit's field rule (see declareStatics's own
    // comment), so the gate below is the bare `isConstantLiteralStaticInit`
    // predicate rather than `isBakedStaticFieldInit`.
    auto needsRuntimeFieldInit = [&](const sema::TypeSymbol* t) -> bool {
        for (const sema::Symbol* m : t->members) {
            auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
            if (fs && isStaticField(fs)) {
                // SEAM-ACCESSOR: needsRuntimeFieldInit's `t` (its only call
                // site is the ctx_.symbols() loop just below) is always
                // local. #3152
                auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
                // #1309 / §22.13: only a readonly static's literal initializer
                // is baked (constInitFor); a mutable static's literal
                // initializer needs a runtime store in textual order, so it
                // does NOT skip here.
                //
                // fix #10777 (§8.6 / §22.13, v0.362): the bake decision is the
                // one declareStatics recorded (a literal that does not fold
                // into the slot's own type — a boxed value at an `Object` slot
                // — is stored at runtime), so this gate reads the SAME answer
                // the sfinit field loop's skip test reads.
                if (fd && fd->initializer && !staticInitBaked(fs))
                    return true;  // non-constant field initializer found
            }
            auto* ps = dynamic_cast<const sema::PropertySymbol*>(m);
            if (ps && isStaticAutoProperty(ps)) {
                // SEAM-ACCESSOR: needsRuntimeFieldInit's `t` (its only call
                // site is the ctx_.symbols() loop just below) is always
                // local, exactly like the FieldSymbol arm above. #3152
                auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
                if (pd && pd->autoInitializer && !staticInitBaked(ps))
                    return true;  // non-constant auto-property initializer found
            }
        }
        return false;
    };
    // Track which types already have a synthesized sfinit so we do not
    // double-emit one when the same TypeSymbol appears multiple times.
    std::unordered_set<const sema::TypeSymbol*> sfInitEmitted;
    auto* voidFnType = llvm::FunctionType::get(
        llvm::Type::getVoidTy(llvm_), {}, /*isVarArg=*/false);
    for (const auto& sym : ctx_.symbols()) {
        // (a) Synthesized sfinit: emitted just before the user cctor entry for
        //     the same type, so field inits run first.
        if (auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get())) {
            if (!sfInitEmitted.count(ts) && needsRuntimeFieldInit(ts)) {
                sfInitEmitted.insert(ts);
                std::string cls(ts->name);
                auto* fn = llvm::Function::Create(
                    voidFnType, llvm::Function::InternalLinkage,
                    "bz$" + cls + "$sfinit", module_.get());
                staticCtors_.push_back({nullptr, ts, fn});
                sfinitFnOf_[ts] = fn;  // #720: index for ensureinit
            }
        }
        // (b) User-written cctor.
        if (auto* cs = dynamic_cast<sema::ConstructorSymbol*>(sym.get())) {
            if (!cs->isStatic) continue;
            // SEAM-ACCESSOR: this loop walks ctx_.symbols() only (never
            // imported -- SemaContext.hpp keeps importedSymbols_ separate), so
            // this symbol is always local and its `decl` is never null for an
            // imported one. #3152
            if (!dynamic_cast<const ast::ConstructorDecl*>(cs->decl)) continue;
            std::string cls = cs->parent ? type_identity::mangledTypeName(cs->parent) : "";
            auto* fn = llvm::Function::Create(
                voidFnType, llvm::Function::ExternalLinkage,
                "bz$" + cls + "$cctor", module_.get());
            staticCtors_.push_back({cs, cs->parent, fn});
            if (cs->parent) cctorFnOf_[cs->parent] = fn;  // #720
        }
    }

    // #720 / §22.13 / §22.7: build the lazy `bz$<T>$ensureinit()` functions for
    // every non-generic type with static state. Emitted here (after the sfinit/
    // cctor declarations exist) so static-access sites can call them.
    emitEnsureInitFns();

    // CG13 / §28.2: declare, for every class, the public idempotent Dispose
    // `void(this)` (vtable slot 2, CG35-itable) AND an unguarded "DisposeCore" that runs the
    // destructor + owned-field auto-disposal + base-core chain. The public
    // Dispose flag-guards a single call to its core (run-once, §28.6); the base
    // chain (§28.4 step 3) targets the base CORE so the per-object flag — set
    // once at the most-derived public entry — never short-circuits a base
    // level's destructor.
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || ts->kind != ast::TypeDeclKind::Class) continue;
        auto* fnType = llvm::FunctionType::get(
            llvm::Type::getVoidTy(llvm_), {ptrTy()}, /*isVarArg=*/false);
        // #2047 follow-up 2: a SYNTHESIZED builtin class (`ts->decl == nullptr` —
        // a value-builtin like Range/DateTime materialized on demand by
        // SemaContext::builtinClassSym, NOT a type DECLARED in this module) is a
        // per-module private helper: its (no-op, value-type) `Dispose` is
        // referenced only by that module's own internal `vt$<T>` vtable, never
        // across the module ABI. External linkage collides
        // (`multiple definition of bz$Range$Dispose`) whenever two modules link —
        // and the auto-imported `Result`'s own `case`-body exhaustiveness check
        // synthesizes `Range` in EVERY module, making the clash universal. Emit it
        // INTERNAL (each module a private copy); a user/imported class (decl !=
        // null) keeps the external cross-module ABI. Mirrors the DisposeCore/init
        // exported-only-when-public gating just below.
        bool synthesizedBuiltin = ts->decl == nullptr;
        auto* fn = llvm::Function::Create(
            fnType,
            synthesizedBuiltin ? llvm::Function::InternalLinkage
                               : llvm::Function::ExternalLinkage,
            "bz$" + type_identity::mangledTypeName(ts) + "$Dispose", module_.get());
        disposerFns_[ts] = fn;
        // §2.5 / §2.6 / §28.4 step 3 (issue #328 / #103): the DisposeCore (the
        // unguarded destructor + owned-field disposal + base-core chain) is
        // EXTERNAL for a PUBLIC, non-generic class, because a LOCAL class deriving
        // from this imported base must chain to THIS core (not the flag-guarded
        // public Dispose, which the most-derived disposal has already tripped) so
        // the base destructor + base owned fields run within the single guarded
        // most-derived disposal. A non-public/generic type keeps INTERNAL linkage
        // (single-module codegen and private types unchanged); only genuinely
        // exported types widen the link surface, matching the vt$/init pattern.
        bool exportedCore = ts->visibility == ast::Visibility::Public &&
                            ts->genericParams.empty();
        auto* coreFn = llvm::Function::Create(
            fnType,
            exportedCore ? llvm::Function::ExternalLinkage
                         : llvm::Function::InternalLinkage,
            "bz$" + type_identity::mangledTypeName(ts) + "$DisposeCore", module_.get());
        disposerCoreFns_[ts] = coreFn;

        // fix #3470 / §28.12 step 2 (v0.283): a class that implements
        // `IAsyncDisposable` also gets `bz$<C>$DisposeReclaim` — the run-once-
        // guarded {owned-field cascade + base chain} with the class's own
        // destructor body omitted. It is what `await using` calls after the
        // awaited `DisposeAsync` returns ("the runtime invokes physical
        // reclamation as the second step of the implicit `Dispose()` it issues
        // after `DisposeAsync` returns; the destructor body that would normally
        // run in the synchronous path is skipped"). Before this, that site
        // emitted a bare `free(obj)` and stranded the whole owned subtree.
        //
        // POPULATION, deliberately narrow and keyed on the SAME fact the
        // disposal site keys on: `asyncDisposableDisposeAsyncOf(ts)` (fix
        // #7531, §28.12 / §14.2 rule 1, v0.350 — formerly the name-only
        // `findMethodByName(ts, "DisposeAsync")`) is exactly the lookup
        // `registerUsingDisposal` performs to resolve `d.disposeAsyncFn` and
        // declareVtables Pass D performs for the run-time entry, so a class
        // gets a reclaim function iff an `await using` on it can reach the
        // async arm. A generic class is excluded — its owned-field
        // classification is per-instantiation (the #816/#2019
        // specialized-disposer machinery), so the shared template body would be
        // wrong; such a head degrades to the full synchronous reclamation at
        // the disposal site. INTERNAL linkage: this is not part of the §2.5
        // cross-module surface (an imported head degrades the same way).
        if (ts->genericParams.empty() && asyncDisposableDisposeAsyncOf(ts)) {
            auto* reclaimFn = llvm::Function::Create(
                fnType, llvm::Function::InternalLinkage,
                "bz$" + type_identity::mangledTypeName(ts) + "$DisposeReclaim", module_.get());
            disposerReclaimFns_[ts] = reclaimFn;
        }

        // §2.5 / §2.6 / §22.8 (issue #328 item 2+3): a PUBLIC, non-generic class
        // gets an EXPORTED `bz$<Type>$init(ptr this)` — the §22.8 step-1+2
        // initializer (vtable install + field initializers) an importer calls
        // cross-module. (Item 2's vtable install + item 3's non-foldable field
        // init both ride this single exported symbol.) A generic template's
        // initialization is per-instantiation (no stable linkable symbol) and a
        // non-public type is not part of the importable construction surface, so
        // neither is exported — single-module codegen and private types are
        // unchanged, and only genuinely-exported types widen the link surface.
        if (ts->visibility == ast::Visibility::Public &&
            ts->genericParams.empty()) {
            auto* initFn = llvm::Function::Create(
                fnType, llvm::Function::ExternalLinkage,
                "bz$" + type_identity::mangledTypeName(ts) + "$init", module_.get());
            initFns_[ts] = initFn;
        }
    }

    // §2.5 / §2.6 step 4 (issue #328 inc 3): declare each IMPORTED method as an
    // EXTERNAL function (declare, not define) so a cross-module call resolves
    // against the dependency's object at link time. The mangled name matches
    // ModuleMetadataBuilder's emitter (functionName: `bz$<Class>$<method>`), so
    // B's call to A.f binds to A's emitted symbol. Imported symbols live in the
    // SemaContext's IMPORTED list (not `ctx_.symbols()`), so the loops above —
    // which both declare AND emit bodies — never touched them; this is the only
    // codegen path that engages imports, and only when imports were loaded.
    // §26.5 step 2 (#2573): an extension-only dependency registers its
    // `public extension` methods in importedSymbols_ but no exported types, so
    // hasImports() is false — OR in hasImportedExtensions() or the imported
    // `bz$ext$<T>$<M>` is never declared and the call lowers to a zero/null
    // value (the latent #2491 "return-value expression failed to lower").
    if (ctx_.hasImports() || ctx_.hasImportedExtensions()) declareImportedFunctions();

    // §2.5 / §2.6 / §28.4 (issue #328 item 1): declare each IMPORTED class's
    // external `bz$<Type>$Dispose` and register it in disposerFns_, so a `using
    // var`/owned local of an imported type is RECOGNIZED as disposable (the
    // disposal-registration and disposal-emit gates both consult disposerFns_)
    // and discharged at scope end. The registered function is only a membership
    // gate + a linkable declaration: the actual scope-end disposal dispatches
    // DYNAMICALLY through the object's vtable slot 2 (emitDisposeAndReclaim),
    // which the imported vtable (installed by bz$<Type>$init) routes to the
    // exporter's real Dispose — so the destructor runs cross-module exactly once.
    // Imported entries are NEVER emitted a body (the run() loop skips imported
    // types; this is a declaration only).
    if (ctx_.hasImports()) {
        for (sema::Symbol* sym : ctx_.importedSymbols()) {
            auto* ts = dynamic_cast<sema::TypeSymbol*>(sym);
            if (!ts || ts->kind != ast::TypeDeclKind::Class) continue;
            if (disposerFns_.count(ts)) continue;
            auto* fnType = llvm::FunctionType::get(
                llvm::Type::getVoidTy(llvm_), {ptrTy()}, /*isVarArg=*/false);
            auto* fn = llvm::Function::Create(
                fnType, llvm::Function::ExternalLinkage,
                "bz$" + type_identity::mangledTypeName(ts) + "$Dispose", module_.get());
            disposerFns_[ts] = fn;
            // §2.5 / §2.6 / §28.4 step 3 (issue #328 / #103): also declare the
            // imported class's external DisposeCore, so a LOCAL class deriving
            // from this imported base chains its disposal to the base's destructor
            // (emitBaseDisposeChain calls disposerCoreFns_[base]). Without it the
            // base destructor + base owned fields never run on the derived's
            // disposal. The exporter emits it with EXTERNAL linkage for public,
            // non-generic classes; declare it under the same condition so we never
            // emit an external reference the dependency does not define.
            if (!disposerCoreFns_.count(ts) &&
                ts->visibility == ast::Visibility::Public &&
                ts->genericParams.empty()) {
                auto* coreFn = llvm::Function::Create(
                    fnType, llvm::Function::ExternalLinkage,
                    "bz$" + type_identity::mangledTypeName(ts) + "$DisposeCore",
                    module_.get());
                disposerCoreFns_[ts] = coreFn;
            }
        }
    }
}

// fix #7055 (§14.1 / §2.8.2, v0.340): the generic parameters whose NAMES are
// in scope for an IMPORTED declaration — the member's own §14.1 parameters and
// the ones its declaring type contributes. An imported type-parameter
// reference has no `ast::Type` node (there is no AST in the importer), so the
// name is carried in `TypeRef::importedName` (ModuleLoader's `convert`).
static void collectImportedTemplateParamNames(
    const sema::MethodSymbol* ms,
    std::vector<std::string_view>& out) {
    auto add = [&out](const std::vector<sema::Symbol*>& ps) {
        for (sema::Symbol* p : ps) {
            auto* gp = dynamic_cast<const sema::GenericParamSymbol*>(p);
            if (gp) out.push_back(gp->name);
        }
    };
    if (ms) {
        add(ms->genericParams);
        if (ms->parent) add(ms->parent->genericParams);
    }
}

// fix #7055 (§14.1 / §2.8.2, v0.340): true when `rt` is a reference to one of
// the generic type parameters in `params` — the erased-placeholder shape an
// imported generic declaration's signature carries. `headOut` receives the
// matched name.
//
// An imported generic method is called through the DEFINING module's
// erased-placeholder template (§2.8.2 clause 2: "An external instantiation
// behaves identically to a same-module instantiation"), so the importer's
// declaration of it must be the TEMPLATE's signature. The template lowers a
// type-parameter reference to the i32 placeholder, and its NULLABLE form to
// the placeholder nullable struct {i8 hasValue; i32 value} — the rule
// `lowerTypeRef` states for an unspecialized template body. `lowerTypeRef`
// applies that rule to a LOCAL type-parameter reference (which carries an
// `ast::Type` node); an IMPORTED one carries no AST, so the nullable branch
// cannot fire and the nullability was DROPPED: the importer declared `T?` as
// a bare i32 against the exporter's {i8, i32}.
//
// ⚠ THE NAME ALONE IS NOT THE TEST, and the caller must check it. A type
// parameter may be spelled like a reserved built-in — §14.1 "Type-parameter
// names" admits a type parameter named like an ordinary type, and §2.7 rule 1
// finds the type parameter first — so `M<IntPtr>(x: IntPtr): IntPtr?` declares
// a type parameter named `IntPtr`. The defining module's template lowers that
// reference to the BUILT-IN's own layout (lowerTypeRef's built-in arms answer
// before the type-parameter fallback reaches the i32 placeholder), and the
// importer's declaration must lower it the SAME way, or the two modules
// disagree on the ABI of one symbol: the importer declared {i8, i32} against
// the exporter's {i8, i64}, and the call read the exporter's result as a
// different struct — a SILENT wrong value (0 instead of 14), which §2.8.2
// clause 2 forbids ("An external instantiation behaves identically to a
// same-module instantiation of the same generic at the same arguments").
// The caller therefore applies `isBuiltinTypeRefName` to `headOut` and leaves
// such a reference to `lowerTypeRef`, which is the path that produced the
// exporter's own layout.
static bool importedTypeNamesGenericParam(
    const sema::TypeRef* rt,
    const std::vector<std::string_view>& params,
    std::string_view& headOut) {
    headOut = {};
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
    if (rt->declaration) return false;
    std::string_view head = rt->importedName;
    if (head.empty() && rt->astNode && rt->astNode->name &&
        !rt->astNode->name->parts.empty())
        head = rt->astNode->name->parts[0];
    if (head.empty()) return false;
    for (std::string_view n : params)
        if (n == head) {
            headOut = head;
            return true;
        }
    return false;
}

// §2.5 (issue #328 inc 3): see the call site in declareFunctions(). One external
// `llvm::Function` per imported method, registered in methodFns_ so the call
// path (directCall) finds it. The body-emit loop iterates methodFns_ but
// emitFunctionBody early-returns for an imported method (callableInfo fails: no
// ast::MethodDecl), so no body is ever emitted for an external.
void Emitter::declareImportedFunctions() {
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
        if (!ms || methodFns_.count(ms)) continue;
        // fix #10785 (§12.1 / §2.8.2 / §2.8.3 rule 4, v0.363): a VTABLE-SLOT
        // PLACEHOLDER (see `isVtableSlotPlaceholder`) is declared under the
        // EXPORTER's own linkage name with an OPAQUE function type. Its slot
        // must hold the exporter's implementation: §2.8.2 keeps a
        // non-exported member's implementation the exporter's, and the
        // exporter's own `this.Hidden(...)` reads that slot of a consumer's
        // DERIVED class's vtable (left NULL, the call jumped to address 0).
        // The name is `functionName(ms)`, whose signature-key suffix the
        // importer renders from the wire's parameter spellings exactly as
        // the exporter did (sema/MemberSignatureKey.hpp), so no signature
        // type is LOWERED — lowering one would hit the "cannot lower
        // imported Named type" refusal for the hidden type it names. The
        // declaration is only ever an ADDRESS stored in a vtable: the
        // consumer cannot call the member (§13.1) nor override it (it cannot
        // repeat a signature naming a type it cannot see, §12.1), so the
        // opaque type is never called through. An ABSTRACT placeholder has
        // no body anywhere, so it gets no declaration (its slot stays empty
        // in the exporter's own vtable too).
        if (isVtableSlotPlaceholder(ms)) {
            bool isAbstractPlaceholder = false;
            for (auto mod : ms->modifiers)
                if (mod == "abstract") isAbstractPlaceholder = true;
            if (isAbstractPlaceholder) continue;
            auto* opaqueTy = llvm::FunctionType::get(
                llvm::Type::getVoidTy(llvm_), {ptrTy()}, /*isVarArg=*/false);
            methodFns_[ms] = llvm::Function::Create(
                opaqueTy, llvm::Function::ExternalLinkage, functionName(ms),
                module_.get());
            continue;
        }
        // Reconstruct the function type from the imported signature. Static
        // methods take no implicit receiver; instance methods take a `this`
        // pointer as the leading parameter (matching declareFunctions above).
        sema::TypeRef* retRef = ctx_.importedReturnType(ms);
        llvm::Type* retTy = retRef ? lowerTypeRef(retRef)
                                   : llvm::Type::getVoidTy(llvm_);
        // fix #7055 (§14.1 / §2.8.2, v0.340): the imported method's ABI is
        // the defining module's erased-placeholder template, whose NULLABLE
        // type-parameter form is the placeholder nullable struct
        // {i8 hasValue; i32 value} — the same struct `lowerTypeRef` builds for
        // a local template body. Declaring it as a bare i32 (what the
        // nullability-dropping imported path answered) made the importer's
        // call read the exporter's {i8, i32} result as an int: the first word
        // of the struct, i.e. the hasValue tag plus padding — a garbage
        // value — while the SEMANTIC type of the expression stayed `int?`, so
        // the `??` path extracted field 0 of an i32 and crashed bezelc
        // (SIGSEGV in llvm::Value::setName, from an extractvalue with a null
        // result type).
        std::vector<std::string_view> tmplParams;
        collectImportedTemplateParamNames(ms, tmplParams);
        // fix #7055 (§14.1 / §2.8.2, v0.340): the placeholder applies to a
        // type parameter whose name is NOT a reserved built-in — a parameter
        // named like a built-in (`M<IntPtr>`) is lowered by the DEFINING
        // module's template to the built-in's own layout, so the importer
        // declares it the same way (see the recognizer's comment).
        std::string_view retHead;
        if (importedTypeNamesGenericParam(retRef, tmplParams, retHead) &&
            retRef->nullable && !isBuiltinTypeRefName(retHead))
            retTy = nullablePrimStructTy(sema::PrimitiveType::Int);
        std::vector<llvm::Type*> paramTys;
        // #735: an imported ENUM instance method's `this` is the enum's
        // underlying integer (i32), passed BY VALUE — matching the exporter's
        // CG30 lowering — NOT a pointer. Declaring it as ptr made the importer's
        // call pass a ptr where the exported `bz$Enum$M(i32)` expects an i32, so
        // the receiver was read as garbage. Mirror enumTypeOf/CG30.
        if (!symbol_queries::isStaticMethod(ms)) {
            // §26.1 (#735 part B1): an imported EXTENSION method's `this` is the
            // EXTENDED type, shaped exactly as the exporter shaped it in
            // declareFunctions — by value for a primitive/enum receiver, by
            // pointer for a class/interface/record. Using ptrTy() here would
            // pass a pointer where `bz$ext$int$M(i32)` expects the value.
            if (isExtensionMethod(ms)) {
                llvm::Type* thisTy = extensionThisType(ms, /*byPointer=*/nullptr);
                paramTys.push_back(thisTy ? thisTy : ptrTy());
            } else {
                // §10.3 (#740): the enum's underlying width (default i32, and i32
                // for an imported enum whose metadata omits the underlying type).
                bool isEnumMethod =
                    ms->parent && ms->parent->kind == ast::TypeDeclKind::Enum;
                paramTys.push_back(
                    isEnumMethod ? enumLlvmType(ms->parent) : ptrTy());
            }
        }
        for (sema::Symbol* p : ms->params) {
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(p);
            sema::TypeRef* pt = ps ? ps->resolvedDeclType : nullptr;
            // fix #3095 / §4.7: lowerParamTypeRef — the imported face of the
            // same `()`-parameter substitution declareFunctions makes.
            llvm::Type* pTy = pt ? lowerParamTypeRef(pt) : i32();
            // fix #7055 (§14.1 / §2.8.2, v0.340): the parameter side of the
            // erased-placeholder ABI — see the return type above. The
            // exporter's template takes a nullable type parameter as
            // {i8 hasValue; i32 value}; declaring it as a bare i32 made the
            // importer pass a raw int where the callee read a tagged struct.
            std::string_view paramHead;
            if (importedTypeNamesGenericParam(pt, tmplParams, paramHead) &&
                pt->nullable && !isBuiltinTypeRefName(paramHead))
                pTy = nullablePrimStructTy(sema::PrimitiveType::Int);
            paramTys.push_back(isByRefMod(ps ? ps->modifier : std::string_view())
                                   ? ptrTy()
                                   : pTy);
        }
        auto* fnType = llvm::FunctionType::get(retTy, paramTys,
                                               /*isVarArg=*/false);
        // #2047: a method of a SYNTHESIZED auto-imported decl (`Result`, injected
        // into every unit) uses INTERNAL linkage — each module carries a private
        // copy, so external linkage collides (`multiple definition`) when modules
        // link. A user method keeps external linkage (the cross-module ABI).
        auto linkage = llvm::Function::ExternalLinkage;
        if (ms->parent)
            if (auto* ptd = dynamic_cast<const ast::TypeDecl*>(ms->parent->decl))
                if (ptd->isSynthesizedPrelude)
                    linkage = llvm::Function::InternalLinkage;
        auto* fn = llvm::Function::Create(
            fnType, linkage, functionName(ms), module_.get());
        methodFns_[ms] = fn;
    }
    // fix #4022 (§22.7 / §12.8 / §2.5 / §2.8.3 rule 4, v0.294): pre-declare
    // every IMPORTED constructor upfront, mirroring `declareImportedFunctions`
    // above for methods. Two reasons:
    //
    //   (1) LLVM's `Function::Create` adds a `.1`, `.2`, … suffix when a name
    //       is reused on a different signature — so an importer that lazy-
    //       declares one ctor (e.g. on the first `new T(args)` it lowers) gets
    //       the unsuffixed `bz$<cls>$ctor` for THAT arity and a `.1` for the
    //       next, while the EXPORTER's loop declared them in source order —
    //       so the importer's call to `bz$<cls>$ctor` resolves to whichever
    //       arity the exporter declared first, not the arity the call wanted.
    //       MEASURED pre-fix: `new Lib4022J.Widget4022J()` against a `class`
    //       with `constructor() this(99); constructor(c: int) ...;` — the
    //       importer declared the 0-arg ctor with no suffix, the exporter's
    //       1-arg ctor had the unsuffixed name, and the call passed no `99`,
    //       so `Count` was set from a register's garbage and `Render` returned
    //       16 instead of 99. Same shape reproduced on a record.
    //
    //   (2) Without pre-declaration, the record-side fix at
    //       `Emitter::lowerNew` (LlvmBackend_Exprs2.cpp, fix #4022) can't
    //       run — it needs the
    //       call to land on the SAME LLVM `Function` object the linker
    //       resolves to the exporter's compiled ctor.
    //
    // Declaring every imported ctor in `importedSymbols()` order (load order,
    // which mirrors the exporter's source order through the metadata's
    // member-by-member emit) makes the suffix assignments agree end to end.
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* cs = dynamic_cast<sema::ConstructorSymbol*>(sym);
        if (!cs || cs->isStatic || ctorFns_.count(cs)) continue;
        std::vector<llvm::Type*> paramTys;
        paramTys.push_back(ptrTy());  // this
        for (sema::Symbol* p : cs->params) {
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(p);
            sema::TypeRef* pt = ps ? ps->resolvedDeclType : nullptr;
            // fix #3095 / §4.7: lowerParamTypeRef — the imported-ctor face
            // (matching declareImportedFunctions's method loop above).
            paramTys.push_back(isByRefMod(ps ? ps->modifier
                                              : std::string_view())
                                   ? ptrTy()
                                   : (pt ? lowerParamTypeRef(pt) : i32()));
        }
        auto* fnType = llvm::FunctionType::get(
            llvm::Type::getVoidTy(llvm_), paramTys, /*isVarArg=*/false);
        std::string cls = cs->parent ? type_identity::mangledTypeName(cs->parent) : "";
        auto* fn = llvm::Function::Create(
            fnType, llvm::Function::ExternalLinkage,
            ctorLinkageName(cls, cs->params, ctx_), module_.get());
        ctorFns_[cs] = fn;
    }
}

// §2.5 / §22.9 (issue #503): emit a named, ExternalLinkage getter function for
// every public non-virtual non-indexer PropertySymbol on every public non-generic
// local class OR RECORD. The function `bz$<Class>$<Prop>$propget(ptr %this) -> T`
// has the same signature as the virtual-property accessor
// (ensurePropertyAccessorFn), which is InternalLinkage. A separate ExternalLinkage
// wrapper is used so the importer can call it without touching the (potentially
// inlined) local accessor.
//
// The body calls `ensurePropertyAccessorFn(ts, ps, /*isSet=*/false)` (which does
// the real work and caches the getter) — then the wrapper just tail-calls it.
// If ensurePropertyAccessorFn returns nullptr (abstract with no body) the
// wrapper is not emitted; abstract non-virtual properties don't exist in practice
// but guard for safety.
//
// Virtual / override / abstract properties already dispatch via the vtable (the
// slot carries the concrete accessor). Only plain, non-virtual getters need a
// stable cross-module symbol. Static properties have no `this` parameter and are
// handled separately by the static-field path; they're excluded here.
//
// fix #2474 (§9.2/§23.1/§23.2, v0.235): originally CLASS-only. A RECORD's computed
// (arrow/block) property has no storage slot for the importer to GEP directly
// (unlike an auto-property, whose imported read goes through the #2478
// storage-layout path instead and never reaches this function at all) — the
// only way to read it cross-module is a real function call, exactly as for a
// class. This function's own body-building delegate, ensurePropertyAccessorFn,
// was ALREADY fully general here (it declares `this` as `ptr` unconditionally,
// see its own comment, and its `classStruct(cls)` call already routes to
// `recordStruct` for a Record — LlvmBackend_Layout.cpp classStruct, "CG29: a
// record has no vtable header; route to recordStruct"): only THIS gate excluded
// records. Pre-fix, `declareImportedPropertyGetters` (the importer-side twin,
// which does NOT filter by kind) still declared an `ExternalLinkage` reference
// to `bz$<Record>$<Prop>$propget` for an imported record's computed property —
// so a program that reached that call site (post this commit's OTHER fix, the
// by-value record-receiver spill a few lines below in LlvmBackend_Exprs.cpp)
// hit an `undefined reference` LINK error, because no module ever DEFINED that
// symbol for a record. Confirmed by direct before/after testing during this
// fix: the record receiver-spill fix alone was necessary but not sufficient.
//
// Deliberately still `Class || Record`, NOT `Enum`: `declareImportedProperty
// Getters` (the importer-side declaration, below) has no kind filter either,
// so an enum's expression-bodied property (§10.4) is already declared here
// too — but the importer-side spill fix (LlvmBackend_Exprs.cpp) intentionally
// does NOT route an enum's scalar `i32` receiver into this call (see that
// fix's own comment) because widening this gate to `Enum` needs its own
// verification that ensurePropertyAccessorFn's enum `this` handling is
// correct through this NEW external-stub calling convention, which is out
// of #2474's record-scoped remit — filed separately rather than guessed at
// here (CLAUDE.md rule 4).
void Emitter::emitExportedPropertyGetters() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || (ts->kind != ast::TypeDeclKind::Class &&
                    ts->kind != ast::TypeDeclKind::Record)) continue;
        if (ts->visibility != ast::Visibility::Public) continue;
        // fix #2894 (§2.5 / §2.8.3 rule 4 / §13 / §23 / §14.1, v0.240): a public
        // GENERIC class's instance property accessors ARE exported, where they
        // previously were not. The importer's own half
        // (declareImportedProperty{Getters,Setters}) never carried a generic
        // gate, so it already DECLARED `bz$<GenericClass>$<Prop>$propget` — the
        // asymmetry was invisible only because nothing ever created a
        // RELOCATION to it. #2894's itable fill does, and an itable is an
        // INITIALIZED GLOBAL: an unresolved slot is a link error at every
        // consumer, including one that never dispatches. The body emitted here
        // is the ERASED `T -> i32` template accessor, which is exactly what the
        // importer is allowed to call: buildImportedGenericVtable installs it
        // ONLY for an instantiation whose layout matches that template.
        for (sema::Symbol* m : ts->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps || ps->isIndexer) continue;
            // Skip override/abstract/static — they have other dispatch paths
            // (or no body at all). Virtual, NON-OVERRIDE, NON-ABSTRACT
            // properties are now exported too — see the fix #3231 banner
            // below.
            if (symbol_queries::isVirtualProperty(ps)) {
                // An `override` of a virtual base property carries the same
                // body kind as the base (the override's body is the entry
                // the importer's `derived-class slot` needs), so we still
                // want its OWN direct entry exported too. But emitExported
                // already iterates ts->members, where ts is the declaring
                // class — every `override` here has the same `ps->name` as
                // its base member, and emitting a SECOND wrapper with the
                // SAME mangling as the base would collide. Filter overrides
                // out at this gate: they don't need a fresh export (the
                // base class's exporter already emits the symbol), and the
                // override's body lives behind vtable dispatch on the
                // derived side, which is what `lowerVirtualPropertyGet`
                // already loads.
                //
                // An `abstract` virtual member has NO body to wrap — its
                // slot in the OWNER's vtable is legitimately null (#3190
                // itself documents this), and emitting a stub that just
                // re-returned null would mislead the importer into a
                // defined-but-empty symbol. Decline before the wrapper is
                // created (mirrors the getter-only / setter-only shapes
                // below).
                bool isOverride = false;
                bool isAbstract = false;
                for (auto mod : ps->modifiers) {
                    if (mod == "override") isOverride = true;
                    if (mod == "abstract") isAbstract = true;
                }
                if (isOverride || isAbstract) continue;
            }
            bool isStatic = false;
            for (auto mod : ps->modifiers) if (mod == "static") isStatic = true;
            if (isStatic) continue;
            // Only public properties are part of the cross-module surface.
            if (ps->visibility != ast::Visibility::Public) continue;
            // Only getters — properties with no getter (setter-only, §22.9) skip.
            // SEAM-ACCESSOR: ts is drawn from ctx_.symbols() (never
            // imported), and its `members` are that local type's own collected
            // members -- never imported. #3152
            auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
            if (!pd) continue;
            // Derive the return type.
            llvm::Type* valTy = lowerType(pd->type.get());
            if (!valTy) valTy = i32();
            std::string clsName = type_identity::mangledTypeName(ts);
            std::string propName = std::string(ps->name);
            std::string mangled = "bz$" + clsName + "$" + propName + "$propget";
            // Avoid double-declaration if the function was already created
            // (shouldn't happen, but guard).
            if (module_->getNamedValue(mangled)) continue;
            auto* fnTy = llvm::FunctionType::get(valTy, {ptrTy()}, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::GlobalValue::ExternalLinkage, mangled, *module_);
            // Emit the body: call ensurePropertyAccessorFn to get the concrete
            // getter (arrow or block), then forward the result.
            // ensurePropertyAccessorFn requires the current emitter state; save/
            // restore it exactly as other synthesized functions do.
            llvm::Function* innerFn =
                ensurePropertyAccessorFn(ts, ps, /*isSet=*/false);
            if (!innerFn) {
                // No concrete getter body (abstract or interface with no body).
                // Erase the incomplete declaration so the module stays valid.
                fn->eraseFromParent();
                continue;
            }
            // fix #5342 (§2.5 "library import" / §23.2 "deferred visibility" /
            // §14.1 "owner substitution" / §28.9 "fresh-class disposal",
            // v0.313): THIS STUB IS A DISPATCH SITE, exactly like a vtable or
            // itable slot, and it was the only one of the three with no
            // ownership normalization. A vtable/itable slot read is normalized
            // by ensureVirtualStringGetterOwnershipThunk, and the call site
            // compensates with isPlusOneStringProducer's `dynamicSlot`
            // unconditional-`+1` fast path; this stub forwarded
            // ensurePropertyAccessorFn's result with a bare CreateRet and
            // NOTHING compensated on the importer side, because an imported
            // PropertySymbol has no ast::PropertyDecl (`ModuleLoader` never
            // reconstructs a body-less imported PropertyDecl) — so
            // isPlusOneStringProducer's body-inspection arm answered null and
            // classified EVERY cross-module getter read as a borrow. The
            // consequence was direction-asymmetric:
            //
            //   * a FRESH-bodied getter (`=> "l" + _f`, a +1 producer) handed
            //     the importer a reference nobody would ever release — 400
            //     allocations over 200 reads of one imported property;
            //   * a borrow-bodied getter (`=> _f`, +0) stayed correct, because
            //     the borrow classification happened to match.
            //
            // Fixing only the producer direction (releasing the extra
            // reference in the stub) is the UNSOUND direction — the returned
            // value is the sole owner of a heap string, so dropping it here
            // hands the importer a dangling pointer. The sound direction is the
            // one the vtable path already established and this now mirrors
            // verbatim: the stub normalizes the hand-back to a guaranteed +1,
            // and isPlusOneStringProducer classifies an imported-stub read as
            // +1 (both halves changed together in this commit).
            //
            // `allowNullableResult = true` is what makes the `string?` spelling
            // work here. It is SAFE HERE and only here because the stub's
            // importer-side callers are all non-dispatching direct calls whose
            // classification this same commit updates in lockstep — unlike the
            // vtable/itable slots, whose overrides' bodies are genuinely
            // uninspectable at the call site (the reason #5290 declined the
            // nullable case there). A `string?` accessor lowers the same
            // result value, so the same forward+retain normalizes it.
            //
            // The thunk is a SEPARATE function: `innerFn` is
            // ensurePropertyAccessorFn's memoized body, SHARED with `base.P`
            // static dispatch and with the itable-fill paths, whose callers
            // independently re-inspect the same statically-known body. The
            // normalization therefore rides on this wrapper's forwarding call
            // alone and leaves the shared body's own ABI untouched — the same
            // separation ensureVirtualStringGetterOwnershipThunk's own
            // declaration comment requires.
            llvm::Function* fwdFn = ensureVirtualStringGetterOwnershipThunk(
                ps, innerFn, /*allowNullableResult=*/true);
            auto* savedFn = currentFn_;
            auto* savedInsert = builder_.GetInsertBlock();
            currentFn_ = fn;
            auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
            builder_.SetInsertPoint(entry);
            llvm::Value* thisArg = &*fn->args().begin();
            // Forward: call the (InternalLinkage) inner getter — or the
            // ownership thunk wrapping it — with `this`.
            llvm::Value* result = builder_.CreateCall(
                fwdFn->getFunctionType(), fwdFn, {thisArg});
            builder_.CreateRet(result);
            currentFn_ = savedFn;
            if (savedInsert) builder_.SetInsertPoint(savedInsert);
        }
    }
}


// fix #2400 (§2.8.2/§2.8.3 rule 4, §11.2, §23; v0.235): the SETTER twin of
// emitExportedPropertyGetters immediately above — emit a named, ExternalLinkage
// setter function for every public non-virtual non-indexer PropertySymbol WITH A
// SETTER on every public non-generic local class. The function
// `bz$<Class>$<Prop>$propset(ptr %this, T value) -> void` has the same signature
// as the virtual-property setter accessor (ensurePropertyAccessorFn, isSet=true),
// which is InternalLinkage. A separate ExternalLinkage wrapper is used so the
// importer can call it without touching the (potentially inlined) local accessor
// — mirrors the getter wrapper exactly.
//
// fix #3231 (§12.3 / §23 / §2.8.3 rule 4, v0.252): the SETTER half of the
// widening #3231 added to emitExportedPropertyGetters above — a VIRTUAL,
// non-override, non-abstract property's OWNER-class body is now also exported
// under the same `bz$<Class>$<Prop>$propset` mangling. The setter half of
// §12.3's `base.P := v` (write) was previously rejected by
// `rejectImportedVirtualBaseProperty` / `lowerImportedPropertySet` (silent
// write-drop, see #3199); the imported side now finds this stub via the
// `importedPropSetterDirectFns_` map populated below.
//
// Before this fix NO setter-side equivalent existed at all: `nm` on a compiled
// library object with a settable property showed `...$propget` but no
// `...$propset` symbol — cross-module SETTING of a non-virtual imported property
// had no ABI surface whatsoever, independent of interfaces/itables (the itable
// crash and the silent no-op on a direct cross-module set are two symptoms of
// this single missing mechanism).
//
// The body calls `ensurePropertyAccessorFn(ts, ps, /*isSet=*/true)` (which does
// the real work and caches the setter) — then the wrapper just forwards to it.
// If ensurePropertyAccessorFn returns nullptr (getter-only, or abstract with no
// body) the wrapper is not emitted — this is how a getter-only property is
// correctly excluded, mirroring the getter function's identical reliance on
// ensurePropertyAccessorFn's own body-presence check rather than a separate
// "hasSetter" filter (propertyHasSetter is deliberately NOT used here: it is
// only safe on a LOCAL decl, which every `ps` here has since this loop iterates
// ctx_.symbols() — see declareImportedPropertySetters below for why the IMPORT
// side must not use it either).
//
// fix #2489 (§9.2/§9.4/§23, v0.236): originally CLASS-only, the exact same
// gate emitExportedPropertyGetters carried before #2474 widened it. A
// RECORD's settable computed property (§9.4: "In the body form, properties
// may be declared with any mutability") had no exported `$propset` stub —
// declareImportedPropertySetters (the importer-side twin, no kind filter,
// gated only on ctx_.importedPropertyHasSetter) still declared a reference
// to it, so the reference existed with nothing to define it. Confirmed by
// direct before/after probe (not just inferred from the getter's shape):
// `r.Name := 55; return r.x + r.Name;` against an imported record with a
// public settable computed property returned 9 (the untouched original,
// i.e. `_n` still 1) instead of 64 — the write silently dropped, exactly
// the #2400 "DIRECT shape" symptom #2400's own header documents, not a link
// error (lowerImportedPropertySetValue's pre-#2489 `isPointerTy()` guard,
// see LlvmBackend_Assign.cpp, rejects the by-value record receiver before
// ever emitting the call, so the undefined symbol this gate leaves dangling
// is never actually referenced pre-#2489 either way). Widened to Class ||
// Record — safe for the identical reason #2474 gave: ensurePropertyAccessorFn
// (the body-building delegate this function forwards to) already declares
// `this` as `ptr` unconditionally and its classStruct(cls) call already
// forwards to recordStruct for a Record. Deliberately still NOT `Enum`:
// §10.4/§10.5 restrict enum members to expression-bodied READ-ONLY
// properties, so a well-formed enum property can never reach
// declareImportedPropertySetters' `ctx_.importedPropertyHasSetter(ps)` gate
// in the first place — but see the companion fix in
// LlvmBackend_Assign.cpp's lowerImportedPropertySetValue for why the
// IMPORTER call site still needs its own explicit enum exclusion (a
// separate, pre-existing sema gap — filed as #2499 — currently lets an
// enum declare a BLOCK-form settable property, which §10.5 forbids; that
// gap is orthogonal to this ABI fix and not corrected here).
void Emitter::emitExportedPropertySetters() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || (ts->kind != ast::TypeDeclKind::Class &&
                    ts->kind != ast::TypeDeclKind::Record)) continue;
        if (ts->visibility != ast::Visibility::Public) continue;
        // fix #2894 (§2.5 / §2.8.3 rule 4 / §13 / §23 / §14.1, v0.240): a public
        // GENERIC class's instance property accessors ARE exported, where they
        // previously were not. The importer's own half
        // (declareImportedProperty{Getters,Setters}) never carried a generic
        // gate, so it already DECLARED `bz$<GenericClass>$<Prop>$propget` — the
        // asymmetry was invisible only because nothing ever created a
        // RELOCATION to it. #2894's itable fill does, and an itable is an
        // INITIALIZED GLOBAL: an unresolved slot is a link error at every
        // consumer, including one that never dispatches. The body emitted here
        // is the ERASED `T -> i32` template accessor, which is exactly what the
        // importer is allowed to call: buildImportedGenericVtable installs it
        // ONLY for an instantiation whose layout matches that template.
        for (sema::Symbol* m : ts->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps || ps->isIndexer) continue;
            // Skip override/abstract/static — same widening as the getter
            // twin above (#3231, see banner there for the rationale).
            if (symbol_queries::isVirtualProperty(ps)) {
                bool isOverride = false;
                bool isAbstract = false;
                for (auto mod : ps->modifiers) {
                    if (mod == "override") isOverride = true;
                    if (mod == "abstract") isAbstract = true;
                }
                if (isOverride || isAbstract) continue;
            }
            bool isStatic = false;
            for (auto mod : ps->modifiers) if (mod == "static") isStatic = true;
            if (isStatic) continue;
            // Only public properties are part of the cross-module surface.
            if (ps->visibility != ast::Visibility::Public) continue;
            // SEAM-ACCESSOR: ts is drawn from ctx_.symbols() (never
            // imported), and its `members` are that local type's own collected
            // members -- never imported. #3152
            auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
            if (!pd) continue;
            // Derive the setter's value-parameter type (same as the property's
            // declared type — §23: get/set share one declared type).
            llvm::Type* valTy = lowerType(pd->type.get());
            if (!valTy) valTy = i32();
            std::string clsName = type_identity::mangledTypeName(ts);
            std::string propName = std::string(ps->name);
            std::string mangled = "bz$" + clsName + "$" + propName + "$propset";
            // Avoid double-declaration if the function was already created
            // (shouldn't happen, but guard).
            if (module_->getNamedValue(mangled)) continue;
            auto* fnTy = llvm::FunctionType::get(
                llvm::Type::getVoidTy(llvm_), {ptrTy(), valTy}, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::GlobalValue::ExternalLinkage, mangled, *module_);
            // Emit the body: call ensurePropertyAccessorFn to get the concrete
            // setter (arrow-form auto-property or block), then forward to it.
            llvm::Function* innerFn =
                ensurePropertyAccessorFn(ts, ps, /*isSet=*/true);
            if (!innerFn) {
                // No concrete setter body (getter-only, or abstract with no
                // body). Erase the incomplete declaration so the module stays
                // valid — this property is correctly excluded from the
                // cross-module setter surface (§23.3: no setter to export).
                fn->eraseFromParent();
                continue;
            }
            auto* savedFn = currentFn_;
            auto* savedInsert = builder_.GetInsertBlock();
            currentFn_ = fn;
            auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
            builder_.SetInsertPoint(entry);
            auto argIt = fn->args().begin();
            llvm::Value* thisArg = &*argIt++;
            llvm::Value* valueArg = &*argIt;
            // fix #4651 (§22.16 / §2.8.2, v0.307): THIS STUB IS THE SETTER'S
            // §22.16 CHECKED FACE.
            //
            // §22.16: "Every instrumented public member compiles to a checked
            // face (entry checks -> unchecked face -> exit checks) and an
            // unchecked face (the body); call sites with syntactic receiver
            // `this` bind to the unchecked face."
            //
            // #4614(b) emitted the setter row of the instrumentation set at
            // the CALL SITE, around the setter body it inlines
            // (`lowerPropertySetValue`). That is a checked face the call site
            // synthesises for itself, and it exists only where the body is
            // inlined — i.e. only inside the declaring module. For an IMPORTED
            // property `computedSetterOf` returns null (an imported
            // `PropertySymbol` has no `ast::PropertyDecl`), so the importer
            // emits a call to THIS symbol instead — and the exporter compiled
            // it as a bare forwarder. The instrumentation was therefore
            // structurally invisible across a module boundary. MEASURED on
            // f644098f with `--checked-contracts` on BOTH halves of a real
            // two-module build, on the #4614(b) repro: the class defined in
            // the app returned 99 (ContractViolationException, correct) and
            // the identical class imported returned 42 — no check at all.
            //
            // WHY HERE AND NOT IN THE ACCESSOR FUNCTION. #4614(b)'s lane
            // declined instrumenting `ensurePropertyAccessorFn`'s body, and
            // that decline stands: the callee cannot see the receiver's
            // syntax, so it would also check the `this`-receiver stores §22.16
            // EXEMPTS ("A call whose receiver is `this` ... enters the
            // member's unchecked face"), turning a silent under-check into a
            // loud over-check. This stub is a different function: it is
            // ExternalLinkage and NOTHING in the declaring module references
            // it (local sets inline the body; vtable/itable slots hold
            // `ensurePropertyAccessorFn`'s inner function — see
            // `buildVtable`/the itable fill). Every caller is an importer, so
            // the two faces already exist as two symbols and the split costs
            // no new one: the stub is the checked face, the inner
            // InternalLinkage accessor stays the unchecked face.
            //
            // NO ARTIFACT-INTERFACE MOVE, so #4613's mixed-mode hazard does
            // not arise. The symbol, its name, its signature and every vtable
            // layout are unchanged; only this function's BODY differs, and it
            // differs exactly as a `public` instance method's body already
            // does under `--checked-contracts` (`emitFunctionBody`'s entry
            // check). So the accessor's checking is governed by the EXPORTER's
            // mode, which is the same policy §22.16's public-method row has
            // had since #2941 — a release-mode library exports uninstrumented
            // members either way. Both mixed modes were measured.
            //
            // RECORDED RESIDUAL (filed on #4651, not closed by it): a derived
            // class in the IMPORTING module writing `this.P := v`, where `P`
            // is a public property inherited from the imported base, binds
            // this checked face and so is checked where §22.16 exempts it.
            // That is the identical residual #4597 recorded for the method row
            // ("a `this`-receiver call to an imported instrumented method
            // keeps its ... checked-face binding") — closing it needs an
            // unchecked face exported under its own always-emitted symbol, so
            // that a release-mode exporter still defines what a
            // checked-contracts importer references.
            const sema::TypeSymbol* invCls = setterInstrumentationClass(ps, pd);
            if (invCls) {
                // The check lowers a user expression and can throw, so this
                // stub stops being a bare forwarder and becomes a real body:
                // neutralise the per-body emitter state exactly as
                // `ensurePropertyAccessorFn` does. `propagateBB_` in
                // particular is memoised PER FUNCTION — inheriting the
                // previous function's block would make `unwindBB()` branch
                // across functions and fail `verifyModule`.
                NestedBodyScope nested(*this);
                auto savedLocals = locals_;
                auto savedParams = paramSlots_;
                auto savedRef = refParams_;
                auto savedDispose = disposeStack_;
                auto savedLoop = loopStack_;
                auto savedFinally = finallyStack_;
                auto savedFinBodies = finallyBodyStack_;
                auto* savedUnwind = unwindTarget_;
                auto* savedProp = propagateBB_;
                auto* savedCaught = currentCaughtExc_;
                auto savedUD = unwindScopeDepth_;
                auto savedDiv = diverged_;
                locals_.clear();
                paramSlots_.clear();
                refParams_.clear();
                disposeStack_.clear();
                loopStack_.clear();
                finallyStack_.clear();
                finallyBodyStack_.clear();
                unwindTarget_ = nullptr;
                propagateBB_ = nullptr;
                currentCaughtExc_ = nullptr;
                unwindScopeDepth_ = 0;
                diverged_ = false;

                // §28.2's checked-disposal guard comes FIRST, ahead of the
                // §22.16 entry check, because that is the order the public-
                // METHOD row uses (`emitFunctionBody` emits the disposed-flag
                // test, then the `requires` prologue, then the invariant).
                // The inner accessor emits this guard too — the duplicate is
                // unreachable once this one fires — but it has to be HERE, or
                // a torn-down instance (§22.16: "Dispose ... legitimately
                // tears the state down", so its clause may well be false)
                // raises ContractViolationException where §28.2 requires
                // DisposedAccessException. MEASURED on a class whose
                // `destructor` zeroes the field its own `invariant(k > 0);`
                // reads, both modes on, across the boundary: the method row
                // gives DisposedAccessException, and without this block the
                // setter row gave ContractViolationException instead.
                if (checkedDisposal_ && ts->kind == ast::TypeDeclKind::Class) {
                    llvm::StructType* st = classStruct(ts);
                    unsigned fi = disposedFlagIndex(ts);
                    llvm::Value* flagAddr = builder_.CreateStructGEP(
                        st, thisArg, fi, "cd.flag");
                    llvm::Value* disposed = builder_.CreateICmpNE(
                        builder_.CreateLoad(disposedFlagTy(), flagAddr),
                        llvm::ConstantInt::get(disposedFlagTy(), 0),
                        "cd.disposed");
                    emitGuardThrow(disposed, "DisposedAccessException");
                }
                // §22.16's setter ENTRY boundary, then the unchecked face,
                // then the NORMAL-EXIT boundary. `disposeAndFreeOnThrow` is
                // false for both, exactly as the method-entry/exit checks pass
                // it: `thisArg` is a borrow on the caller's owning slot
                // (§22.16's construction-exit row is the only owner).
                emitInvariantCheck(thisArg, invCls);
                builder_.CreateCall(innerFn->getFunctionType(), innerFn,
                                    {thisArg, valueArg});
                // §22.16 "throw exits check nothing". The inner accessor
                // reports a throw by leaving it in the `bz_exc` slot (a setter
                // body may `throw` — §23.3's own example does — and §28.2's
                // checked-disposal guard raises there too). Without this
                // pending check the exit check below would run on the throw
                // edge, evaluate the clause over the state the throw left, and
                // — when that state is broken — store a SECOND exception over
                // the first, losing the original and leaking it. The check
                // routes a pending exception to this function's propagate
                // block (a bare `ret void`, since `unwindTarget_` is null
                // here), which is what every caller of this stub already
                // expects: `lowerImportedPropertySetValue` re-checks the slot
                // at its own `emitPendingCheck()` immediately after the call.
                emitPendingCheck();
                // §22.16's setter NORMAL-EXIT boundary — reached only on the
                // fallthrough the pending check just isolated.
                emitInvariantCheck(thisArg, invCls);
                builder_.CreateRetVoid();

                locals_ = std::move(savedLocals);
                paramSlots_ = std::move(savedParams);
                refParams_ = std::move(savedRef);
                disposeStack_ = std::move(savedDispose);
                loopStack_ = std::move(savedLoop);
                finallyStack_ = std::move(savedFinally);
                finallyBodyStack_ = std::move(savedFinBodies);
                unwindTarget_ = savedUnwind;
                propagateBB_ = savedProp;
                currentCaughtExc_ = savedCaught;
                unwindScopeDepth_ = savedUD;
                diverged_ = savedDiv;
            } else {
                // Forward: call the (InternalLinkage) inner setter with
                // (this, value). Byte-identical to the pre-#4651 body, which
                // is what release mode and every uninstrumented property keep.
                builder_.CreateCall(innerFn->getFunctionType(), innerFn,
                                    {thisArg, valueArg});
                builder_.CreateRetVoid();
            }
            currentFn_ = savedFn;
            if (savedInsert) builder_.SetInsertPoint(savedInsert);
        }
    }
}


// fix #2885 (§22.12/§22.13/§2.8.2 clause 1/§23, v0.240): the STATIC-property
// exporter. `emitExportedPropertyGetters`/`-Setters` above both skip a static
// property outright ("Static properties have no `this` parameter and are
// handled separately by the static-field path; they're excluded here") — but no
// such separate path ever existed for a COMPUTED static property, so nothing
// defined a cross-module symbol for one, while
// `declareImportedProperty{Getters,Setters}` carried no static filter and
// declared the INSTANCE-shaped stub anyway. Measured on a real two-module build
// (bc0e0a6 / 2aed89a): `HS.SP := 7` then reading the backing static field gave
// 0 where 8 is correct, and `+=` / `++` the same; the READ side degraded to 0
// through lowerLocalDecl's #2434 zero-init backstop in `var r := HS.SP;`, and
// SIGSEGV'd outright in `"x" + HS.SP.ToString()`.
//
// A static accessor takes no receiver (§22.12: a static body has no `this`), so
// this emits its own signature under its own name — `bz$<Class>$<Prop>$spropget
// () -> T` and `bz$<Class>$<Prop>$spropset(T value) -> void`. See the
// declaration in LlvmBackend_impl.hpp for why the name differs from the
// instance form rather than sharing it with a shorter argument list.
//
// The body is built by the SAME ensurePropertyAccessorFn every other accessor
// face uses — given a static-aware branch by this fix (no `this` parameter, no
// §28.2 checked-disposal guard, `value` at argument 0) — so a static block
// setter's statements, a static arrow getter's expression, and their ARC
// discipline are byte-identical to the same-module inlined form. A static
// AUTO-property is included: its accessor bodies read/write the module-level
// global §23.1 (#743) allocates for it. That is NOT scope creep but a symmetry
// requirement — the importer cannot tell an auto static property from a
// computed one (MetaMember::isAutoProperty is deliberately forced false for
// every static, since it means "instance storage"), so excluding it HERE while
// the importer declared its stub anyway produced an `undefined reference to
// bz$GLib.SAuto$A$spropget` on this fix's own probe grid. Its cross-module
// access was equally broken before (nothing declares an external global for an
// imported static auto-property — declareStatics' imported loop is
// FieldSymbol-only — so the read fell through the same nullptr path).
void Emitter::emitExportedStaticPropertyAccessors() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || (ts->kind != ast::TypeDeclKind::Class &&
                    ts->kind != ast::TypeDeclKind::Record)) continue;
        if (ts->visibility != ast::Visibility::Public) continue;
        if (!ts->genericParams.empty()) continue;   // #2884 / §2.8.3 rule 4
        for (sema::Symbol* m : ts->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps || ps->isIndexer) continue;
            if (!isStaticProperty(ps)) continue;
            if (ps->visibility != ast::Visibility::Public) continue;
            // SEAM-ACCESSOR: ts is drawn from ctx_.symbols() (never
            // imported), and its `members` are that local type's own collected
            // members -- never imported. #3152
            auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
            if (!pd) continue;
            llvm::Type* valTy = lowerType(pd->type.get());
            if (!valTy) valTy = i32();
            std::string clsName = type_identity::mangledTypeName(ts);
            std::string propName = std::string(ps->name);
            for (bool isSet : {false, true}) {
                std::string mangled = "bz$" + clsName + "$" + propName +
                                      (isSet ? "$spropset" : "$spropget");
                if (module_->getNamedValue(mangled)) continue;
                auto* fnTy =
                    isSet ? llvm::FunctionType::get(
                                llvm::Type::getVoidTy(llvm_), {valTy}, false)
                          : llvm::FunctionType::get(valTy, {}, false);
                auto* fn = llvm::Function::Create(
                    fnTy, llvm::GlobalValue::ExternalLinkage, mangled, *module_);
                // A getter-only property (no setter accessor) and a set-only
                // one are excluded exactly the way the instance emitters do it:
                // the body builder returns nullptr and the incomplete
                // declaration is erased, so the missing half is simply not part
                // of this property's cross-module surface (§23.3).
                llvm::Function* innerFn = ensurePropertyAccessorFn(ts, ps, isSet);
                if (!innerFn) { fn->eraseFromParent(); continue; }
                auto* savedFn = currentFn_;
                auto* savedInsert = builder_.GetInsertBlock();
                currentFn_ = fn;
                auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
                builder_.SetInsertPoint(entry);
                if (isSet) {
                    llvm::Value* valueArg = &*fn->args().begin();
                    builder_.CreateCall(innerFn->getFunctionType(), innerFn,
                                        {valueArg});
                    builder_.CreateRetVoid();
                } else {
                    llvm::Value* result = builder_.CreateCall(
                        innerFn->getFunctionType(), innerFn, {});
                    builder_.CreateRet(result);
                }
                currentFn_ = savedFn;
                if (savedInsert) builder_.SetInsertPoint(savedInsert);
            }
        }
    }
}


// fix #2414 (§22.10/§23.4/§2.8.2 clause 1/§2.8.3 rule 4, v0.235): the INDEXER
// analog of emitExportedPropertyGetters — emit a named, ExternalLinkage getter
// wrapper `bz$<Class>$idxget$<arity>(ptr %this, idx...) -> T` for every public
// non-virtual, non-interface indexer on every public non-generic local class.
// Reuses the existing ensureIndexerGetterFn (built for the itable-fill path,
// #730) for the actual body — this just wraps it with ExternalLinkage, exactly
// as emitExportedPropertyGetters wraps ensurePropertyAccessorFn. Keyed by
// CLASS + ARITY (not the full index-parameter type signature): see the
// function declaration's comment (LlvmBackend_impl.hpp) for why this is a
// documented, deliberate simplification rather than an oversight.
//
// fix #2489 (§9.2/§23.4, v0.236): originally CLASS-only, the same
// Class-only gate #2474 found and fixed on emitExportedPropertyGetters.
// §23.4: "Records may declare read-only indexers. Body-form records with
// mutable properties may declare read-write indexers" — a RECORD indexer
// had no exported `bz$<Type>$idxget$<arity>` stub, while
// declareImportedIndexerGetters (the importer twin, no kind filter beyond
// virtual/interface) still declares a reference. Confirmed by probe before
// fixing: `r[3]` against an imported record indexer (getter `_v + i`)
// returned 0 instead of 3 — not a link error, because the importer CALL
// SITE (lowerIndexerGet, LlvmBackend_Assign.cpp) has its OWN separate
// `recvDecl->kind != Class` gate that rejected the record receiver before
// ever emitting the call (see that fix's own comment for why it also
// needed widening). ensureIndexerGetterFn already declares `this` as `ptr`
// unconditionally (paramTys.push_back(ptrTy())), so — exactly as for
// emitExportedPropertyGetters — only this gate needed widening, not the
// body builder. Deliberately still not `Enum`: §23.5 forbids indexers on
// enums outright ("Enums may not declare indexers"), confirmed still
// enforced (probed: rejected with "enum `E` may not declare an indexer
// (§10.5)"), so no enum indexer PropertySymbol can ever reach this loop.
void Emitter::emitExportedIndexerGetters() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || (ts->kind != ast::TypeDeclKind::Class &&
                    ts->kind != ast::TypeDeclKind::Record)) continue;
        if (ts->visibility != ast::Visibility::Public) continue;
        // fix #2946 (§23.4 "Indexers" / §13 "Interfaces" / §11.2 / §2.5 /
        // §2.8.3 rule 4 / §14.1, v0.240): a public GENERIC class's instance
        // indexer accessors ARE exported, where they previously were not — the
        // INDEXER twin of the exporter half #2894 had to add for named
        // properties, and the third time this same gate has needed widening
        // (Class-only → Class+Record was #2474/#2489, above).
        //
        // The importer's own half (declareImportedIndexerGetters/-Setters)
        // never carried a generic gate, so it already DECLARED
        // `bz$<GenericClass>$idxget$<arity>` — the asymmetry was invisible only
        // because nothing ever created a RELOCATION to it. #2946's itable fill
        // does, and an itable is an INITIALIZED GLOBAL: an unresolved slot is a
        // link error at every consumer, including one that never dispatches
        // (exactly what #2894's first probe measured for the property twin).
        // The body emitted here is the ERASED `T -> i32` template accessor,
        // which is precisely what the importer is allowed to call:
        // buildImportedGenericVtable installs it ONLY for an instantiation
        // whose layout matches that template AND whose accessor ABI still fits.
        // As with #2474/#2489, only the GATE needs widening and not the body
        // builder — ensureIndexerGetterFn already declares `this` as `ptr`
        // unconditionally.
        for (sema::Symbol* m : ts->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps || !ps->isIndexer) continue;
            // Skip override/abstract/interface — same widening #3231 made to
            // the property twins above. The interface-member exclusion
            // survives: an interface-parented indexer dispatches through
            // the itable and never through the OWNER's direct call.
            if (isVirtualIndexer(ps)) {
                bool isOverride = false;
                bool isAbstract = false;
                for (auto mod : ps->modifiers) {
                    if (mod == "override") isOverride = true;
                    if (mod == "abstract") isAbstract = true;
                }
                if (isOverride || isAbstract) continue;
            }
            bool isStatic = false;
            for (auto mod : ps->modifiers) if (mod == "static") isStatic = true;
            if (isStatic) continue;
            if (ps->visibility != ast::Visibility::Public) continue;
            // SEAM-ACCESSOR: ts is drawn from ctx_.symbols() (never
            // imported), and its `members` are that local type's own collected
            // members -- never imported. #3152
            auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
            if (!pd) continue;
            llvm::Type* retTy = lowerType(pd->type.get());
            if (!retTy) retTy = i32();
            std::vector<llvm::Type*> paramTys;
            paramTys.push_back(ptrTy());  // `this`
            for (const auto& p : pd->indexerParams) {
                llvm::Type* pt = p.type ? lowerType(p.type.get()) : nullptr;
                paramTys.push_back(pt ? pt : i32());
            }
            std::string clsName = type_identity::mangledTypeName(ts);
            std::string mangled = "bz$" + clsName + "$idxget$" +
                                  std::to_string(pd->indexerParams.size());
            if (module_->getNamedValue(mangled)) continue;
            auto* fnTy = llvm::FunctionType::get(retTy, paramTys, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::GlobalValue::ExternalLinkage, mangled, *module_);
            llvm::Function* innerFn = ensureIndexerGetterFn(ts, ps);
            if (!innerFn) {
                // No concrete getter body reachable (shouldn't normally
                // happen for a non-abstract indexer, but guard for safety —
                // mirrors emitExportedPropertyGetters).
                fn->eraseFromParent();
                continue;
            }
            auto* savedFn = currentFn_;
            auto* savedInsert = builder_.GetInsertBlock();
            currentFn_ = fn;
            auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
            builder_.SetInsertPoint(entry);
            std::vector<llvm::Value*> callArgs;
            for (auto& a : fn->args()) callArgs.push_back(&a);
            llvm::Value* result = builder_.CreateCall(
                innerFn->getFunctionType(), innerFn, callArgs);
            builder_.CreateRet(result);
            currentFn_ = savedFn;
            if (savedInsert) builder_.SetInsertPoint(savedInsert);
        }
    }
}


// fix #2414: the SETTER twin of emitExportedIndexerGetters immediately above —
// `bz$<Class>$idxset$<arity>(ptr %this, idx..., T value) -> void`, wrapping
// ensureIndexerSetterFn. Mirrors emitExportedPropertySetters: when the inner
// builder finds no setter accessor (getter-only indexer), it returns nullptr
// and the incomplete declaration is erased — this indexer is correctly
// excluded from the cross-module setter surface.
//
// fix #2489 (§9.2/§23.4, v0.236): the SETTER twin of the widening just above
// on emitExportedIndexerGetters — same Class-only gate, same fix, same
// §23.4 authority ("Body-form records with mutable properties may declare
// read-write indexers"). Confirmed by probe: `r[5] := 9; return r[2];`
// against an imported record's read-write indexer returned 0 (both the SET
// and the subsequent GET independently broken pre-fix — see the companion
// importer-call-site fix in LlvmBackend_Assign.cpp) instead of the correct
// 6. ensureIndexerSetterFn is already general (`this` as `ptr`
// unconditionally, mirrors ensureIndexerGetterFn); not widened to `Enum`
// for the same §23.5 reason (no enum indexer can exist).
void Emitter::emitExportedIndexerSetters() {
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || (ts->kind != ast::TypeDeclKind::Class &&
                    ts->kind != ast::TypeDeclKind::Record)) continue;
        if (ts->visibility != ast::Visibility::Public) continue;
        // fix #2946: the SETTER twin of the generic-gate widening on
        // emitExportedIndexerGetters just above — same §23.4 authority, same
        // exporter/importer asymmetry (declareImportedIndexerSetters declares
        // `bz$<Class>$idxset$<arity>` with no generic gate), same reason only
        // the gate and not ensureIndexerSetterFn needs to change.
        for (sema::Symbol* m : ts->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps || !ps->isIndexer) continue;
            if (isVirtualIndexer(ps)) {
                bool isOverride = false;
                bool isAbstract = false;
                for (auto mod : ps->modifiers) {
                    if (mod == "override") isOverride = true;
                    if (mod == "abstract") isAbstract = true;
                }
                if (isOverride || isAbstract) continue;
            }
            bool isStatic = false;
            for (auto mod : ps->modifiers) if (mod == "static") isStatic = true;
            if (isStatic) continue;
            if (ps->visibility != ast::Visibility::Public) continue;
            // SEAM-ACCESSOR: ts is drawn from ctx_.symbols() (never
            // imported), and its `members` are that local type's own collected
            // members -- never imported. #3152
            auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
            if (!pd) continue;
            llvm::Type* valTy = lowerType(pd->type.get());
            if (!valTy) valTy = i32();
            std::vector<llvm::Type*> paramTys;
            paramTys.push_back(ptrTy());  // `this`
            for (const auto& p : pd->indexerParams) {
                llvm::Type* pt = p.type ? lowerType(p.type.get()) : nullptr;
                paramTys.push_back(pt ? pt : i32());
            }
            paramTys.push_back(valTy);  // implicit `value`
            std::string clsName = type_identity::mangledTypeName(ts);
            std::string mangled = "bz$" + clsName + "$idxset$" +
                                  std::to_string(pd->indexerParams.size());
            if (module_->getNamedValue(mangled)) continue;
            auto* fnTy = llvm::FunctionType::get(
                llvm::Type::getVoidTy(llvm_), paramTys, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::GlobalValue::ExternalLinkage, mangled, *module_);
            llvm::Function* innerFn = ensureIndexerSetterFn(ts, ps);
            if (!innerFn) {
                fn->eraseFromParent();
                continue;
            }
            auto* savedFn = currentFn_;
            auto* savedInsert = builder_.GetInsertBlock();
            currentFn_ = fn;
            auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
            builder_.SetInsertPoint(entry);
            std::vector<llvm::Value*> callArgs;
            for (auto& a : fn->args()) callArgs.push_back(&a);
            builder_.CreateCall(innerFn->getFunctionType(), innerFn, callArgs);
            builder_.CreateRetVoid();
            currentFn_ = savedFn;
            if (savedInsert) builder_.SetInsertPoint(savedInsert);
        }
    }
}


// §2.5 / §22.9 (issue #503): declare an external getter function for every
// imported non-virtual PropertySymbol, so the property-access lowering can call
// it cross-module. The signature matches what the exporter emits in
// emitExportedPropertyGetters: `bz$<Class>$<Prop>$propget(ptr %this) -> T`.
// Only engages for non-virtual properties (virtual ones dispatch via the vtable
// slot already populated by buildVtable). Must run after declareVtables
// (which calls buildVtable for imported types), so propGetSlot_ is accurate.
//
// fix #3267 (§29.1 + §29.2 / §2.8.2 / §2.8.3 rule 4 / §23, v0.262): the prior
// `if (propGetSlot_.count(ps)) continue;` skip left every imported VIRTUAL
// property WITHOUT an entry in `importedPropGetterFns_`. Sites 1, 2 (property/
// indexer access via `b.P` / `b[i]`) had a separate thunk fallback in
// `ensurePropertyAccessorFn` (`importedVirtualAccessorSlotFn` #3190), but
// sites 3, 4, 5 — the §29.1 + §29.2 for-in Current read on an imported enumerator
// whose `Current` is virtual — consult `importedPropGetterFns_[currentPropSym]`
// DIRECTLY (LlvmBackend_Stmts.cpp ~L8004, the `else` arm of the `pd` gate, and
// `wrapUserClassAsIEnumerable` ~L9729). With the map empty for any virtual
// property, the for-in read fell through with `curVal == nullptr`, the loop
// variable was never updated, and the producer summed zeros: cross-module
// `for x in e do s := s + x; return s;` returned 0 where the single-module
// twin returned 6 (silent wrong-value, no SIGSEGV — the VEnumIter3231's
// MoveNext/Current pattern from the #3267 repro).
//
// Populate the map for VIRTUAL imported properties using the same thunk
// (`importedVirtualAccessorSlotFn`) sites 1, 2 already use. The thunk body
// loads the function pointer from the OWNER's `vt$<Owner>[slot]` (the
// exporter's vtable global, ExternalLinkage resolved by the linker to the
// dependency object) and forwards `this` to it — for a property declared on
// the OWNER, that is the OWNER's own accessor; for an inherited virtual
// property from an IMPORTED base with a LOCAL derived class (which has no
// override of that member), that is the base's accessor. The forward is
// byte-identical to what `ensurePropertyAccessorFn`'s #3190 fallback does
// for `b.P`, so the two routes cannot diverge for one shape. Reusing the
// existing thunk rather than minting a new `bz$<Class>$<Prop>$propget$direct`
// ABI (§2.8.3 / #3190 / the issue's documented direction) is deliberate: the
// thunk is already linker-correct (ExternalLinkage `vt$<Owner>` resolves to
// the exporter's table) and call-shape-correct (the accessor's own ABI), so
// the only addition here is populating a map that was empty for this shape.
void Emitter::declareImportedPropertyGetters() {
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* ps = dynamic_cast<sema::PropertySymbol*>(sym);
        if (!ps || ps->isIndexer) continue;
        // Skip if already declared.
        if (importedPropGetterFns_.count(ps)) continue;
        // Also skip interface properties: those dispatch through the itable.
        if (ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface)
            continue;
        // fix #3267 (§29.1 + §29.2 / §23): populate for VIRTUAL imported properties
        // with the thunk that loads `vt$<Owner>[slot]` and forwards `this`.
        // Closes the silent wrong-value shape `for x in e` over an imported
        // IEnumerable whose enumerator's `Current` is virtual; without this
        // entry the for-in Current read at Stmts.cpp ~L8004 falls through
        // with `curVal == nullptr`, leaving the loop variable at zero.
        if (propGetSlot_.count(ps)) {
            if (llvm::Function* fwd =
                    importedVirtualAccessorSlotFn(ps, /*isSet=*/false))
                importedPropGetterFns_[ps] = fwd;
            // fix #3231 (§12.3 / §23 / §2.8.3 rule 4, v0.252): ALSO populate
            // the direct-entry map for `base.P` (§12.3 bypasses virtual
            // dispatch and wants the OWNER's own body). The thunk above is
            // wrong for that spelling past a local override (it loads the
            // OWNER's slot — which IS the override if a derived class
            // OVERRODE-filled the slot — and §12.3 requires the OWNER's
            // implementation). The exporter's widened emitExportedPropertyGetters
            // now defines `bz$<Class>$<Prop>$propget` for VIRTUAL members
            // too; declare the matching external here. #3199's rejection
            // was the interim fix; this direct entry replaces it for any
            // non-abstract VIRTUAL property. (For an ABSTRACT virtual property
            // the exporter side erases the incomplete wrapper, and we
            // decline here too — leaving #3199's reject path as the only
            // answer for that shape, which is the correct §12.5 behaviour.)
            if (!importedPropGetterDirectFns_.count(ps)) {
                sema::TypeRef* retRef = ctx_.importedMemberType(ps);
                llvm::Type* retTy = retRef ? lowerTypeRef(retRef) : i32();
                std::string clsName =
                    ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
                std::string mangled =
                    "bz$" + clsName + "$" + std::string(ps->name) + "$propget";
                // Re-use an existing module declaration (a double-import from
                // two transitive deps sharing the same symbol, or the wrapper
                // emitExportedPropertyGetters already declared for the non-
                // virtual twin of the same name).
                llvm::Function* fn =
                    module_->getFunction(mangled);
                if (!fn) {
                    auto* fnTy =
                        llvm::FunctionType::get(retTy, {ptrTy()}, false);
                    fn = llvm::Function::Create(
                        fnTy, llvm::Function::ExternalLinkage, mangled,
                        module_.get());
                }
                importedPropGetterDirectFns_[ps] = fn;
            }
            continue;
        }
        // Derive the return type from the side table.
        sema::TypeRef* retRef = ctx_.importedMemberType(ps);
        llvm::Type* retTy = retRef ? lowerTypeRef(retRef) : i32();
        std::string clsName = ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
        std::string mangled =
            "bz$" + clsName + "$" + std::string(ps->name) + "$propget";
        // Re-use an existing module declaration if present (e.g. a double-
        // import from two transitive dependencies with the same symbol).
        if (auto* existing = module_->getFunction(mangled)) {
            importedPropGetterFns_[ps] = existing;
            continue;
        }
        auto* fnTy = llvm::FunctionType::get(retTy, {ptrTy()}, false);
        auto* fn = llvm::Function::Create(
            fnTy, llvm::Function::ExternalLinkage, mangled, module_.get());
        importedPropGetterFns_[ps] = fn;
    }
}


// fix #2400 (§2.8.2/§2.8.3 rule 4, §11.2, §23; v0.235): the SETTER twin of
// declareImportedPropertyGetters immediately above — declare an external setter
// function for every imported non-virtual PropertySymbol, so the property-set
// lowering can call it cross-module. The signature matches what the exporter
// emits in emitExportedPropertySetters: `bz$<Class>$<Prop>$propset(ptr %this,
// T value) -> void`. Only engages for non-virtual properties (virtual ones
// dispatch via the vtable slot already populated by buildVtable). Must run
// after declareVtables (which calls buildVtable for imported types), so
// propSetSlot_ is accurate — and, like declareImportedPropertyGetters, must be
// called from the SAME call site (inside declareVtables, before Pass D): #2387
// discovered that a call site placed after declareVtables() returns leaves the
// map empty when Pass D (which now falls back to importedPropSetterFns_ via
// ensurePropertyAccessorFn) runs, silently defeating the fallback.
//
// Deliberately does NOT gate on propertyHasSetter(ps): that helper is gated on
// `dynamic_cast<const ast::PropertyDecl*>(ps->decl)`, unconditionally null for
// any imported PropertySymbol (a further confirmed #2374-pattern instance,
// filed separately, blocking the itable-slot-RESERVATION question for imported
// INTERFACES specifically — orthogonal to this export/import ABI question).
//
// DOES gate on ctx_.importedPropertyHasSetter(ps) (MetaMember::hasSetter, a new
// metadata bit added by this fix — see its field comment in
// ModuleMetadata.hpp). An earlier version of this fix declared a stub
// UNCONDITIONALLY for every eligible imported property (mirroring
// declareImportedPropertyGetters's own unconditional-declare stance), reasoning
// that an unreferenced external declaration needs no definition at link time.
// That reasoning covers a plain cross-module `obj.Prop := v` (sema does gate
// that on a real setter, even though — separately — it incorrectly does NOT
// for an imported getter-only property; see issue text) but NOT the itable
// path: Pass D (below) calls ensurePropertyAccessorFn(ts, impl, isSet=true)
// for EVERY property an interface declares read-write, REGARDLESS of whether
// the implementing class's actual property has a setter (no accessor-set
// matching check exists in that lookup — a pre-existing, separate gap). A
// getter-only property inherited from an imported base, satisfying a
// read-write LOCAL interface obligation, hit exactly this: the unconditional
// stub was installed into the itable's setter slot as a REAL relocation
// (unlike a function pointer that is merely never called, an initialized
// global's relocation must resolve at link time even if the itable index is
// never read at runtime) — confirmed by running the existing #2387/#2380 test
// suites, which use exactly this shape: `undefined reference to
// bz$BasePropLib2387T1.BaseWithProp2387T1$Name$propset`. Gating on the real
// hasSetter bit here (skip declaring, so the itable fallback never finds an
// entry and correctly leaves the slot null, exactly as it did before this fix)
// is what makes those existing tests pass again.
void Emitter::declareImportedPropertySetters() {
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* ps = dynamic_cast<sema::PropertySymbol*>(sym);
        if (!ps || ps->isIndexer) continue;
        // Skip if already declared.
        if (importedPropSetterFns_.count(ps)) continue;
        // Also skip interface properties: those dispatch through the itable.
        if (ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface)
            continue;
        // fix #3267 (§29.1 + §29.2 / §23): populate for VIRTUAL imported properties
        // with the thunk that loads `vt$<Owner>[slot]` and forwards `this`,
        // mirroring the getter twin above. Same shape as #3267's getter fix;
        // a setter on an imported virtual property has no entry in this map
        // today and a for-in Current/SUM/ASSIGN pattern that happens to read
        // or write through it would silently no-op the same way. Refcounted-
        // setter semantics on a virtual Current are uncommon (Current is
        // almost always read-only), so this half is mostly symmetric
        // completeness rather than a confirmed bug, but applying the same
        // fix keeps the two twins in lockstep so a future setter-only shape
        // cannot diverge.
        if (propSetSlot_.count(ps)) {
            if (llvm::Function* fwd =
                    importedVirtualAccessorSlotFn(ps, /*isSet=*/true))
                importedPropSetterFns_[ps] = fwd;
            // fix #3231 (§12.3 / §23 / §2.8.3 rule 4, v0.252): the SETTER
            // twin of the getter-side direct-entry population just above.
            // `base.P := v` (§12.3) needs the OWNER's own setter body, not
            // the vtable-dispatching thunk (which would run the local
            // override on a derived class). The widened exporter
            // (emitExportedPropertySetters) defines
            // `bz$<Class>$<Prop>$propset` for VIRTUAL members too; declare
            // the matching external here. Gated on
            // `ctx_.importedPropertyHasSetter(ps)` for the same reason the
            // non-virtual branch is — a getter-only virtual property has
            // no setter stub to declare, and the exporter's erasure of its
            // wrapper means no symbol exists to link against.
            if (ctx_.importedPropertyHasSetter(ps) &&
                !importedPropSetterDirectFns_.count(ps)) {
                sema::TypeRef* retRef = ctx_.importedMemberType(ps);
                llvm::Type* valTy = retRef ? lowerTypeRef(retRef) : i32();
                std::string clsName =
                    ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
                std::string mangled =
                    "bz$" + clsName + "$" + std::string(ps->name) + "$propset";
                llvm::Function* fn = module_->getFunction(mangled);
                if (!fn) {
                    auto* fnTy = llvm::FunctionType::get(
                        llvm::Type::getVoidTy(llvm_), {ptrTy(), valTy}, false);
                    fn = llvm::Function::Create(
                        fnTy, llvm::Function::ExternalLinkage, mangled,
                        module_.get());
                }
                importedPropSetterDirectFns_[ps] = fn;
            }
            continue;
        }
        // fix #2400: skip a genuinely getter-only imported property — see the
        // long comment above this function for why this gate is load-bearing
        // (not just an optimization).
        if (!ctx_.importedPropertyHasSetter(ps)) continue;
        // Derive the value-parameter type from the side table (same source the
        // getter twin uses — §23: get/set share one declared type).
        sema::TypeRef* retRef = ctx_.importedMemberType(ps);
        llvm::Type* valTy = retRef ? lowerTypeRef(retRef) : i32();
        std::string clsName = ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
        std::string mangled =
            "bz$" + clsName + "$" + std::string(ps->name) + "$propset";
        // Re-use an existing module declaration if present (e.g. a double-
        // import from two transitive dependencies with the same symbol).
        if (auto* existing = module_->getFunction(mangled)) {
            importedPropSetterFns_[ps] = existing;
            continue;
        }
        auto* fnTy = llvm::FunctionType::get(
            llvm::Type::getVoidTy(llvm_), {ptrTy(), valTy}, false);
        auto* fn = llvm::Function::Create(
            fnTy, llvm::Function::ExternalLinkage, mangled, module_.get());
        importedPropSetterFns_[ps] = fn;
    }
}


// fix #2885 (§22.12/§22.13/§2.8.2 clause 1/§23, v0.240): the importer half of
// the static-property accessor ABI — declare the no-`this` stubs
// emitExportedStaticPropertyAccessors defines. The gate MIRRORS that emitter's
// gate exactly, on the metadata the importer holds for the same facts, so this
// can only ever declare a symbol the exporter defined:
//   * parent is a public, non-generic Class or Record  (ts->genericParams etc.)
//   * the property is public, static, not an indexer   (modifiers/visibility,
//     both carried verbatim by ModuleLoader's Property branch)
//   * a getter/setter is declared at all (ctx_.importedPropertyHas{Getter,
//     Setter} — the #2461/#2400 bits; the exporter's own half of this is
//     ensurePropertyAccessorFn returning nullptr and the stub being erased).
// A static property is never virtual and never an interface member (§11.8:
// static interface members "may be methods or operators; static constants and
// properties are deferred"), so no vtable/itable exclusion is needed here — the
// instance twins' propGetSlot_/propSetSlot_ checks have nothing to say about
// this shape.
void Emitter::declareImportedStaticPropertyAccessors() {
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* ps = dynamic_cast<sema::PropertySymbol*>(sym);
        if (!ps || ps->isIndexer) continue;
        if (!isStaticProperty(ps)) continue;
        if (ps->visibility != ast::Visibility::Public) continue;
        if (!ps->parent) continue;
        if (ps->parent->kind != ast::TypeDeclKind::Class &&
            ps->parent->kind != ast::TypeDeclKind::Record) continue;
        if (!ps->parent->genericParams.empty()) continue;
        if (ps->parent->visibility != ast::Visibility::Public) continue;
        sema::TypeRef* valRef = ctx_.importedMemberType(ps);
        llvm::Type* valTy = valRef ? lowerTypeRef(valRef) : i32();
        std::string clsName = type_identity::mangledTypeName(ps->parent);
        std::string propName = std::string(ps->name);
        for (bool isSet : {false, true}) {
            if (isSet ? !ctx_.importedPropertyHasSetter(ps)
                      : !ctx_.importedPropertyHasGetter(ps)) continue;
            auto& map = isSet ? importedStaticPropSetterFns_
                              : importedStaticPropGetterFns_;
            if (map.count(ps)) continue;
            std::string mangled = "bz$" + clsName + "$" + propName +
                                  (isSet ? "$spropset" : "$spropget");
            if (auto* existing = module_->getFunction(mangled)) {
                map[ps] = existing;
                continue;
            }
            auto* fnTy =
                isSet ? llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                                {valTy}, false)
                      : llvm::FunctionType::get(valTy, {}, false);
            map[ps] = llvm::Function::Create(
                fnTy, llvm::Function::ExternalLinkage, mangled, module_.get());
        }
    }
}


// fix #2414 (§22.10/§23.4/§2.8.2 clause 1/§2.8.3 rule 4, v0.235): the INDEXER
// analog of declareImportedPropertyGetters — declare an EXTERNAL
// `bz$<Class>$idxget$<arity>` stub for every imported PropertySymbol with
// isIndexer=true that is not virtual (not in propGetSlot_) and not an
// interface member (those dispatch through the itable — out of scope for
// this fix, see xmod_indexer_import_2414_test.cpp's file header "SCOPE"
// note). The parameter/return types come from the reconstructed side tables
// (ctx_.importedMemberType for the element type, each ParameterSymbol's
// resolvedDeclType for an index parameter) — an imported indexer has no
// ast::PropertyDecl to read them from (ModuleLoader.cpp's Indexer case).
//
// fix #2545 (§23.4/§12.1/§2.8.2, v0.236): a VIRTUAL indexer on an IMPORTED
// BASE — the cross-module abstract-typed indexer dispatch — was previously
// SKIPPED here (the `if (propGetSlot_.count(ps)) continue;` line that
// followed), leaving the importer-side call site in `lowerIndexerGet`'s
// `!pd` gate (LlvmBackend_Assign.cpp) without an entry in
// `importedIndexerGetterFns_`, falling through to the `#2491` emitReturn
// zero/null fallback. The iface-indexer twin (dispatch through the itable,
// #2422/#2528) and the LOCAL twin (pd != null, falls through to the ast
// body) both work; the abstract-CLASS dispatch needs a vtable-dispatch
// wrapper emitted here. The wrapper is InternalLinkage (no cross-module ABI
// to maintain — the vtable layout is the cross-module contract, and the
// importer's view matches the exporter's because both came from the same
// metadata). It's then registered in `importedIndexerGetterFns_` so the
// existing `lowerIndexerGet` `!pd` gate picks it up (signature matches
// the indexer's, so the gate's arg-coercion path is unchanged).
void Emitter::declareImportedIndexerGetters() {
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* ps = dynamic_cast<sema::PropertySymbol*>(sym);
        if (!ps || !ps->isIndexer) continue;
        // Skip interface indexers: those dispatch through the itable.
        if (ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface)
            continue;
        if (importedIndexerGetterFns_.count(ps)) continue;
        sema::TypeRef* retRef = ctx_.importedMemberType(ps);
        llvm::Type* retTy = retRef ? lowerTypeRef(retRef) : i32();
        std::vector<llvm::Type*> paramTys;
        paramTys.push_back(ptrTy());  // `this`
        for (sema::Symbol* p : ps->indexerParams) {
            auto* pps = dynamic_cast<sema::ParameterSymbol*>(p);
            sema::TypeRef* pt = pps ? pps->resolvedDeclType : nullptr;
            paramTys.push_back(pt ? lowerTypeRef(pt) : i32());
        }
        // fix #2545: emit a vtable-dispatch wrapper for a VIRTUAL imported
        // indexer. The wrapper body is `vptr = load(this); fnptr = load(vptr +
        // slot); return fnptr(this, idx...);` — the slot offset comes from
        // `propGetSlot_` (populated by buildVtable, which is called earlier
        // for both local and imported types). The wrapper's own name encodes
        // the slot offset so an imported base's slot change is observable
        // (avoids stale-link ODR collisions when the same base is imported
        // by two different importers into the same module).
        if (auto slotIt = propGetSlot_.find(ps);
            slotIt != propGetSlot_.end()) {
            std::string clsName = ps->parent ? type_identity::mangledTypeName(ps->parent)
                                             : "";
            std::string wrapperName = "bz$" + clsName + "$vt$idxget$" +
                                       std::to_string(ps->indexerParams.size()) +
                                       "$" +
                                       std::to_string(slotIt->second);
            if (auto* existing = module_->getFunction(wrapperName)) {
                importedIndexerGetterFns_[ps] = existing;
                continue;
            }
            auto* fnTy = llvm::FunctionType::get(retTy, paramTys, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::Function::InternalLinkage, wrapperName,
                module_.get());
            // Emit the dispatch body: load vptr from `this`, GEP to the
            // slot, load the fn-ptr, and indirect-call it with the wrapper's
            // own args (§22.9 / §23.4: signature matches the indexer's, so
            // the caller-side lowering unchanged).
            auto* savedFn = currentFn_;
            auto* savedInsert = builder_.GetInsertBlock();
            currentFn_ = fn;
            auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
            builder_.SetInsertPoint(entry);
            llvm::Value* thisPtr = &*fn->args().begin();
            llvm::Value* vptr = builder_.CreateLoad(ptrTy(), thisPtr);
            llvm::Value* slotPtr = builder_.CreateGEP(
                ptrTy(), vptr, {builder_.getInt32(slotIt->second)});
            llvm::Value* fnPtr =
                builder_.CreateLoad(ptrTy(), slotPtr, "idxget");
            std::vector<llvm::Value*> callArgs;
            for (auto& a : fn->args()) callArgs.push_back(&a);
            llvm::Value* result =
                builder_.CreateCall(fnTy, fnPtr, callArgs);
            builder_.CreateRet(result);
            currentFn_ = savedFn;
            if (savedInsert) builder_.SetInsertPoint(savedInsert);
            importedIndexerGetterFns_[ps] = fn;
            // fix #3231 (§12.3 / §23.4 / §2.8.3 rule 4, v0.252): ALSO populate
            // the direct-entry map for `base[i]` (§12.3's `base`-rooted
            // indexer read wants the OWNER's own body). The dispatch wrapper
            // above loads the OWNER's slot — which IS the local override on
            // a derived class — and §12.3 requires the OWNER's
            // implementation. The widened emitExportedIndexerGetters
            // defines `bz$<Class>$idxget$<arity>` for VIRTUAL indexers too;
            // declare the matching external here. (Abstract: exporter side
            // erases the incomplete wrapper, #2832's reject path still
            // arms — correct §12.5 behaviour.)
            if (!importedIndexerGetterDirectFns_.count(ps)) {
                std::string clsName =
                    ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
                std::string mangled = "bz$" + clsName + "$idxget$" +
                                      std::to_string(ps->indexerParams.size());
                llvm::Function* fn = module_->getFunction(mangled);
                if (!fn) {
                    auto* fnTy =
                        llvm::FunctionType::get(retTy, paramTys, false);
                    fn = llvm::Function::Create(
                        fnTy, llvm::Function::ExternalLinkage, mangled,
                        module_.get());
                }
                importedIndexerGetterDirectFns_[ps] = fn;
            }
            continue;
        }
        std::string clsName = ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
        std::string mangled = "bz$" + clsName + "$idxget$" +
                              std::to_string(ps->indexerParams.size());
        // Re-use an existing module declaration if present (e.g. a double-
        // import from two transitive dependencies with the same symbol).
        if (auto* existing = module_->getFunction(mangled)) {
            importedIndexerGetterFns_[ps] = existing;
            continue;
        }
        auto* fnTy = llvm::FunctionType::get(retTy, paramTys, false);
        auto* fn = llvm::Function::Create(
            fnTy, llvm::Function::ExternalLinkage, mangled, module_.get());
        importedIndexerGetterFns_[ps] = fn;
    }
}


// fix #2414: the SETTER twin of declareImportedIndexerGetters immediately
// above. Gates on ctx_.importedPropertyHasSetter(ps) (the reconstructed
// MetaMember::hasSetter bit — #2400's fix, reused for indexers per its own
// field comment in ModuleMetadata.hpp), mirroring declareImportedProperty
// Setters's exact reasoning for why an unconditional declare would be wrong
// (a getter-only indexer's setter symbol was never exported).
//
// fix #2545 (§23.4/§12.1/§2.8.2, v0.236): the SETTER twin of the getter
// fix above — a VIRTUAL read-write indexer on an IMPORTED BASE needs the
// matching vtable-dispatch wrapper registered in
// `importedIndexerSetterFns_` so the call site in `lowerIndexerSet`'s `!pd`
// gate (LlvmBackend_Assign.cpp) finds it.
void Emitter::declareImportedIndexerSetters() {
    for (sema::Symbol* sym : ctx_.importedSymbols()) {
        auto* ps = dynamic_cast<sema::PropertySymbol*>(sym);
        if (!ps || !ps->isIndexer) continue;
        if (ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface)
            continue;
        if (!ctx_.importedPropertyHasSetter(ps)) continue;
        if (importedIndexerSetterFns_.count(ps)) continue;
        sema::TypeRef* retRef = ctx_.importedMemberType(ps);
        llvm::Type* valTy = retRef ? lowerTypeRef(retRef) : i32();
        std::vector<llvm::Type*> paramTys;
        paramTys.push_back(ptrTy());  // `this`
        for (sema::Symbol* p : ps->indexerParams) {
            auto* pps = dynamic_cast<sema::ParameterSymbol*>(p);
            sema::TypeRef* pt = pps ? pps->resolvedDeclType : nullptr;
            paramTys.push_back(pt ? lowerTypeRef(pt) : i32());
        }
        paramTys.push_back(valTy);  // implicit `value`
        // fix #2545: same vtable-dispatch wrapper as the getter side above.
        if (auto slotIt = propSetSlot_.find(ps);
            slotIt != propSetSlot_.end()) {
            std::string clsName = ps->parent ? type_identity::mangledTypeName(ps->parent)
                                             : "";
            std::string wrapperName = "bz$" + clsName + "$vt$idxset$" +
                                       std::to_string(ps->indexerParams.size()) +
                                       "$" +
                                       std::to_string(slotIt->second);
            if (auto* existing = module_->getFunction(wrapperName)) {
                importedIndexerSetterFns_[ps] = existing;
                continue;
            }
            auto* fnTy = llvm::FunctionType::get(
                llvm::Type::getVoidTy(llvm_), paramTys, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::Function::InternalLinkage, wrapperName,
                module_.get());
            auto* savedFn = currentFn_;
            auto* savedInsert = builder_.GetInsertBlock();
            currentFn_ = fn;
            auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
            builder_.SetInsertPoint(entry);
            llvm::Value* thisPtr = &*fn->args().begin();
            llvm::Value* vptr = builder_.CreateLoad(ptrTy(), thisPtr);
            llvm::Value* slotPtr = builder_.CreateGEP(
                ptrTy(), vptr, {builder_.getInt32(slotIt->second)});
            llvm::Value* fnPtr =
                builder_.CreateLoad(ptrTy(), slotPtr, "idxset");
            std::vector<llvm::Value*> callArgs;
            for (auto& a : fn->args()) callArgs.push_back(&a);
            builder_.CreateCall(fnTy, fnPtr, callArgs);
            builder_.CreateRetVoid();
            currentFn_ = savedFn;
            if (savedInsert) builder_.SetInsertPoint(savedInsert);
            importedIndexerSetterFns_[ps] = fn;
            // fix #3231 (§12.3 / §23.4 / §2.8.3 rule 4, v0.252): the SETTER
            // twin of the direct-entry population in
            // declareImportedIndexerGetters above. `base[i] := v` (§12.3
            // bypasses virtual dispatch and writes the OWNER's slot) needs
            // the OWNER's own body, not the dispatch wrapper. The widened
            // emitExportedIndexerSetters defines `bz$<Class>$idxset$<arity>`
            // for VIRTUAL members too; declare the matching external here.
            if (!importedIndexerSetterDirectFns_.count(ps)) {
                std::string clsName =
                    ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
                std::string mangled = "bz$" + clsName + "$idxset$" +
                                      std::to_string(ps->indexerParams.size());
                llvm::Function* fn = module_->getFunction(mangled);
                if (!fn) {
                    auto* fnTy = llvm::FunctionType::get(
                        llvm::Type::getVoidTy(llvm_), paramTys, false);
                    fn = llvm::Function::Create(
                        fnTy, llvm::Function::ExternalLinkage, mangled,
                        module_.get());
                }
                importedIndexerSetterDirectFns_[ps] = fn;
            }
            continue;
        }
        std::string clsName = ps->parent ? type_identity::mangledTypeName(ps->parent) : "";
        std::string mangled = "bz$" + clsName + "$idxset$" +
                              std::to_string(ps->indexerParams.size());
        if (auto* existing = module_->getFunction(mangled)) {
            importedIndexerSetterFns_[ps] = existing;
            continue;
        }
        auto* fnTy = llvm::FunctionType::get(
            llvm::Type::getVoidTy(llvm_), paramTys, false);
        auto* fn = llvm::Function::Create(
            fnTy, llvm::Function::ExternalLinkage, mangled, module_.get());
        importedIndexerSetterFns_[ps] = fn;
    }
}


// §2.5 / §2.6 step 4 / §22.7 (issue #328 FINDING [7]): declare an IMPORTED
// constructor as an EXTERNAL `void(ptr this, params...)` function so a
// cross-module `new ImportedT(args)` binds to the dependency's emitted
// `bz$<Type>$ctor` at link time. The signature mirrors declareFunctions' own
// ctor declaration above (this pointer first, then a parameter per ctor param,
// by-ref params passed as pointers); the parameter types come from the imported
// ctor's reconstructed ParameterSymbols (resolvedDeclType). Cached in ctorFns_
// so repeated `new`s of the same type reuse one declaration. Engages only on the
// imported path (lowerNew gates on ctx_.isImported), so the single-module ctor
// declaration loop is untouched.
llvm::Function* Emitter::declareImportedCtor(const sema::ConstructorSymbol* cs) {
    auto it = ctorFns_.find(const_cast<sema::ConstructorSymbol*>(cs));
    if (it != ctorFns_.end()) return it->second;
    std::vector<llvm::Type*> paramTys;
    paramTys.push_back(ptrTy());  // this
    for (sema::Symbol* p : cs->params) {
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(p);
        sema::TypeRef* pt = ps ? ps->resolvedDeclType : nullptr;
        // fix #3095 / §4.7: lowerParamTypeRef — the imported-ctor face.
        paramTys.push_back(isByRefMod(ps ? ps->modifier : std::string_view())
                               ? ptrTy()
                               : (pt ? lowerParamTypeRef(pt) : i32()));
    }
    auto* fnType = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                           paramTys, /*isVarArg=*/false);
    std::string cls = cs->parent ? type_identity::mangledTypeName(cs->parent) : "";
    auto* fn = llvm::Function::Create(fnType, llvm::Function::ExternalLinkage,
                                      ctorLinkageName(cls, cs->params, ctx_),
                                      module_.get());
    ctorFns_[const_cast<sema::ConstructorSymbol*>(cs)] = fn;
    return fn;
}

// §19 / §A.8 (#957): a NamedPattern whose qualified name resolves to a named
// CONST (`C.K`, or a bare own-class/module const) is a constant-equality
// pattern, not a type test. The pattern name carries no resolved-symbol entry
// (a QualifiedName, not an Expr), so resolve it by name against the const
// symbols and fold its compile-time value (the same fold constMemberValue uses
// for a const READ). Returns null when the name is not a const, leaving the
// type-test / enum-constant handlers (or the deferred-null fall-through) to
// take over.
llvm::Value* Emitter::constValueForPatternName(
        const ast::NamedPattern* np) {
    if (!np || !np->name || np->name->parts.empty()) return nullptr;
    const ast::QualifiedName* name = np->name.get();
    std::string_view last = name->parts.back();
    // fix #2845 / §19.3 / §2.8.3 rule 4 (v0.240): an imported ConstMemberSymbol
    // has `decl == nullptr` (ModuleLoader never re-parses non-generic const
    // bodies), so the local-const `lowerExpr` path would return nullptr. The
    // textual value travels in the dependency metadata
    // (`ctx_.importedConstValue(cs)`), foldable through the same
    // `foldImportedConstText` helper constMemberValue uses for an imported
    // const READ. Drives the const's primitive type from
    // `ctx_.importedMemberType(cs)` — no expression side is available on a
    // Pattern node.
    auto fold = [&](sema::ConstMemberSymbol* cs) -> llvm::Value* {
        // SEAM-ACCESSOR: local-path cast; `if (!cs->decl)` two lines
        // below is the imported fallback via ctx_.importedConstValue. #3152
        auto* cd = dynamic_cast<const ast::ConstDecl*>(cs->decl);
        if (cd && cd->value) return lowerExpr(*cd->value);
        if (!cs->decl) {
            if (const std::string* text = ctx_.importedConstValue(cs)) {
                if (!text->empty()) {
                    const sema::TypeRef* rt = ctx_.importedMemberType(cs);
                    return foldImportedConstText(*text, rt);
                }
            }
        }
        return nullptr;  // no foldable value — leave to other handlers
    };
    // §19.3 (v0.226, #1853): a BARE name resolving to a LOCAL compile-time
    // const. constValueForPatternName previously searched only ConstMemberSymbol
    // (const MEMBERS), so a local `const K := 7` used as `case n of K` resolved
    // to nullptr → the arm chain was silently truncated / a clean backend
    // diagnostic (#1847 guard). Sema's checkTopLevelNamedPattern records the
    // scope-correct LocalSymbol on the pattern (locals are not in `symbols()`,
    // and a flat name search could not honour shadowing); fold its initializer
    // exactly like the local-const READ path. Only a compile-time-classified
    // const reaches here — sema rejects a runtime const as a pattern constant
    // (§17.14), so the fold never re-evaluates a runtime expression.
    if (name->parts.size() == 1) {
        if (auto* sym = ctx_.patternSymbol(*np)) {
            if (auto* ls = dynamic_cast<sema::LocalSymbol*>(sym)) {
                if (ls->isCompileTimeConst && ls->decl) {
                    if (auto* lcd =
                            dynamic_cast<const ast::LocalConstDecl*>(ls->decl)) {
                        if (lcd->value) return lowerExpr(*lcd->value);
                    }
                }
            }
        }
    }
    // Qualified `C.K`: `K` is a const member of the type named just before it.
    // fix #2845: walk imported symbols after the local pass — an IMPORTED
    // type's members live under the imported TypeSymbol (ModuleLoader
    // populates them from MetaMember records), and an imported ConstMember
    // has no AST decl (so the local `lowerExpr` path was the loud "no
    // foldable value" dead-end). The imported-const textual fold above
    // recovers the value.
    if (name->parts.size() >= 2) {
        std::string_view typeName = name->parts[name->parts.size() - 2];
        for (const auto& sym : ctx_.symbols()) {
            auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
            if (!ts || ts->name != typeName) continue;
            for (sema::Symbol* m : ts->members)
                if (m && m->name == last)
                    if (auto* cs = dynamic_cast<sema::ConstMemberSymbol*>(m))
                        return fold(cs);
        }
        for (const sema::Symbol* sym : ctx_.importedSymbols()) {
            auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym);
            if (!ts || ts->name != typeName) continue;
            for (sema::Symbol* m : ts->members)
                if (m && m->name == last)
                    if (auto* cs = dynamic_cast<sema::ConstMemberSymbol*>(m))
                        return fold(cs);
        }
        return nullptr;
    }
    // Bare `K`: accept only a UNIQUE const of that name (an ambiguous bare name
    // is left deferred — never mis-resolved to an unrelated class's const). The
    // same symbol can appear both flat in ctx_.symbols() and under its owning
    // type's `members`, so dedup by pointer before counting.
    // fix #2845: walk imported symbols too — a module-level `const K := 7` in
    // a dependency surfaces as a ConstMemberSymbol under that module's
    // imported TypeSymbol (and, for a class-level const, in `ts->members`),
    // and the same uniqueness discipline keeps the resolution correct when
    // local AND imported candidates are both visible.
    std::unordered_set<const sema::ConstMemberSymbol*> seen;
    auto consider = [&](sema::Symbol* m) {
        if (auto* cs = dynamic_cast<sema::ConstMemberSymbol*>(m))
            if (cs->name == last) seen.insert(cs);
    };
    for (const auto& sym : ctx_.symbols()) {
        consider(sym.get());
        if (auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get()))
            for (sema::Symbol* m : ts->members) consider(m);
    }
    for (const sema::Symbol* sym : ctx_.importedSymbols()) {
        consider(const_cast<sema::Symbol*>(sym));
        if (auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym))
            for (sema::Symbol* m : ts->members) consider(m);
    }
    return seen.size() == 1
               ? fold(const_cast<sema::ConstMemberSymbol*>(*seen.begin()))
               : nullptr;
}


// §19.3 (v0.182, #1852): lower a type-test pattern whose type is a bare type
// parameter T, resolved to the concrete substituted type `ct` at THIS
// monomorphized instantiation. `case x of T` and `var x: T` share one §19.3
// rule — "test against the substituted type argument, per instantiation" — so
// both route here after resolving T. The emission mirrors the concrete-type
// handlers in patternMatches: a class/interface → runtime is-a against the
// PER-MONOMORPHIZATION descriptor (#1843 perInstDescriptorForTarget, so
// `T=Wrap<int>` does not match a `Wrap<string>` scrutinee — the shared erased
// descriptor would over-match); a built-in exception → the btd$ descriptor is-a
// (like #1854); a value-builtin (DateTime/Guid/… — no reference descriptor) → a
// well-formed never-match; a record/enum → static decidability; a primitive
// incl. string → the boxed / same-primitive test. Returns null ONLY for a kind
// it cannot lower; the caller then emits a TERMINATED never-match (never a
// return-nullptr, which would leave `case.end` unterminated → malformed IR).
llvm::Value* Emitter::emitTypeParamPatternTest(const sema::TypeRef* ct,
                                               llvm::Value* scrut,
                                               const sema::TypeRef* scrutTy,
                                               SourceLocation loc) {
    if (!ct) return nullptr;

    // §12.7/§2.8.3 rule 4/§19.3 (#2012, #2069): `ct` is the type argument a bare `case`/
    // `is` type-parameter pattern (`case o of var x: T`) resolved to at this
    // monomorphization. If it is a CONSTRUCTED generic whose own argument is
    // runtime-erased (`T=Wrap<(int)->int>`), the descriptor collapses onto a
    // sibling and a Wrap<(string)->string> value would MIS-bind (probe
    // /var/tmp/bezel-scratch/laneF/p_case_bareparam.bzl: rc=0, answered TRUE on
    // c3ea38c). REJECT — the whole target came from a type variable, so pass
    // targetFromTypeVar=true. Returns a well-formed never-match on reject; the
    // reported Error fails the compile.
    if (rejectCollapsedTypeTestTarget(ct, loc, /*targetFromTypeVar=*/true))
        return builder_.getInt1(false);

    // Is `scrut` a heap object that carries a vtable/descriptor emitIsA can
    // walk? A runtime is-a only makes sense on a class/interface/Object/built-in-
    // exception scrutinee; against a value primitive or an unboxed value type the
    // test can never match (return false, do not fault emitIsA on a non-object).
    auto scrutObjectLike = [&]() -> bool {
        return !scrutTy ||
            (scrutTy->kind == sema::TypeRef::Kind::Named && scrutTy->declaration &&
             (scrutTy->declaration->kind == ast::TypeDeclKind::Class ||
              scrutTy->declaration->kind == ast::TypeDeclKind::Interface)) ||
            (scrutTy->kind == sema::TypeRef::Kind::Primitive &&
             scrutTy->primitive == sema::PrimitiveType::Object) ||
            isBuiltinExceptionTypeRef(scrutTy);
    };
    // Could the scrutinee's runtime value be a bare bz_string* (a vtable-less
    // string in an Object or interface)? A string has no leading descriptor word,
    // so emitIsA would fault walking it — guard on it. Mirrors lowerTypeTest's
    // `mightHoldString` (Object or interface static type).
    auto scrutMayBeString = [&]() -> bool {
        if (!scrutTy) return true;
        if (scrutTy->kind == sema::TypeRef::Kind::Primitive &&
            scrutTy->primitive == sema::PrimitiveType::Object)
            return true;
        if (scrutTy->kind == sema::TypeRef::Kind::Named && scrutTy->declaration &&
            scrutTy->declaration->kind == ast::TypeDeclKind::Interface)
            return true;
        return false;
    };
    // Emit the runtime is-a against `desc`, short-circuiting a runtime string to
    // false when the scrutinee could hold one (emitIsA would fault walking a
    // vtable-less bz_string*). Mirrors lowerTypeTest's / patternMatches' guard.
    auto guardedIsA = [&](llvm::GlobalVariable* desc) -> llvm::Value* {
        if (!scrutMayBeString()) return emitIsA(scrut, desc, ct);
        llvm::BasicBlock* preBB = builder_.GetInsertBlock();
        auto* isStrFn = runtime_.declare("bz_obj_is_string", i32(), {ptrTy(), ptrTy()});
        llvm::Value* isStr = builder_.CreateICmpNE(
            builder_.CreateCall(isStrFn, {scrut, vtableTablePtr()}),
            builder_.getInt32(0));
        auto* doIsaBB = llvm::BasicBlock::Create(llvm_, "tp.isa", currentFn_);
        auto* joinBB = llvm::BasicBlock::Create(llvm_, "tp.isa.join", currentFn_);
        builder_.CreateCondBr(isStr, joinBB, doIsaBB);
        builder_.SetInsertPoint(doIsaBB);
        llvm::Value* isa = emitIsA(scrut, desc, ct);
        llvm::BasicBlock* isaEnd = builder_.GetInsertBlock();
        builder_.CreateBr(joinBB);
        builder_.SetInsertPoint(joinBB);
        auto* phi = builder_.CreatePHI(i1(), 2);
        phi->addIncoming(builder_.getInt1(false), preBB);
        phi->addIncoming(isa, isaEnd);
        return phi;
    };

    // A VALUE-BUILTIN substitution (DateTime/TimeSpan/Guid/… — isValueBuiltin, or
    // declaration=null with a value-builtin name). Its declaration kind is Class
    // but it carries NO reference descriptor (descriptorForPatternName /
    // boxDescriptorFor both miss it), exactly as the CONCRETE `case o of DateTime`
    // form does; §19.3 makes the type-param form behave identically to that
    // concrete form. Emit a well-formed never-match (the honest, IR-valid result:
    // a value-builtin boxed into Object is not yet a walkable box either — a
    // separate lowering gap, filed as #1945). Checked BEFORE the class/interface
    // branch so it does not enter emitIsA with a descArray_ miss — the #1852
    // blocker-1 malformed-IR crash. (If a box descriptor ever exists, is-a it.)
    bool isValueBuiltin =
        (ct->declaration && ct->declaration->isValueBuiltin) ||
        (ct->kind == sema::TypeRef::Kind::Named && !ct->declaration &&
         sema::isValueBuiltinByName(ct->headName()));
    if (isValueBuiltin) {
        if (scrut->getType()->isPointerTy() && scrutObjectLike())
            if (llvm::GlobalVariable* desc = boxDescriptorFor(ct))
                return guardedIsA(desc);
        return builder_.getInt1(false);
    }

    // An entry (stdlib §4.8) is a sealed value type: over a box the test is the
    // box's own type, over an unboxed value it is decided statically.
    //
    // fix #11371 (round 3) (§19.3 / §19.5 / §31.4 / stdlib §2.15, v0.376):
    // the WHOLE built-in record family answers here, not just the entry: a
    // built-in record is a sealed value type exactly as the entry is (spec
    // §31.4's `ExceptionInfo`, stdlib §2.15's `JsonOptions`), so over a box
    // the test is the box's own runtime type identity (§8.6 / §12.7 — the
    // box's word 0, the SAME global the type test reads through
    // `boxDescriptorFor`), and over an unboxed value it is decided
    // statically.
    //
    // ONE predicate for the family (`sema::isBuiltinRecordWithComponents` —
    // the record whose runtime layout IS its declared components), the SAME
    // predicate the boxing (§8.6), the equality (§9.1) and the text (§8.5)
    // sites share: the identity a type test reads and the identity the box
    // bears are the SAME global, so the test cannot drift from the box.
    if (isDictEntryRecordTy(ct) || isNullableDictEntryTy(ct) ||
        sema::isBuiltinRecordWithComponents(ct)) {
        if (scrut->getType()->isPointerTy())
            return scrutObjectLike() ? guardedIsA(boxDescriptorFor(ct))
                                     : builder_.getInt1(false);
        return builder_.getInt1(
            scrutTy && type_identity::typeIdentitySpelling(
                           boxedTypeOf(scrutTy)) ==
                           type_identity::typeIdentitySpelling(boxedTypeOf(ct)));
    }

    // A class or interface substitution: runtime is-a. #1843: for a CONSTRUCTED
    // generic target (`T=Box<int>`) resolve the per-monomorphization descriptor
    // so it does not match a sibling instantiation (`Box<string>`); a non-generic
    // or erased target keeps its shared descArray_ descriptor.
    if (ct->kind == sema::TypeRef::Kind::Named && ct->declaration &&
        (ct->declaration->kind == ast::TypeDeclKind::Class ||
         ct->declaration->kind == ast::TypeDeclKind::Interface)) {
        if (!scrut->getType()->isPointerTy() || !scrutObjectLike())
            return builder_.getInt1(false);
        llvm::GlobalVariable* desc = perInstDescriptorForTarget(ct);
        if (!desc) {
            auto it = descArray_.find(ct->declaration);
            if (it == descArray_.end()) return nullptr;
            desc = it->second;
        }
        return guardedIsA(desc);
    }

    // A built-in exception substitution (`Box<IOException>`): no user TypeSymbol
    // (ct->declaration null) but a heap object whose vtable[0] is the btd$<name>
    // descriptor emitIsA walks (#1854). §19.3: "the same rule as catch arms".
    // The is-a is correct for the descriptor handed to it; note that two distinct
    // built-in-exception type ARGUMENTS to one generic currently collapse to a
    // single monomorphization (#1944), so per-instantiation distinctness for
    // built-in-exception args is limited at the monomorphization layer, not here.
    if (isBuiltinExceptionTypeRef(ct) && ct->astNode && ct->astNode->name &&
        !ct->astNode->name->parts.empty()) {
        auto bit =
            builtinDesc_.find(std::string(ct->astNode->name->parts.back()));
        if (bit != builtinDesc_.end()) {
            if (!scrut->getType()->isPointerTy() || !scrutObjectLike())
                return builder_.getInt1(false);
            return guardedIsA(bit->second);
        }
    }

    // A record or enum substitution: a sealed value type with no subtyping, so
    // over an UNBOXED scrutinee the test is statically decidable (mirrors the
    // concrete typed-binding record/enum branch — the scrutinee's static type
    // either IS the record/enum or is not).
    // #2177 (§19.3 v0.182): a BOXED record inside an Object (a pointer
    // scrutinee) is a runtime type-test. The CONCRETE form `var x:
    // Pair<int,string>` matches a boxed Object scrutinee precisely post-#1939
    // leg 2 (per-monomorphization box chain via perInstDescriptorForTarget for
    // a constructed generic record; the shared box descriptor via
    // boxDescriptorFor otherwise), and §19.3 makes the type-PARAMETER form
    // behave identically — "all type-pattern rules then apply to the
    // substituted type". Pre-#1939 the concrete form returned false for a
    // pointer scrutinee too, so this branch's never-match early-out was then
    // consistent; it is the one remaining gap after #1939 leg 2. An enum
    // target has no per-instantiation descriptor (perInstDescriptorForTarget
    // admits Class/Interface/Record only) and may lack a box descriptor; absent
    // either the test stays a well-formed never-match.
    if (ct->kind == sema::TypeRef::Kind::Named && ct->declaration &&
        (ct->declaration->kind == ast::TypeDeclKind::Record ||
         ct->declaration->kind == ast::TypeDeclKind::Enum)) {
        if (scrut->getType()->isPointerTy() && scrutObjectLike()) {
            if (llvm::GlobalVariable* desc = perInstDescriptorForTarget(ct))
                return guardedIsA(desc);
            if (llvm::GlobalVariable* desc = boxDescriptorFor(ct))
                return guardedIsA(desc);
            return builder_.getInt1(false);
        }
        const sema::TypeRef* rScrutTy = resolveTypeParamRef(scrutTy);
        bool sameType = rScrutTy && rScrutTy->declaration == ct->declaration;
        return builder_.getInt1(sameType);
    }

    // A primitive substitution.
    if (ct->kind == sema::TypeRef::Kind::Primitive) {
        const sema::TypeRef* rScrutTy = resolveTypeParamRef(scrutTy);
        bool scrutSamePrim = rScrutTy &&
                             rScrutTy->kind == sema::TypeRef::Kind::Primitive &&
                             rScrutTy->primitive == ct->primitive &&
                             !rScrutTy->nullable;

        // T = Object: matches any non-null reference (§19.5 — a type pattern
        // never matches null). A non-pointer scrutinee cannot be an Object.
        if (ct->primitive == sema::PrimitiveType::Object) {
            if (scrut->getType()->isPointerTy())
                return builder_.CreateICmpNE(
                    scrut, llvm::ConstantPointerNull::get(ptrTy()),
                    "tp.obj.nonnull");
            return builder_.getInt1(false);
        }

        // T = string against a pointer scrutinee (a `string`/`string?` or a
        // boxed Object): match a non-null string value (mirrors the `var n:
        // string` branch in patternMatches).
        if (ct->primitive == sema::PrimitiveType::String &&
            scrut->getType()->isPointerTy()) {
            llvm::Value* nonNull = builder_.CreateICmpNE(
                scrut, llvm::ConstantPointerNull::get(ptrTy()),
                "tp.str.nonnull");
            // A statically `string`/`string?` scrutinee: non-null suffices.
            if (rScrutTy && rScrutTy->kind == sema::TypeRef::Kind::Primitive &&
                rScrutTy->primitive == sema::PrimitiveType::String)
                return nonNull;
            // An Object/interface scrutinee: a runtime is-string test, guarded so
            // bz_obj_is_string is never called on null.
            llvm::BasicBlock* preBB = builder_.GetInsertBlock();
            auto* isStrFn = runtime_.declare("bz_obj_is_string", i32(), {ptrTy(), ptrTy()});
            auto* chkBB = llvm::BasicBlock::Create(llvm_, "tp.str.chk", currentFn_);
            auto* joinBB =
                llvm::BasicBlock::Create(llvm_, "tp.str.join", currentFn_);
            builder_.CreateCondBr(nonNull, chkBB, joinBB);
            builder_.SetInsertPoint(chkBB);
            llvm::Value* isStr = builder_.CreateICmpNE(
                builder_.CreateCall(isStrFn, {scrut, vtableTablePtr()}),
                builder_.getInt32(0));
            llvm::BasicBlock* chkEnd = builder_.GetInsertBlock();
            builder_.CreateBr(joinBB);
            builder_.SetInsertPoint(joinBB);
            auto* phi = builder_.CreatePHI(i1(), 2);
            phi->addIncoming(builder_.getInt1(false), preBB);
            phi->addIncoming(isStr, chkEnd);
            return phi;
        }

        // T = a value primitive (int, bool, …) boxed in an Object (a pointer
        // scrutinee): a runtime is-a against the boxed primitive's descriptor,
        // short-circuiting a string. Mirrors the boxed-primitive branch in
        // patternMatches.
        if (!scrutSamePrim && scrut->getType()->isPointerTy())
            if (llvm::GlobalVariable* desc = boxDescriptorFor(ct))
                return guardedIsA(desc);

        // A non-pointer scrutinee already the same primitive: static match; a
        // differing value primitive can never match.
        return builder_.getInt1(scrutSamePrim);
    }

    return nullptr;  // not a lowerable type-test kind — caller falls back
}


void Emitter::emitThrowBuiltin(const char* name) {
    auto vit = builtinVtable_.find(name);
    if (vit == builtinVtable_.end()) return;
    // §31.4: kExcObjSize object; slot0=vtable, message/causechain/paramname/
    // supersededchain slots left null by calloc (a guard-thrown exception
    // carries none).
    llvm::Value* obj = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64(kExcObjSize)});
    builder_.CreateStore(vit->second, obj);
    builder_.CreateStore(obj, emitExcSlot());
    emitUnwindDisposals();
    builder_.CreateBr(unwindBB());
}

// fix #2337 (stdlib §2.15 Errors, v0.360): a deserializer's own read fault —
// emitThrowBuiltin("SerializationException") plus the fault location the
// stdlib requires ("`Offset` for the binary format, `Line`/`Column` for JSON"),
// taken from the reader `derPtr` at its current position (bz_ser_locate_exc).
// The write side keeps emitThrowBuiltin, so its instances carry no location.
void Emitter::emitThrowSerReadFault(llvm::Value* derPtr) {
    auto vit = builtinVtable_.find("SerializationException");
    if (vit == builtinVtable_.end()) return;
    llvm::Value* obj = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64(kExcObjSize)});
    builder_.CreateStore(vit->second, obj);
    if (derPtr) {
        auto* fn = runtime_.declare("bz_ser_locate_exc",
                                    llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()});
        builder_.CreateCall(fn, {obj, derPtr});
    }
    builder_.CreateStore(obj, emitExcSlot());
    emitUnwindDisposals();
    builder_.CreateBr(unwindBB());
}

// §22.16 (v0.203, #2053): construct + throw a ContractViolationException
// carrying `msgStr` (a lowered bz_string pointer) as its Message slot. The
// Message slot is at byte offset 8 of the uniform kExcObjSize block (§31.4);
// calloc zero-fills the rest (InnerException/CauseChain/ParamName left null).
void Emitter::emitThrowContractViolation(llvm::Value* msgStr) {
    auto vit = builtinVtable_.find("ContractViolationException");
    if (vit == builtinVtable_.end()) {
        // Defensive: ContractViolationException is registered in the same
        // slice as this helper; if it is somehow missing, fall back to a
        // bare Exception throw so the unwind path is still well-formed.
        emitThrowBuiltin("Exception");
        return;
    }
    llvm::Value* obj = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64(kExcObjSize)});
    builder_.CreateStore(vit->second, obj);
    // Message ptr is at byte offset 8 — slot 1 of the raw built-in layout.
    auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
    llvm::Value* msgSlot =
        builder_.CreateGEP(i8Ty, obj, builder_.getInt64(8));
    builder_.CreateStore(msgStr, msgSlot);
    builder_.CreateStore(obj, emitExcSlot());
    emitUnwindDisposals();
    builder_.CreateBr(unwindBB());
}

// §22.16 (v0.203, #2053): the always-on requires prologue. For each
// `requires` clause in declaration order, lower its expression and invert;
// on false, throw ContractViolationException with a message naming the
// clause kind and the qualified member. The clause expression is typed
// `bool` (§22.16 typing) and pure (no effects), so evaluating it before
// the body is observably equivalent to eliding it for every non-violating
// call. Purity of the lowering itself is the §22.15 admission's burden.
// fix #3611 (§22.16 / §12.1, v0.286): an inherited `requires` clause's
// `IdentifierExpr` nodes are bound by sema to the BASE member's parameter
// symbols. Lowering them in the OVERRIDE's compilation looks them up in the
// override's `paramSlots_` (keyed on symbol identity), where they are absent
// — the slot reads back garbage or nullptr and `lowerExpr` propagates nullptr
// up the BinaryExpr chain (no throw edges, the prologue silently no-ops).
//
// The fix is a scoped rebind: for each `IdentifierExpr` in the inherited
// clause expression, save the BASE's `ctx_.exprSymbol` mapping, install the
// OVERRIDE's parameter symbol that matches the IDENTIFIER NAME (parameters
// in an override are required to share the base's parameter names per
// §12.1's exact-match rule, so the name lookup is total), then restore after
// lowering so the BASE compilation still sees its own bindings. `this` and
// `base` rebind to the override's `currentThis_` (the codegen's `this`/
// `base` IdentifierExpr path returns `currentThis_` regardless of the
// sema binding — checked before the `paramSlots_` lookup — so no rebind is
// actually needed for them, but listing them keeps the contract uniform).
//
// This walker covers the expression shapes a `requires` clause can carry per
// the spec — arithmetic / comparison / short-circuit / method-call / member-
// access / index — mirroring `CaptureWalker` in LlvmBackend_Layout.cpp
// (which is the only existing comprehensive walker but lives in an
// anonymous namespace there). The walker is intentionally narrower than a
// general expression visitor: `requires` clauses are typed `bool` and
// pure (§22.16 / §22.15), so they admit only expressions a pure context
// admits, which excludes a handful of statement-only forms the general
// walker visits.
static void rebindInheritedClauseExprs(
    const sema::SemaContext& ctx,
    const ast::Expr* e,
    const std::vector<sema::Symbol*>& overrideParams,
    std::unordered_map<const ast::IdentifierExpr*, sema::Symbol*>& saved,
    const std::vector<sema::Symbol*>* rootParams = nullptr) {
    if (!e) return;
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
        auto it = saved.find(id);
        if (it == saved.end()) {
            sema::Symbol* prev = ctx.exprSymbol(*id);
            saved.emplace(id, prev);
            // fix #10747 (§22.16 rule 1, v0.361): the clause was declared on
            // `rootParams`' member, whose parameter names an interface
            // implementation need not share (§11.2 matches types, not names),
            // so a root parameter rebinds by POSITION. An identifier that is
            // not one of the root's parameters (a field, a static, `this`)
            // keeps its binding.
            if (rootParams) {
                for (std::size_t i = 0; i < rootParams->size(); ++i) {
                    if ((*rootParams)[i] == prev && prev &&
                        i < overrideParams.size() && overrideParams[i]) {
                        const_cast<sema::SemaContext&>(ctx).setExprSymbol(
                            id, overrideParams[i]);
                        return;
                    }
                }
                return;
            }
            for (sema::Symbol* p : overrideParams) {
                if (p && std::string_view(p->name) == id->name) {
                    const_cast<sema::SemaContext&>(ctx).setExprSymbol(id, p);
                    return;
                }
            }
            // No matching override param — leave the binding alone (the
            // IdentifierExpr is `this`, `base`, a type name, or some other
            // non-parameter symbol; the codegen's own identifier path handles
            // `this`/`base` before any sema lookup, and a type-name read
            // returns nullptr which the prologue propagates as a lowering
            // failure — diagnosed upstream at sema).
        }
        return;
    }
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, b->left.get(), overrideParams, saved, rootParams);
        rebindInheritedClauseExprs(ctx, b->right.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, u->operand.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* c = dynamic_cast<const ast::CallExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, c->callee.get(), overrideParams, saved, rootParams);
        for (auto& a : c->args)
            rebindInheritedClauseExprs(ctx, a.value.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, m->target.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, ix->target.get(), overrideParams, saved, rootParams);
        for (auto& a : ix->indices)
            rebindInheritedClauseExprs(ctx, a.value.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, c->condition.get(), overrideParams, saved, rootParams);
        rebindInheritedClauseExprs(ctx, c->thenValue.get(), overrideParams, saved, rootParams);
        rebindInheritedClauseExprs(ctx, c->elseValue.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* t = dynamic_cast<const ast::TypeTestExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, t->operand.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* c = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, c->target.get(), overrideParams, saved, rootParams);
        return; }
    if (auto* c = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
        rebindInheritedClauseExprs(ctx, c->callee.get(), overrideParams, saved, rootParams);
        for (auto& a : c->args)
            rebindInheritedClauseExprs(ctx, a.value.get(), overrideParams, saved, rootParams);
        return; }
    // Leaf literal expressions (IntegerLiteralExpr, BoolLiteralExpr, StringLiteralExpr,
    // NullLiteralExpr, CharLiteralExpr, etc.) and unbound forms (LambdaExpr, NewExpr,
    // RangeExpr, CollectionLiteralExpr, InterpolatedStringExpr, ObjectLiteralExpr,
    // WithExpr, ThrowExpr, PostfixBangExpr, CastExpr) carry no IdentifierExpr
    // children that need rebinding — or, in the case of NewExpr/RangeExpr/CollectionLiteralExpr,
    // their child IdentifierExprs reference constructors or locals from the
    // ORIGINAL base context that are not the override's parameters. None of
    // these are admissible in a `requires` clause (typed `bool`, pure — §22.16
    // / §22.15); the walker simply has no work for them, and any `IdentifierExpr`
    // they happen to contain resolves correctly via the codegen's own identifier
    // path (literals, type names, constructors) without touching `paramSlots_`.
}

void Emitter::emitRequiresPrologue(
    const std::vector<const ast::ContractClause*>& clauses,
    std::string_view typeName, std::string_view memberName,
    const sema::Symbol* rootMember) {
    // fix #3611 (§22.16 / §12.1, v0.286): see `rebindInheritedClauseExprs`
    // above for the rationale. Walk every clause's expression (LOCAL or
    // INHERITED — the rebind is a no-op for local clauses whose IdentifierExprs
    // already point at the currently-compiled method's parameter symbols, so
    // reinstalling the same symbol is observably identical), save the BASE's
    // `ctx_.exprSymbol` binding for each `IdentifierExpr`, install the
    // OVERRIDE's parameter symbol matched by NAME, then restore the original
    // bindings after lowering so the BASE's own compilation (and any later
    // walk) still sees its sema bindings. `this` and `base` are unmolested
    // — the codegen's IdentifierExpr path returns `currentThis_` for both
    // names BEFORE the sema lookup, so no rebind is needed; the walker leaves
    // unknown names alone.
    std::vector<sema::Symbol*> overrideParams;
    if (currentMethod_) {
        for (auto* p : currentMethod_->params) overrideParams.push_back(p);
    }
    std::unordered_map<const ast::IdentifierExpr*, sema::Symbol*> savedRebinds;
    const std::vector<sema::Symbol*>* rootParams = nullptr;
    if (auto* rm = dynamic_cast<const sema::MethodSymbol*>(rootMember))
        rootParams = &rm->params;
    for (const auto* c : clauses) {
        if (c && c->expr) {
            rebindInheritedClauseExprs(ctx_, c->expr.get(), overrideParams,
                                       savedRebinds, rootParams);
        }
    }
    for (const auto* c : clauses) {
        if (!c) continue;
        if (c->kind != ast::ContractClause::Kind::Requires) continue;
        if (!c->expr) continue;
        llvm::Value* condV = lowerExpr(*c->expr);
        if (!condV) continue;  // lowering failure already diagnosed upstream
        // §22.16: a clause evaluating false raises ContractViolationException.
        llvm::Value* failed = builder_.CreateNot(condV, "req.fail");
        auto* throwBB =
            llvm::BasicBlock::Create(llvm_, "req.throw", currentFn_);
        auto* contBB =
            llvm::BasicBlock::Create(llvm_, "req.cont", currentFn_);
        builder_.CreateCondBr(failed, throwBB, contBB);
        builder_.SetInsertPoint(throwBB);
        std::string msg = std::string("requires precondition of ") +
                          std::string(typeName) + "." +
                          std::string(memberName) + " failed";
        llvm::Value* msgStr = lowerStringLiteral("\"" + msg + "\"", false);
        emitThrowContractViolation(msgStr);
        builder_.SetInsertPoint(contBB);
    }
    // fix #3611: restore the BASE's `ctx_.exprSymbol` bindings so the BASE
    // compilation (which runs later and sees the same shared AST) and any
    // subsequent walk of the same expressions still see the sema-resolved
    // symbols. The rebind is a no-op for clauses whose IdentifierExprs were
    // never touched (the local-clause path's IdentifierExprs are already
    // bound to `currentMethod_`'s symbols, which the rebind reinstalls as
    // the same value — saving then restoring the same value is observably
    // identical).
    for (auto& [id, prev] : savedRebinds) {
        ctx_.setExprSymbol(id, prev);
    }
}


// fix #10747 (§22.16 rules 1 and 4, v0.361): the inherited `requires` of a
// member that overrides a base member or implements an interface member.
// One contract root is the plain prologue. With several, "effective `requires`
// = the disjunction over roots of each root's clause conjunction ... if none
// is satisfied the violation ..." -- a caller reached the member through SOME
// static type and established THAT root's precondition, so a clause of
// another root that fails must not reject it. Each root's clauses are lowered
// in order, a failed clause falling through to the next root, and a satisfied
// root skipping the rest.
void Emitter::emitInheritedRequiresPrologue(
    const sema::MethodSymbol* ms, std::string_view typeName,
    std::string_view memberName) {
    if (!ms || ms->inheritedRequiresRoots.empty()) return;
    const auto& roots = ms->inheritedRequiresRoots;
    if (roots.size() == 1) {
        emitRequiresPrologue(roots[0].clauses, typeName, memberName,
                             roots[0].rootMember);
        return;
    }
    std::vector<sema::Symbol*> overrideParams;
    if (currentMethod_)
        for (auto* p : currentMethod_->params) overrideParams.push_back(p);
    auto* throwBB = llvm::BasicBlock::Create(llvm_, "req.throw", currentFn_);
    auto* okBB = llvm::BasicBlock::Create(llvm_, "req.cont", currentFn_);
    for (std::size_t ri = 0; ri < roots.size(); ++ri) {
        const bool last = ri + 1 == roots.size();
        llvm::BasicBlock* failBB =
            last ? throwBB
                 : llvm::BasicBlock::Create(llvm_, "req.root", currentFn_);
        const std::vector<sema::Symbol*>* rootParams = nullptr;
        if (auto* rm =
                dynamic_cast<const sema::MethodSymbol*>(roots[ri].rootMember))
            rootParams = &rm->params;
        std::unordered_map<const ast::IdentifierExpr*, sema::Symbol*> saved;
        for (const auto* c : roots[ri].clauses)
            if (c && c->expr)
                rebindInheritedClauseExprs(ctx_, c->expr.get(), overrideParams,
                                           saved, rootParams);
        for (const auto* c : roots[ri].clauses) {
            if (!c || c->kind != ast::ContractClause::Kind::Requires ||
                !c->expr)
                continue;
            llvm::Value* condV = lowerExpr(*c->expr);
            if (!condV) continue;  // lowering failure already diagnosed upstream
            auto* nextBB =
                llvm::BasicBlock::Create(llvm_, "req.next", currentFn_);
            builder_.CreateCondBr(condV, nextBB, failBB);
            builder_.SetInsertPoint(nextBB);
        }
        builder_.CreateBr(okBB);  // every clause of this root held
        for (auto& [id, prev] : saved) ctx_.setExprSymbol(id, prev);
        builder_.SetInsertPoint(failBB);
    }
    // No root was satisfied.
    std::string msg = std::string("requires precondition of ") +
                      std::string(typeName) + "." + std::string(memberName) +
                      " failed";
    llvm::Value* msgStr = lowerStringLiteral("\"" + msg + "\"", false);
    emitThrowContractViolation(msgStr);
    builder_.SetInsertPoint(okBB);
}

// §22.16 (v0.203, #2053) Slice 4b: arm the ensures single-exit epilogue.
// Creates the result-temp alloca (for non-void returns) and the epilogue
// basic block, and publishes them via `ensuresFn_` so `emitReturn` redirects
// to the epilogue instead of emitting `ret` directly. The body is then
// lowered with the redirect in effect; `finalizeEnsuresEpilogue` (called by
// the body-emission driver after the body is complete) populates the
// epilogue block. Idempotent in the sense that a body with no `ensures`
// clauses returns false and emitReturn is unchanged. `invariantClass` is the
// class whose invariant must be evaluated at the EXIT edge of this public
// method (per §22.16 "Entry and normal exit of every public instance method");
// null when the caller is a non-public, static, or non-class member (no
// invariant check fires there).
bool Emitter::armEnsuresEpilogue(
    llvm::Function* fn, const std::vector<ast::ContractClause>& clauses,
    const ast::Type* returnTypeNode,
    std::string_view typeName, std::string_view memberName,
    const sema::TypeSymbol* invariantClass) {
    // §22.16 / issue #4386: in unchecked (release) mode — the default — the
    // ensures epilogue is NOT armed, so `ensures` clauses are not emitted at
    // codegen and the body's returns do not redirect through any epilogue
    // block (they go through emitReturn's direct-ret path). The
    // `ensuresResultSlot_` allocation, the `ensuresExitBB_` basic block, and
    // the `insideInvariantCheck_` machinery are all skipped. `requires` is
    // always-on regardless of this bit (gated only on the clause kind, not on
    // this flag).
    if (!checkedContracts_) return false;
    bool hasEnsures = false;
    for (const auto& c : clauses)
        if (c.kind == ast::ContractClause::Kind::Ensures && c.expr) {
            hasEnsures = true;
            break;
        }
    if (!hasEnsures && !invariantClass) return false;
    ensuresFn_ = fn;
    ensuresClauses_ = &clauses;
    ensuresReturnTypeNode_ = returnTypeNode;
    ensuresTypeName_ = std::string(typeName);
    ensuresMemberName_ = std::string(memberName);
    ensuresInvariantClass_ = invariantClass;
    ensuresExitBB_ = llvm::BasicBlock::Create(llvm_, "ens.exit", fn);
    // Result temp: only needed when the function returns a value. For a
    // unit method or a constructor (void return) the epilogue evaluates
    // `ensures` clauses over the frame's current state and then ret-voids.
    if (!fn->getReturnType()->isVoidTy()) {
        ensuresResultSlot_ = entryAlloca(fn->getReturnType());
    } else {
        ensuresResultSlot_ = nullptr;
    }
    return true;
}

// §22.16 (v0.203, #2053) Slice 4b: populate the armed ensures epilogue.
// Sets the builder's insertion point to the epilogue block, evaluates each
// `ensures` clause in declaration order (throwing ContractViolationException
// on a false clause), and finally performs the original return — reload the
// result temp (if any), apply the same box/coerce emitReturn would have
// done, and emit `ret`. The §22.16 ordering — ensures evaluated AFTER the
// return value is bound and BEFORE the frame's scope-end disposals — is
// honored by emitting the epilogue's checks BEFORE the body's unwind
// registration fires (the body's scope-end disposals run on the throw edge
// only; the normal-completion path runs ensures, then ret, leaving the
// caller to drive any remaining out-param copy-out). Clears the armed
// state so a nested callable's body (emitted afterwards) sees no epilogue.

// §22.16 (v0.250, #3038): allocate one frame slot per `old(E)` CallExpr
// found across the current method's ensures clauses. The slot lives in
// the entry block; the entry-time evaluation of E (and the store) happens
// in `captureOldOperands` right after the requires prologue, at the
// §22.16 "after `requires` clauses" evaluation point. The ensures
// clause body's `lowerCall` for an `old(E)` CallExpr loads from this
// slot to read the entry value. Per textual order across all ensures
// clauses; textually identical operands MAY share one binding, but the
// simpler per-AST-node keying is observationally equivalent (the
// operand is pure; two captures of the same expression at the same
// point yield the same value).
void Emitter::allocateOldCaptureSlots(
    llvm::Function* fn,
    const std::vector<ast::ContractClause>& clauses) {
    for (const auto& c : clauses) {
        if (c.kind != ast::ContractClause::Kind::Ensures) continue;
        if (!c.expr) continue;
        // Walk the expression tree to find every `old(E)` CallExpr.
        // A simple recursive walk is enough — the only CallExpr we care
        // about is one whose callee is an IdentifierExpr with name
        // "old" (exactly what sema accepts in this position).
        std::function<void(const ast::Expr&)> walk =
            [&](const ast::Expr& e) {
            if (auto* ce = dynamic_cast<const ast::CallExpr*>(&e)) {
                if (ce->callee) {
                    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                            ce->callee.get())) {
                        if (id->name == "old" && ce->args.size() == 1 &&
                            ce->args[0].value) {
                            // Allocate the slot only if we have not
                            // already (per-AST-node keying). Use the
                            // operand's resolved type from the sema
                            // side — the same TypeRef set on the
                            // CallExpr by ExprTypecheck_Calls.cpp.
                            if (oldCaptureSlots_.find(ce) ==
                                oldCaptureSlots_.end()) {
                                sema::TypeRef* t =
                                    ctx_.exprType(*ce->args[0].value);
                                if (!t) t = ctx_.makeTypeRef();
                                llvm::Type* elt = lowerTypeRef(t);
                                if (elt) {
                                    auto* slot = entryAlloca(elt);
                                    oldCaptureSlots_[ce] = slot;
                                }
                            }
                        }
                    }
                }
                if (ce->callee) walk(*ce->callee);
                for (const auto& a : ce->args)
                    if (a.value) walk(*a.value);
            } else if (auto* be = dynamic_cast<const ast::BinaryExpr*>(&e)) {
                if (be->left) walk(*be->left);
                if (be->right) walk(*be->right);
            } else if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e)) {
                if (ue->operand) walk(*ue->operand);
            } else if (auto* ma =
                           dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
                if (ma->target) walk(*ma->target);
            } else if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&e)) {
                if (ix->target) walk(*ix->target);
                for (const auto& i : ix->indices)
                    if (i.value) walk(*i.value);
            } else if (auto* nc = dynamic_cast<const ast::NullCondCallExpr*>(&e)) {
                if (nc->callee) walk(*nc->callee);
                for (const auto& a : nc->args)
                    if (a.value) walk(*a.value);
            }
        };
        walk(*c.expr);
    }
}

// §22.16 (v0.250, #3038): after the requires prologue passes, evaluate
// every `old(E)` operand and store it into its capture slot. The
// builder is positioned in the entry block at this point (the requires
// checks are emitted in the entry block too, but they branch around the
// capture code — the captures are unconditional, just like `requires`
// always evaluates before the body). On a rejected call (a failed
// `requires`) the captures are dead but harmless: the throw goes out
// before any return edge could read them.
//
// fix #5686 (§22.16 / §6.1 / §6.5, v0.330): the captures run in a DEDICATED
// `old.cap` block that the current block branches into, and the builder is
// left wherever the walk ended — the caller continues from there. The
// previous spelling did `SetInsertPoint(entryBB)` and restored `savedBB`
// afterwards, which is unsound the moment an operand needs CODE rather than
// a load: `old(E)`'s E is an arbitrary pure expression (§22.16), so
// `old(a / b)` routes through `lowerBinary`'s CHECKED path, whose
// `emitGuardThrow` terminates the block it is emitted into and leaves the
// insert point in an unterminated `chk.cont`. The subsequent `CreateStore`
// then landed in `chk.cont` with no terminator, and the restore sent the
// caller back into the already-terminated entry block — "Basic Block in
// function ... does not have terminator! label %chk.cont".
//
// A dedicated block fixes both halves at once and is the same structure
// `emitRequiresPrologue` already uses for the identical guard-split: the
// entry block's `br` terminates it, the walk's own `emitGuardThrow` blocks
// chain inside `old.cap`, and the last block of that chain is unterminated
// and open for the caller to continue into.
//
// No arithmetic is re-implemented here: the operand is lowered by
// `lowerExpr`, which dispatches to `lowerBinary`/`lowerUnary` and so keeps
// §6.1's checked `+ - * / mod` (OverflowException on overflow,
// DivideByZeroException on a zero divisor) and §6.5's shift-domain
// OverflowException — the faults §22.16 requires a clause evaluation to
// propagate as itself. An operand that is NOT arithmetic lowers exactly as
// before (a bare parameter is a load), so this changes only the shapes that
// were previously malformed.
void Emitter::captureOldOperands(
    llvm::Function* fn,
    const std::vector<ast::ContractClause>& clauses) {
    if (oldCaptureSlots_.empty()) return;
    // fix #5686 (§22.16 / §6.1, v0.330): collect the capture sites FIRST,
    // without emitting anything. `oldCaptureSlots_` is not cleared between
    // members, so a non-empty map does NOT imply this member has an `old(E)`
    // — and an `old.cap` block with no store and no terminator would be
    // malformed IR in its own right.
    std::vector<std::pair<llvm::AllocaInst*, const ast::Expr*>> sites;
    // Walk the clauses in textual order so captures happen in spec
    // order (textual position across the member's ensures clauses).
    for (const auto& c : clauses) {
        if (c.kind != ast::ContractClause::Kind::Ensures) continue;
        if (!c.expr) continue;
        std::function<void(const ast::Expr&)> walk =
            [&](const ast::Expr& e) {
            if (auto* ce = dynamic_cast<const ast::CallExpr*>(&e)) {
                if (ce->callee) {
                    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                            ce->callee.get())) {
                        if (id->name == "old" && ce->args.size() == 1 &&
                            ce->args[0].value) {
                            auto it = oldCaptureSlots_.find(ce);
                            if (it != oldCaptureSlots_.end())
                                sites.emplace_back(it->second,
                                                   ce->args[0].value.get());
                            return;  // don't descend into the operand
                        }
                    }
                }
                if (ce->callee) walk(*ce->callee);
                for (const auto& a : ce->args)
                    if (a.value) walk(*a.value);
            } else if (auto* be = dynamic_cast<const ast::BinaryExpr*>(&e)) {
                if (be->left) walk(*be->left);
                if (be->right) walk(*be->right);
            } else if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e)) {
                if (ue->operand) walk(*ue->operand);
            } else if (auto* ma =
                           dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
                if (ma->target) walk(*ma->target);
            } else if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&e)) {
                if (ix->target) walk(*ix->target);
                for (const auto& i : ix->indices)
                    if (i.value) walk(*i.value);
            } else if (auto* nc = dynamic_cast<const ast::NullCondCallExpr*>(&e)) {
                if (nc->callee) walk(*nc->callee);
                for (const auto& a : nc->args)
                    if (a.value) walk(*a.value);
            }
        };
        walk(*c.expr);
    }
    if (sites.empty()) return;
    // Branch into a fresh block for the captures. `SetInsertPoint` on the
    // entry block would append AFTER its terminator once any operand has
    // emitted a guard — the defect #5686 reports.
    auto* capBB = llvm::BasicBlock::Create(llvm_, "old.cap", fn);
    builder_.CreateBr(capBB);
    builder_.SetInsertPoint(capBB);
    // §22.16: "evaluated exactly once per invocation". Each operand is
    // lowered by `lowerExpr` — the SAME lowering a body-statement operand
    // gets, so an arithmetic operand carries §6.1's / §6.5's checked
    // faults rather than an unchecked wrap.
    for (const auto& [slot, operand] : sites) {
        llvm::Value* v = lowerExpr(*operand);
        if (v) builder_.CreateStore(v, slot);
    }
    // fix #5686 (§22.16 / §6.1, v0.330): deliberately NO restore of the
    // caller's insert block. The walk may have terminated `old.cap` (or a
    // `chk.cont` it chained into) and the last block of that chain is where
    // the caller's next instruction belongs; restoring would append after a
    // terminator. The caller continues from `builder_.GetInsertBlock()`.
}

void Emitter::finalizeEnsuresEpilogue() {
    if (!ensuresFn_) return;
    llvm::Function* fn = ensuresFn_;
    const auto* clauses = ensuresClauses_;
    std::string typeName = std::move(ensuresTypeName_);
    std::string memberName = std::move(ensuresMemberName_);
    const ast::Type* retTypeNode = ensuresReturnTypeNode_;
    llvm::AllocaInst* resultSlot = ensuresResultSlot_;
    llvm::BasicBlock* exitBB = ensuresExitBB_;
    // Clear armed state BEFORE evaluating the clauses' expressions, so a
    // nested emitReturn (e.g. inside a pure-callee that itself has clauses)
    // does not redirect back into this epilogue. §22.16 (v0.250, #3038):
    // `ensuresResultSlot_` MUST stay set through the clause-evaluation loop
    // — the IdentifierExpr path lowerExpr→resultSlot load consults the
    // field, and clearing it here would make every `result` read in an
    // `ensures` clause silently return null (SIGSEGV on the load). The
    // slot is cleared AFTER the clauses run, just before the final emitReturn
    // (whose own re-store guard `if (ensuresResultSlot_ && v)` would
    // otherwise re-store the result we are about to read back out).
    ensuresFn_ = nullptr;
    ensuresExitBB_ = nullptr;
    ensuresClauses_ = nullptr;
    ensuresReturnTypeNode_ = nullptr;
    ensuresTypeName_.clear();
    ensuresMemberName_.clear();
    const sema::TypeSymbol* invClass = ensuresInvariantClass_;
    ensuresInvariantClass_ = nullptr;

    builder_.SetInsertPoint(exitBB);
    // The body's disposals have run (#9609 below). A captured parameter whose
    // cell they freed has its value in its own slot again (keepForEnsures in
    // emitDisposals), one whose cell still lives has it there: the clauses read
    // the slot.
    for (auto& [parameter, slot] : paramSlots_) {
        auto own = cellVarSyncSlot_.find(slot);
        if (own == cellVarSyncSlot_.end() || !own->second) continue;
        llvm::Value* value =
            builder_.CreateLoad(own->second->getAllocatedType(),
                                cellHolderAddress(slot, own->second));
        for (const EnsuresCellRelease& entry : ensuresCellReleases_)
            if (entry.fn == fn && entry.stringSlots &&
                entry.holder == own->second) {
                // The slot gives its elements back below: it holds its own.
                retainStringSlots(value);
                releaseStringSlotsAt(own->second, entry.stringSlots);
            }
        builder_.CreateStore(value, own->second);
        slot = own->second;
    }
    // A clause that fails ends the frame too.
    auto releaseCells = [&] {
        for (const EnsuresCellRelease& entry : ensuresCellReleases_) {
            if (entry.fn != fn) continue;
            if (entry.stringSlots) {
                releaseStringSlotsAt(entry.holder, entry.stringSlots);
                continue;
            }
            llvm::Value* cell =
                loadCaptureCellHolder(entry.holder, "cell.rc.ptr");
            builder_.CreateCall(cellDropFn(runtime_, entry.how, llvm_), {cell});
            builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                 entry.holder);
        }
    };
    for (const auto& c : *clauses) {
        if (c.kind != ast::ContractClause::Kind::Ensures) continue;
        if (!c.expr) continue;
        // §22.16 typing: each ensures expr is bool; the result temp holds the
        // return value for `result` (Slice 4c). For Slice 4b the expressions
        // reference parameters/this/statics only.
        llvm::Value* condV = lowerExpr(*c.expr);
        if (!condV) continue;  // lowering failure already diagnosed upstream
        llvm::Value* failed = builder_.CreateNot(condV, "ens.fail");
        auto* throwBB =
            llvm::BasicBlock::Create(llvm_, "ens.throw", fn);
        auto* contBB =
            llvm::BasicBlock::Create(llvm_, "ens.cont", fn);
        builder_.CreateCondBr(failed, throwBB, contBB);
        builder_.SetInsertPoint(throwBB);
        std::string msg = std::string("ensures postcondition of ") +
                          typeName + "." + memberName + " failed";
        llvm::Value* msgStr = lowerStringLiteral("\"" + msg + "\"", false);
        releaseCells();
        emitThrowContractViolation(msgStr);
        builder_.SetInsertPoint(contBB);
    }
    // §22.16 (v0.240, #2941): public method exit — evaluate the class
    // invariant AFTER ensures clauses and BEFORE the original ret. The
    // §22.16 ordering is "ensures clauses, then the invariant", which is
    // exactly this position: every borrow the frame holds is still live
    // (scope-end disposals haven't run yet), the return value is bound, and
    // out-params are settled. Skipped for non-public, static, or non-class
    // members (invClass is null in those cases — populated only by
    // armEnsuresEpilogue when the visibility gate fires).
    if (invClass) {
        emitInvariantCheck(currentThis_, invClass);
    }
    // fix #9609 (§22.16 / §27.5 / §28.9, v0.360): drop the DECLARING FRAME's
    // counted reference to each capture cell whose reclaim belongs AFTER the
    // clause evaluation.
    //
    // §22.16 evaluates an `ensures` clause at the member's NORMAL RETURN
    // EDGE, and the clause may READ the method's parameters. In THIS compiler
    // that edge runs the frame's scope-end disposals FIRST — the return site
    // emits `emitAllDisposals()` before it branches into this epilogue
    // (MEASURED with `BEZEL_DUMP_IR=1`) — so a frame's release placed in the
    // body's root scope would run BEFORE that read, and the release NULLS the
    // holder (as `emitDisposals`'s cell-release arm does), so the clause's
    // read would find a null holder. So the frame's release goes HERE — after
    // the clauses (and after the class invariant), immediately before the
    // frame's `ret`.
    //
    // The counted protocol is order-free by construction: the frame holds ONE
    // counted reference and every env holds one, and the LAST holder out
    // frees the cell (§27.5 / §28.9). Dropping the frame's reference here
    // leaves the env's reference standing, so the cell stays alive for the
    // closure that outlives the frame, and the clause's read above is safe.
    //
    // The release NULLs the holder afterwards, exactly as `emitDisposals`'s
    // `cellRelease` arm does, so a re-entered scope cannot release twice
    // (`bz_cell_release(null)` is a no-op anyway).
    releaseCells();
    // Only THIS frame's entries are consumed; a nested frame's entries (a
    // generic body lowered on demand inside this one) keep their own epilogue.
    ensuresCellReleases_.erase(
        std::remove_if(ensuresCellReleases_.begin(),
                       ensuresCellReleases_.end(),
                       [fn](const EnsuresCellRelease& e) {
                           return e.fn == fn;
                       }),
        ensuresCellReleases_.end());
    // §22.16 (v0.250, #3038): the clauses have all run; clear
    // ensuresResultSlot_ now so the `emitReturn` immediately below
    // does not re-store the result we are about to read back out. Its
    // own `if (ensuresResultSlot_ && v)` guard would otherwise re-store
    // the local `resultSlot` value (which IS the same alloca — the
    // re-store is a no-op but the redirect-into-epilogue would loop).
    ensuresResultSlot_ = nullptr;
    // Reload the result temp (if any) and emit the original return. We
    // temporarily swap `currentReturnTypeNode_` so emitReturn's box/coerce
    // matches what the original return sites would have done.
    const ast::Type* savedRetNode = currentReturnTypeNode_;
    if (retTypeNode) currentReturnTypeNode_ = retTypeNode;
    llvm::Value* rv = resultSlot
        ? builder_.CreateLoad(fn->getReturnType(), resultSlot, "ens.result")
        : nullptr;
    emitReturn(fn, rv);  // inert: ensuresFn_ is null so no redirect
    currentReturnTypeNode_ = savedRetNode;
}


// fix #4597 (§22.16, v0.306): the ONE walk of §22.16's "conjunction of every
// invariant member of C and of every base class". Extracted verbatim from
// `emitInvariantCheck` so the face gate (`hasClassInvariant`) asks the same
// question the emitter answers -- a second, independently written "does this
// class have an invariant?" predicate could mint a face for a class the
// emitter instruments nothing on, or (worse) skip one it does.
//
// NOTE: the `std::reverse` below reverses the WHOLE vector, so clauses are
// base-first between classes but REVERSED within each class -- issue #4598,
// pre-existing and deliberately NOT changed here (this commit moves the line,
// it does not touch its behaviour).
void Emitter::collectInvariantChain(
    const sema::TypeSymbol* classType,
    std::vector<std::pair<const sema::TypeSymbol*, const ast::Expr*>>& out)
    const {
    if (!classType) return;
    // Find source-defined invariants across the base chain. A class with no
    // invariants at any level is a no-op (the common case).
    //
    // fix #4598 (§22.16, v0.306): collected PER CLASS (`groups`, one vector
    // per level, most-derived level pushed first) rather than into one flat
    // vector. §22.16: "the class invariant of C is the conjunction of every
    // invariant member of C and of every base class, evaluated base-first,
    // declaration order within each class" — two independent axes. The prior
    // code pushed every class's members (in declaration order) onto ONE flat
    // vector while walking most-derived-to-base, then ran a SINGLE
    // `std::reverse` over the whole thing to fix the base-first axis. For a
    // concatenation of per-class blocks built most-derived-first,
    // `reverse(blockD ++ blockB) == reverse(blockB) ++ reverse(blockD)`:
    // reversing the whole vector does flip the BLOCK order to base-first
    // (correct), but it ALSO reverses each block's own contents — so a class
    // with two invariants had them evaluated in the WRONG order within that
    // class. Reversing only the GROUP order below (never a group's own
    // contents) gets both axes right: base-first across classes, declaration
    // order within each class.
    struct Inv { const sema::TypeSymbol* cls; const ast::Expr* expr; };
    std::vector<std::vector<Inv>> groups;
    for (const sema::TypeSymbol* c = classType; c; c = symbol_queries::baseClassOf(c)) {
        std::vector<Inv> group;
        const auto* td = dynamic_cast<const ast::TypeDecl*>(c->decl);
        if (td) {
            for (const auto& m : td->members) {
                if (auto* inv =
                        dynamic_cast<const ast::InvariantDecl*>(m.get())) {
                    if (inv->expr) {
                        group.push_back({c, inv->expr.get()});
                    }
                }
            }
            groups.push_back(std::move(group));
            continue;
        }
        // fix #4592 (§22.16 / §2.8.2, v0.306): an IMPORTED class in the chain
        // has no `ast::TypeDecl` (`TypeSymbol::decl` is never assigned for an
        // import), and this arm used to `continue` — so every invariant
        // declared on an imported base was dropped from the conjunction
        // outright. Not "checked elsewhere": the construction-exit check is
        // emitted at the `new` SITE (§22.16 makes it the most-derived
        // constructor's completion, wired at `new`, not in the ctor body), and
        // the site is in THIS module, so nothing in the exporter stood in for
        // it. MEASURED across a real `--import` boundary with
        // `--checked-contracts` on both halves, a base carrying
        // `invariant(v > 0);` constructed at `v = -1`: pre-fix the program ran
        // to completion (exit 42), post-fix it raised
        // ContractViolationException (exit 99); the same program in ONE module
        // raised on both, so the boundary was the whole difference.
        //
        // `importedInvariantExprs` is the loader's re-parse of the exporter's
        // verbatim clause text (`ModuleLoader::parseAndAttachInvariants`),
        // with every name already remapped onto this compilation's imported
        // member symbols — so `lowerExpr` below GEPs through the same storage
        // the exporter compiled. `invariantContracts` is NOT usable here: its
        // §2.8.2 `canonicalText` is an identity artifact (`M.C.v > 0`), not an
        // expression. Empty — a pre-#4592 artifact, or a clause that did not
        // reconstruct — leaves exactly the pre-fix behaviour for that class.
        //
        // Only the class's OWN clauses live in the vector, so the walk keeps
        // going into an imported BASE of an imported class and §22.16's
        // base-first conjunction composes across any mix of local and
        // imported links.
        for (const ast::Expr* e : c->importedInvariantExprs)
            if (e) group.push_back({c, e});
        groups.push_back(std::move(group));
    }
    // fix #4598 (§22.16, v0.306): `groups` was built most-derived-first, and
    // each group's OWN contents are already in declaration order and are never
    // reversed. §22.16 states two INDEPENDENT axes -- "evaluated base-first,
    // declaration order within each class". The prior code pushed every class's
    // members onto ONE flat vector while walking most-derived-to-base and then
    // ran a SINGLE std::reverse over the whole thing: for a concatenation of
    // per-class blocks, reverse(blockD ++ blockB) == reverse(blockB) ++
    // reverse(blockD), so it flipped the BLOCK order to base-first (correct)
    // but ALSO reversed each block's own contents (wrong). Reversing only the
    // GROUP order gets both axes right, then flatten into `out`.
    std::reverse(groups.begin(), groups.end());
    for (auto& g : groups)
        for (auto& iv : g) out.push_back({iv.cls, iv.expr});
}


// fix #4597 (§22.16, v0.306): does `classType` carry a non-empty class
// invariant? Exactly the question `emitInvariantCheck`'s `if (chain.empty())
// return;` asks, so a class with no clause anywhere in its chain mints no
// unchecked face and the whole two-face machinery stays inert for it.
//
// fix #4645 (§22.16, v0.338): the question is asked of the DYNAMIC class.
// §22.16: "Dispatch checks the dynamic class's invariant: an external call
// through a base-typed reference evaluates the full dynamic class invariant —
// base and derived conjunction". A member declared by `classType` therefore
// sits on an instrumented boundary as soon as ANY class that can be the
// receiver's dynamic class carries a clause — `classType`'s own chain, or a
// subclass's (`dynamicInvariantArms`). Answering from the static chain alone
// left a member of an invariant-less base with ONE face, so once its prologue
// evaluates the subclass's clauses a `this`-receiver call from that subclass
// would have nothing unchecked to bind to — §22.16's reentrancy exemption
// lost, and `invariant(Ok());` over an inherited `Ok()` back to #4597's
// unbounded recursion.
bool Emitter::hasClassInvariant(const sema::TypeSymbol* classType) const {
    std::vector<std::pair<const sema::TypeSymbol*, const ast::Expr*>> chain;
    collectInvariantChain(classType, chain);
    if (!chain.empty()) return true;
    return !dynamicInvariantArms(classType).empty();
}


// fix #4645 (§22.16, v0.338): the part of a receiver's DYNAMIC class
// invariant that its STATIC class's conjunction does not contain.
//
// §22.16: "The class invariant of C is the conjunction of every invariant
// member of C and of every base class, evaluated base-first, declaration
// order within each class", and "an external call through a base-typed
// reference evaluates the full dynamic class invariant — base and derived
// conjunction". The instrumentation points live in the member's DECLARING
// class (a method's own prologue/epilogue) or at a call site typed by it (a
// setter store), and both used to evaluate that class's conjunction only: a
// method `D` inherits unchanged from `B` checked `B`'s clauses and skipped
// every clause `D` adds — measured, a `D` whose `invariant(_x >= 0);` is
// false after an inherited `Bump` returned normally through a `B` reference
// AND through a `D` reference.
//
// Returns one ARM per class that (a) strictly derives from `classType`,
// (b) is known to this compilation, and (c) declares clauses of its OWN. The
// caller guards each arm by an is-a test on the receiver and evaluates that
// class's own clauses, so the dynamic class's conjunction is assembled at run
// time out of statically emitted pieces. Arms are ordered by inheritance
// depth: along the one chain a given object matches, that IS §22.16's
// base-first order (arms of sibling branches fail their test and contribute
// nothing).
//
// WHY AN IS-A TEST AND NOT A VTABLE/DESCRIPTOR SLOT. A slot carrying "this
// class's invariant function" moves the artifact ABI, and the §22.16 face
// split exists only under `--checked-contracts`, a per-compilation flag the
// artifact interface does not record (the reasoning #4613 recorded for the
// same choice). The is-a walk reads only the descriptor array every object
// already carries (vtable[0], `emitIsA`), so no layout moves and a
// release-mode and a checked-contracts artifact still link.
//
// GENERIC CLASSES ARE NOT ARMS (#6204). An instance of a generic class
// carries a PER-INSTANTIATION descriptor at vtable[0], not the shared
// `descArray_` entry, so an is-a test against the shared entry never matches
// it — measured, the arm was dead at run time. Worse, its clauses would be
// lowered inside the base member's body with the class's type parameters
// unbound, and a clause using a universal member on `T` (`_v.Equals(_w)`,
// `_v.ToString()`) then failed to compile in checked mode. A class is skipped
// when it, or any class between it and `classType`, is generic; a generic
// `classType` has no arms. Generic classes evaluate no invariant anywhere
// yet (#6204), so this is the pre-fix behaviour for them.
//
// ONLY DYNAMIC CLASSES THIS COMPILATION NAMES (`emitInvariantCheck`'s
// known-class gate). The arms run only when the receiver's exact class is one
// whose descriptor this compilation holds. A subclass compiled into a module
// that IMPORTS this one is unnameable here; the is-a test alone would still
// match it against an arm's class, and the importer cannot reach the
// exporter's private unchecked face for a `this`-receiver call (the #4597
// residual), so that call would run these arms on an instance §22.16 lets be
// broken — measured, a false violation (99 where 42 is required) through a
// clause-less exported base. Gating keeps such a receiver at exactly the
// pre-fix behaviour: the static class's chain only.
//
// RECORDED RESIDUAL (the "unnameable dynamic target" of #4613, filed as
// #6206): for that same importer-declared subclass, external calls to an
// inherited exporter member evaluate the static chain only, so the clauses
// of the subclass and of any exported class between it and `classType` are
// not evaluated at the exporter's instrumentation points.
const std::vector<std::pair<const sema::TypeSymbol*,
                            std::vector<const ast::Expr*>>>&
Emitter::dynamicInvariantArms(const sema::TypeSymbol* classType) const {
    auto cached = dynamicInvariantArms_.find(classType);
    if (cached != dynamicInvariantArms_.end()) return cached->second;
    struct Arm {
        const sema::TypeSymbol* cls;
        unsigned depth;
        std::string key;
        std::vector<const ast::Expr*> own;
    };
    std::vector<Arm> arms;
    if (classType && classType->genericParams.empty()) {
        for (const auto& [ts, desc] : descArray_) {
            if (!ts || !desc || ts == classType ||
                ts->kind != ast::TypeDeclKind::Class ||
                !ts->genericParams.empty())
                continue;
            // Strict subclass test, measuring how far below `classType` it is.
            // A generic class on the path disqualifies the arm (see above).
            unsigned depth = 0;
            bool derives = false;
            bool genericBetween = false;
            for (const sema::TypeSymbol* c = symbol_queries::baseClassOf(ts); c;
                 c = symbol_queries::baseClassOf(c)) {
                ++depth;
                if (c == classType) { derives = true; break; }
                if (!c->genericParams.empty()) genericBetween = true;
            }
            if (!derives || genericBetween) continue;
            // The ONE walk of §22.16's conjunction (`collectInvariantChain`),
            // filtered to the clauses `ts` itself declares: the base classes'
            // clauses belong to the static chain or to a shallower arm.
            std::vector<std::pair<const sema::TypeSymbol*, const ast::Expr*>>
                chain;
            collectInvariantChain(ts, chain);
            Arm arm{ts, depth, desc->getName().str(), {}};
            for (const auto& iv : chain)
                if (iv.first == ts) arm.own.push_back(iv.second);
            if (!arm.own.empty()) arms.push_back(std::move(arm));
        }
    }
    // #3020: `descArray_` is pointer-keyed, so order the arms explicitly —
    // depth first (the base-first axis), then the descriptor's symbol name
    // (unique per class) so sibling branches are emitted deterministically.
    std::sort(arms.begin(), arms.end(), [](const Arm& a, const Arm& b) {
        if (a.depth != b.depth) return a.depth < b.depth;
        return a.key < b.key;
    });
    auto& out = dynamicInvariantArms_[classType];
    for (auto& a : arms) out.emplace_back(a.cls, std::move(a.own));
    return out;
}

// fix #4645 (§22.16, v0.338): the known-class gate's table — a null-terminated
// constant array of the descriptor (`descArray_` entry, i.e. vtable[0]) of
// every non-generic class this compilation names. One table per module, built
// on first use (`descArray_` is complete before any body is lowered), so each
// instrumentation point carries one small scan loop rather than a comparison
// per class. Ordered by descriptor name (#3020: `descArray_` is
// pointer-keyed).
llvm::GlobalVariable* Emitter::knownClassDescTable() {
    if (knownClassDescTable_) return knownClassDescTable_;
    std::vector<llvm::GlobalVariable*> descs;
    for (const auto& [ts, desc] : descArray_)
        if (ts && desc && ts->kind == ast::TypeDeclKind::Class &&
            ts->genericParams.empty())
            descs.push_back(desc);
    std::sort(descs.begin(), descs.end(),
              [](const llvm::GlobalVariable* a, const llvm::GlobalVariable* b) {
                  return a->getName() < b->getName();
              });
    std::vector<llvm::Constant*> elems(descs.begin(), descs.end());
    elems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
    auto* arrTy = llvm::ArrayType::get(ptrTy(), elems.size());
    knownClassDescTable_ = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::PrivateLinkage,
        llvm::ConstantArray::get(arrTy, elems), "inv.known.classes");
    return knownClassDescTable_;
}


// fix #4597 (§22.16, v0.306): mint (or return) the UNCHECKED FACE of `ms`.
//
// §22.16: "Every instrumented public member compiles to a checked face (entry
// checks -> unchecked face -> exit checks) and an unchecked face (the body);
// call sites with syntactic receiver `this` bind to the unchecked face —
// statically decidable". Returns null when `ms` is not an instrumented public
// member, in which case its single face already IS the unchecked one and the
// `this`-receiver call site binds to it unchanged.
//
// WHY A CLONE AND NOT A WRAPPER. The alternative shape — keep the body as the
// unchecked face and wrap it in a thin checked face — would have to MOVE the
// public symbol: `bz$C$M` is what the vtable slot holds, what another module's
// call site links against, and what `methodFns_` hands to every existing call
// path. Renaming it makes the unchecked face the default for virtual dispatch
// and for every importer — the exact inverse of the spec, and a silent loss of
// checking rather than a crash. Cloning leaves all of that untouched: the
// checked face keeps the name, the linkage and the slot, and the new face is
// PrivateLinkage, reachable only from this module's `this`-receiver sites.
//
// The clone is also confined: it exists only under `--checked-contracts`, only
// for a public instance method of a class whose invariant conjunction is
// non-empty, and only when some `this`-receiver call site actually asks for
// it. A program with no `invariant` member mints none.
llvm::Function* Emitter::uncheckedFaceFor(sema::MethodSymbol* ms) {
    // §22.16 / #4386: in unchecked (release) mode nothing is instrumented, so
    // the single face is already the unchecked one.
    if (!checkedContracts_ || !ms) return nullptr;
    // The instrumentation gate, stated exactly as `emitMethodBody` states it
    // (§22.16 "Entry and normal exit of every `public` instance method";
    // static members, destructors and `Dispose` are on the never-instrumented
    // list).
    if (symbol_queries::isStaticMethod(ms) || ms->visibility != ast::Visibility::Public ||
        !ms->parent || ms->parent->kind != ast::TypeDeclKind::Class ||
        ms->name == std::string_view("Dispose"))
        return nullptr;
    if (!hasClassInvariant(ms->parent)) return nullptr;
    // An IMPORTED method's body lives in the exporter; there is nothing here
    // to clone, and emitting one would multiply-define the symbol. Recorded
    // residual: a `this`-receiver call to an imported instrumented method
    // keeps its pre-fix (checked-face) binding.
    if (ctx_.isImported(ms)) return nullptr;
    // §30.1 / §29.3: an `async` or iterator method never reaches
    // `emitMethodBody` — `emitFunctionBody` routes it to its own state-machine
    // emitter, which emits no invariant check at all. There is nothing to
    // suppress, and a second state machine is not something to mint.
    if (isAsyncMethod(ms) || returnsAsyncIteratorType(ms)) return nullptr;
    CallableInfo ci;
    if (!callableInfo(ms, ci)) return nullptr;
    if (ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts &&
        containsYield(*ci.stmts))
        return nullptr;

    if (auto it = uncheckedFaceFns_.find(ms); it != uncheckedFaceFns_.end())
        return it->second;
    auto fnIt = methodFns_.find(ms);
    if (fnIt == methodFns_.end() || !fnIt->second) return nullptr;
    llvm::Function* checked = fnIt->second;

    auto* face = llvm::Function::Create(
        checked->getFunctionType(), llvm::Function::PrivateLinkage,
        checked->getName() + "$uncheckedface", module_.get());
    // Carry the checked face's parameter/return ABI decorations (`sret`,
    // `byval`, zeroext/signext …) verbatim: the two faces are the same
    // callable and a call site forwards the same argument values to either.
    face->setAttributes(checked->getAttributes());
    face->setCallingConv(checked->getCallingConv());
    uncheckedFaceFns_[ms] = face;
    pendingUncheckedFaces_.push_back({ms, face});
    return face;
}

// fix #4613 (§22.16, v0.306): the VIRTUAL half of #4597's unchecked-face
// binding.
//
// §22.16: "call sites with syntactic receiver `this` bind to the unchecked
// face — statically decidable, **including for virtual dispatch (a
// `this`-receiver dispatching call reaches the dynamic target's unchecked
// face)**."
//
// #4597 implemented only the statically-bound arm of that sentence. A
// `this`-receiver call to a `virtual` member loads a function pointer out of
// the object's vtable slot, which holds the CHECKED face and has no unchecked
// sibling — so `invariant(Ok());` over a `public virtual pure method Ok()`
// still re-entered the checked face from inside its own prologue's invariant
// evaluation and recursed to a stack overflow. Measured on this HEAD before
// this fix: exit 139 (SIGSEGV) where §22.16 requires 99, and 88 (a faulted
// invariant) where §22.16's "an algorithm may pass through broken
// intermediate states" requires 3.
//
// WHAT THIS DOES. The dynamic target of a virtual call is exactly "which
// function did the slot hold", so the binding is decided on that value: the
// loaded slot pointer is compared against each candidate implementation's
// CHECKED function and, on a match, replaced by that implementation's
// unchecked face. The candidates are every implementation of this vtable slot
// declared by a class in this compilation — `ms` itself plus every override —
// so the select chain reproduces §22.16's "the dynamic target's unchecked
// face" for every dynamic target the compilation can name. A dynamic target
// it cannot name (an override compiled into a module that imports this one)
// falls through to the loaded pointer unchanged, i.e. to exactly today's
// behaviour.
//
// WHY NOT A PARALLEL UNCHECKED VTABLE SLOT (the issue's candidate 1). It is
// the direct reading of the spec sentence and it reaches the unnameable
// targets too — but it MOVES THE ARTIFACT ABI: every class's vtable grows,
// `kVirtualMethodsBase` shifts, and a `.o` compiled before the change linked
// against one compiled after it would dispatch through the wrong slot with no
// diagnostic. Worse, the face split exists ONLY under `--checked-contracts`,
// which is a per-compilation flag: a release-mode library and a
// checked-contracts consumer are a supported combination today (nothing
// records the mode in the artifact interface), and a mode-dependent vtable
// layout would silently miscompile it. Keeping the vtable shape untouched
// makes both mixes a non-question: old and new artifacts, and either mode on
// either side, keep the layout they have.
//
// WHY NOT MOVING THE CHECK TO THE EXTERNAL CALL SITE (candidate 2). It buys
// more — it would also fix §22.16's "an external call through a base-typed
// reference evaluates the full dynamic class invariant", which today
// evaluates the STATIC class's conjunction — but it needs the dynamic class's
// invariant function reachable from the object, which is the same ABI move by
// another route, and it has to instrument every external call site (ordinary
// calls, property and indexer accesses, interface dispatch) rather than one.
// That deviation is left recorded in #4613 rather than bundled here.
//
// Returns null — leaving the call site untouched — for everything §22.16 does
// not instrument, so the overwhelmingly common virtual call is unaffected and
// no chain is emitted in release mode at all.
llvm::Value* Emitter::uncheckedFacePtrForThisVirtualCall(
    sema::MethodSymbol* ms, llvm::Value* checkedFnPtr) {
    if (!checkedContracts_ || !ms || !checkedFnPtr) return nullptr;
    if (symbol_queries::isStaticMethod(ms) || !ms->parent ||
        ms->parent->kind != ast::TypeDeclKind::Class)
        return nullptr;
    // The same gate `uncheckedFaceFor` applies, asked once up front so a
    // class with no invariant anywhere in its chain emits nothing.
    if (!hasClassInvariant(ms->parent)) return nullptr;
    auto slotIt = vtableSlot_.find(ms);
    if (slotIt == vtableSlot_.end() || slotIt->second < kVirtualMethodsBase)
        return nullptr;
    const unsigned idx = slotIt->second - kVirtualMethodsBase;

    // Candidate dynamic targets: the implementation each class in this
    // compilation installs at THIS vtable slot. The subclass test is load-
    // bearing — slot indices are per-hierarchy, so an unrelated class can
    // hold an entirely different method at the same index, and matching on
    // the index alone would bind a call to a stranger's body.
    std::vector<std::pair<llvm::Function*, llvm::Function*>> cands;
    for (const auto& [ts, slots] : vtableMethods_) {
        if (!ts || idx >= slots.size()) continue;
        bool derives = false;
        for (const sema::TypeSymbol* c = ts; c; c = symbol_queries::baseClassOf(c))
            if (c == ms->parent) { derives = true; break; }
        if (!derives) continue;
        sema::MethodSymbol* impl = slots[idx].method;
        if (!impl) continue;
        auto fnIt = methodFns_.find(impl);
        if (fnIt == methodFns_.end() || !fnIt->second) continue;
        // `uncheckedFaceFor` is null for an imported implementation (no local
        // body to clone) and for everything outside the instrumentation set —
        // in both cases the checked pointer already IS the unchecked face, or
        // is the only one there is, and the candidate simply drops out.
        llvm::Function* face = uncheckedFaceFor(impl);
        if (!face || face == fnIt->second) continue;
        // The face must be call-compatible with the slot: the call
        // instruction below keeps the slot's `fnTy`, and `uncheckedFaceFor`
        // clones the checked face's type verbatim, so this only ever declines
        // a widened/thunked slot.
        if (face->getFunctionType() != fnIt->second->getFunctionType())
            continue;
        cands.emplace_back(fnIt->second, face);
    }
    if (cands.empty()) return nullptr;
    // #3020: a pointer-keyed map has no stable iteration order, and the
    // emitted select chain would otherwise vary with bucket layout. Key on
    // the checked face's name, which is unique per implementation.
    std::sort(cands.begin(), cands.end(),
              [](const auto& a, const auto& b) {
                  return a.first->getName() < b.first->getName();
              });
    llvm::Value* sel = checkedFnPtr;
    for (const auto& [checked, face] : cands) {
        llvm::Value* hit = builder_.CreateICmpEQ(
            checkedFnPtr, checked, "ufc.is");
        sel = builder_.CreateSelect(hit, face, sel, "ufc.sel");
    }
    return sel;
}



// fix #4597 (§22.16, v0.306): lower every unchecked-face body minted during
// the ordinary emission loops. Drained AFTER them (and before
// `finalizeVtableTable`, which needs every body lowered), and re-drained until
// the worklist stays empty because one face's body can mint another's — the
// transitive shape `invariant(Ok());` / `Ok()` calls `Helper()` is precisely
// the one a call-site-local fix does not terminate.
void Emitter::emitPendingUncheckedFaces() {
    const bool savedFace = emittingUncheckedFace_;
    emittingUncheckedFace_ = true;
    while (!pendingUncheckedFaces_.empty()) {
        // #3020: emit in a deterministic order, keyed on the LLVM function
        // name, so the rodata/global order (and therefore the build-id) does
        // not vary with a pointer-keyed map's bucket layout.
        std::vector<std::pair<sema::MethodSymbol*, llvm::Function*>> batch;
        batch.swap(pendingUncheckedFaces_);
        std::sort(batch.begin(), batch.end(),
                  [](const auto& a, const auto& b) {
                      return a.second->getName() < b.second->getName();
                  });
        for (auto& [ms, face] : batch) emitFunctionBody(ms, face);
    }
    emittingUncheckedFace_ = savedFace;
}


// §22.16 (v0.240, #2941): emit runtime checks for the class invariant of
// `classType`. Walks the class hierarchy BASE-FIRST (§22.16 "evaluated
// base-first, declaration order within each class"): for each class in the
// chain (root base → most-derived), evaluate every `invariant(E);` member's
// expression in declaration order. A false predicate throws
// ContractViolationException with a message naming the class and member
// text; otherwise the next predicate runs. The check fires on every public
// instance method entry/exit, every public setter entry/exit, and at
// construction exit (the latter is wired at `new` sites, not ctor bodies,
// per the spec's "most-derived" requirement — a base ctor completing as
// part of a derived construction is NOT an instrumentation point).
//
// Predicate lowering caveat. The predicate's expression is a normal Bezel
// expression that reads `this`'s fields (and may call `pure` public methods
// of the same instance — §22.16 "Invariant evaluation is a boundary-time
// read of instance state"). We rebind `currentThis_` to `thisVal` so the
// predicate's field reads GEP through the right base.
//
// fix #4597 (§22.16, v0.306): this comment used to claim that
// `insideInvariantCheck_` is what lets "a clause call a `pure` public method
// of the same instance without recursion" — "that's exactly what this flag
// models". It modelled no such thing. The flag is held while the predicate is
// LOWERED; the emitted call still entered the callee's one face, whose
// prologue re-evaluated the invariant. Measured on origin/main @ cafdfc52:
// unbounded self-recursion, SIGSEGV. What actually closes the cycle is the
// §22.16 face split (`uncheckedFaceFor`), which binds the clause's
// `this`-receiver call to the callee's unchecked face. The flag is KEPT — it
// still stops a check nested inside the predicate's own lowering (a `new` in
// a clause reaching a construction-exit check) — but it is no longer the
// answer to "without recursion".
void Emitter::emitInvariantCheck(llvm::Value* thisVal,
                                 const sema::TypeSymbol* classType,
                                 bool disposeAndFreeOnThrow) {
    // §22.16 / issue #4386: in unchecked (release) mode — the default —
    // invariant checks are NOT emitted at any of the construction-exit /
    // public-method-entry / public-method-exit points. Clauses are pure, so
    // non-evaluation is unobservable for any program whose checked clauses
    // never fault. `requires` is always-on regardless of this bit.
    if (!checkedContracts_) return;
    if (!classType || insideInvariantCheck_) return;
    // §22.16 conjunction, base-first (see `collectInvariantChain`).
    std::vector<std::pair<const sema::TypeSymbol*, const ast::Expr*>> chain;
    collectInvariantChain(classType, chain);
    // fix #4645 (§22.16, v0.338): "Dispatch checks the dynamic class's
    // invariant: an external call through a base-typed reference evaluates
    // the full dynamic class invariant — base and derived conjunction".
    // `classType` is the STATIC class of this instrumentation point (the
    // member's declaring class); the clauses a subclass adds are evaluated
    // behind an is-a test on the receiver, AFTER the static chain, which keeps
    // "evaluated base-first" (see `dynamicInvariantArms`).
    //
    // Construction exit is the one point where the two classes coincide:
    // §22.16 "the normal completion of the most-derived constructor" is wired
    // at the `new` site, whose class IS the dynamic class, so it has no arms.
    // `disposeAndFreeOnThrow` is that mode's flag (see the declaration).
    static const std::vector<std::pair<const sema::TypeSymbol*,
                                       std::vector<const ast::Expr*>>>
        kNoArms;
    const auto& arms =
        disposeAndFreeOnThrow ? kNoArms : dynamicInvariantArms(classType);
    if (chain.empty() && arms.empty()) return;

    // Push the interior-code gate.
    const bool savedInside = insideInvariantCheck_;
    insideInvariantCheck_ = true;

    // Rebind this so predicate field reads resolve through the supplied
    // pointer. Restore on the way out so the surrounding function's `this`
    // is unchanged.
    llvm::Value* savedThis = currentThis_;
    currentThis_ = thisVal;
    // The predicate's name lookup (sema) may have populated paramSlots_ /
    // locals_ for the function we are LOWERING IN — the invariant's free
    // names (`this`, fields, statics, parameters) are looked up via
    // currentThis_ + scope. We save and rely on the predicate lowering
    // path; nothing else here mutates the per-function scope.

    auto emitClause = [&](const sema::TypeSymbol* declaring,
                          const ast::Expr* clause) {
        llvm::Value* condV = lowerExpr(*clause);
        if (!condV) return;  // purity/type-error already diagnosed upstream
        llvm::Value* failed = builder_.CreateNot(condV, "inv.fail");
        auto* throwBB =
            llvm::BasicBlock::Create(llvm_, "inv.throw", currentFn_);
        auto* contBB =
            llvm::BasicBlock::Create(llvm_, "inv.cont", currentFn_);
        builder_.CreateCondBr(failed, throwBB, contBB);
        builder_.SetInsertPoint(throwBB);
        if (disposeAndFreeOnThrow) {
            // §22.16 (v0.240, #2941, review follow-up): "the partially-
            // constructed instance unwinds under §22.9's ordinary
            // machinery." §22.9's ordinary throw-edge cleanup is
            // Dispose + free (see emitConstructorBody's cleanupBB at
            // `specializedDisposerCoreFor`
            // runs the destructor body + every owned field + base
            // chain, then `free(obj)`). At construction-exit `thisVal`
            // IS the heap allocation the new site owns; without this
            // a violated invariant at construction would propagate
            // ContractViolationException with the block + every owned
            // field still live — a heap leak ASan flags immediately.
            // Method-entry / method-exit do NOT pass this flag: there
            // `thisVal` is a borrow on the caller's owning slot, and
            // the caller's scope-end disposal already covers it.
            builder_.CreateCall(
                specializedDisposerCoreFor(classType), {thisVal});
            builder_.CreateCall(freeFn(), {thisVal});
        }
        std::string msg = std::string("invariant of ") +
                          std::string(declaring->name) + " failed";
        llvm::Value* msgStr = lowerStringLiteral("\"" + msg + "\"", false);
        emitThrowContractViolation(msgStr);
        builder_.SetInsertPoint(contBB);
    };

    for (const auto& iv : chain) emitClause(iv.first, iv.second);

    // fix #4645: the derived half of the dynamic conjunction, behind the
    // known-class gate (see `dynamicInvariantArms`): only a receiver whose
    // exact class this compilation names reaches the arms.
    llvm::BasicBlock* dynSkipBB = nullptr;
    if (!arms.empty()) {
        llvm::GlobalVariable* known = knownClassDescTable();
        auto* gateBB = llvm::BasicBlock::Create(llvm_, "inv.known", currentFn_);
        auto* loopBB =
            llvm::BasicBlock::Create(llvm_, "inv.known.loop", currentFn_);
        auto* cmpBB =
            llvm::BasicBlock::Create(llvm_, "inv.known.cmp", currentFn_);
        auto* nextBB =
            llvm::BasicBlock::Create(llvm_, "inv.known.next", currentFn_);
        auto* armsBB = llvm::BasicBlock::Create(llvm_, "inv.arms", currentFn_);
        dynSkipBB = llvm::BasicBlock::Create(llvm_, "inv.arms.end", currentFn_);
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(thisVal,
                                  llvm::ConstantPointerNull::get(ptrTy())),
            dynSkipBB, gateBB);
        builder_.SetInsertPoint(gateBB);
        llvm::Value* vptr = builder_.CreateLoad(ptrTy(), thisVal);
        llvm::Value* desc = builder_.CreateLoad(ptrTy(), vptr);  // vtable[0]
        builder_.CreateBr(loopBB);
        builder_.SetInsertPoint(loopBB);
        auto* idx = builder_.CreatePHI(i32(), 2);
        idx->addIncoming(builder_.getInt32(0), gateBB);
        llvm::Value* elem = builder_.CreateLoad(
            ptrTy(), builder_.CreateGEP(ptrTy(), known, {idx}));
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(elem,
                                  llvm::ConstantPointerNull::get(ptrTy())),
            dynSkipBB, cmpBB);
        builder_.SetInsertPoint(cmpBB);
        builder_.CreateCondBr(builder_.CreateICmpEQ(elem, desc), armsBB,
                              nextBB);
        builder_.SetInsertPoint(nextBB);
        idx->addIncoming(builder_.CreateAdd(idx, builder_.getInt32(1)), nextBB);
        builder_.CreateBr(loopBB);
        builder_.SetInsertPoint(armsBB);
    }
    for (const auto& [armCls, own] : arms) {
        auto descIt = descArray_.find(armCls);
        if (descIt == descArray_.end() || !descIt->second) continue;
        llvm::Value* isArm = emitIsA(thisVal, descIt->second);
        auto* armBB = llvm::BasicBlock::Create(llvm_, "inv.dyn", currentFn_);
        auto* joinBB =
            llvm::BasicBlock::Create(llvm_, "inv.dyn.end", currentFn_);
        builder_.CreateCondBr(isArm, armBB, joinBB);
        builder_.SetInsertPoint(armBB);
        for (const ast::Expr* clause : own) emitClause(armCls, clause);
        builder_.CreateBr(joinBB);
        builder_.SetInsertPoint(joinBB);
    }
    if (dynSkipBB) {
        builder_.CreateBr(dynSkipBB);
        builder_.SetInsertPoint(dynSkipBB);
    }

    currentThis_ = savedThis;
    insideInvariantCheck_ = savedInside;
}


void Emitter::emitThrowValue(llvm::Value* excVal, const ast::Expr* excAst) {
    if (excVal) {
        // #397 / §31.1: a `throw <newExpr>` leaving a catch arm. Relax the
        // former #387 conservative guard now that #430's compile-time
        // diagnostic rejects every aliasing-escape path (throw/return a new
        // object whose constructor stores the catch borrow into a non-owned
        // field that outlives the arm). After #430, the only remaining case
        // where the thrown expression references the catch binding with the
        // ACTUAL EXCEPTION OBJECT (not a value copy) is a direct re-throw
        // `throw ex;` — where the same exception continues in flight and must
        // NOT be freed. All other references (member-access value projections,
        // type tests, etc.) evaluate to a copy before lowerExpr returns, so
        // freeing the caught object after excVal is already computed is safe.
        //
        // Direct-re-throw detection: the AST is a bare IdentifierExpr whose
        // name is the catch-binding name. Bare `throw;` is handled by the
        // else-branch below (excVal is null). The excVal != currentCaughtExc_
        // guard remains for defence-in-depth (the LLVM Values are always
        // distinct even for a re-throw, but belt-and-suspenders).
        bool isDirectRethrow = false;
        if (excAst && !currentCaughtName_.empty()) {
            const auto* id = dynamic_cast<const ast::IdentifierExpr*>(excAst);
            isDirectRethrow = id && id->name == currentCaughtName_;
        }
        // §28.3 / §31.1 (issue #4000, v0.294): the named exception operand
        // transfers ownership to the exception machinery. A `throw exc;`
        // therefore owns `exc` even when the throw is nested in one if/else
        // arm, but the normal method-exit auto-dispose is still reachable from
        // the other arm. Clear the source local/parameter slot after lowering
        // the operand so the two ownership domains cannot both free the same
        // object. Direct catch re-throws are deliberately excluded: the caught
        // exception is still the live in-flight object and must not be nulled
        // from the catch binding's slot.
        if (!isDirectRethrow && excAst) {
            if (auto* slot = localSlot(*excAst)) {
                llvm::Type* elemTy = nullptr;
                if (llvm::Value* storage = boxedStorage(slot, elemTy);
                    storage && elemTy) {
                    if (auto* ptrTy = llvm::dyn_cast<llvm::PointerType>(elemTy)) {
                        builder_.CreateStore(
                            llvm::ConstantPointerNull::get(ptrTy), storage);
                    }
                }
            }
        }
        // fix #7940 (§31.2 / §31.1, v0.357): a `throw <new>` that leaves a
        // catch arm supersedes the arm's caught exception. That used to be
        // decided HERE (#397 / #866: dispose it when this throw's unwind target
        // is the arm's own), which disposed a task-owned instance its bound
        // task still owned, and missed every throw that reaches the arm's
        // boundary through another block. The arm's leave block
        // (emitExcLeaveBlock) now ends the caught instance's handling on every
        // edge that actually leaves the arm; a throw caught by an inner `try`
        // inside the arm never reaches it.
        builder_.CreateStore(excVal, emitExcSlot());
    } else if (currentCaughtExc_) {
        // Bare `throw` re-raises the arm's caught exception (the global
        // was cleared when the arm was entered).
        //
        // fix #7954 (§30.9 / §31.2, v0.357): a re-raise is one more raise of
        // the instance, so it takes one more hold (bz_exc_reraise). The arm's
        // own hold is released when this edge leaves the arm
        // (emitExcLeaveBlock) — or the new one is, by a nested arm that
        // catches the rethrow inside this one — so the instance stays held
        // for as long as either handling reads it, and its owner, if a scope
        // this unwind crosses disposes it, still defers.
        builder_.CreateCall(
            runtime_.declare("bz_exc_reraise", llvm::Type::getVoidTy(llvm_),
                             {ptrTy()}),
            {currentCaughtExc_});
        builder_.CreateStore(currentCaughtExc_, emitExcSlot());
    }
    emitUnwindDisposals();  // CG21: dispose unwound using-vars
    builder_.CreateBr(unwindBB());
}


void Emitter::emitGuardThrow(llvm::Value* cond, const char* name) {
    auto* errBB = llvm::BasicBlock::Create(llvm_, "chk.err", currentFn_);
    auto* cont = llvm::BasicBlock::Create(llvm_, "chk.cont", currentFn_);
    builder_.CreateCondBr(cond, errBB, cont);
    builder_.SetInsertPoint(errBB);
    emitThrowBuiltin(name);
    builder_.SetInsertPoint(cont);
}


// §6.5 / §31.4 (v0.242, #3045) — see the declaration for the rule this
// implements and why it replaced the count mask.
llvm::Value* Emitter::emitShiftCountInDomain(llvm::Value* l,
                                             llvm::Value* count,
                                             bool countUnsigned) {
    if (!l || !count) return count;
    if (!l->getType()->isIntegerTy() || !count->getType()->isIntegerTy())
        return count;
    const unsigned bits = l->getType()->getIntegerBitWidth();
    llvm::Type* i64t = llvm::Type::getInt64Ty(llvm_);
    // A count LLVM already knows is in `0..bits-1` needs no guard — emit the
    // shift alone. Bit-flag code (`1 << 3`, `v >> 8`) is overwhelmingly this
    // case, and the branch pair would be dead in every one of them. Only a
    // provably IN-domain constant is skipped: an out-of-domain constant still
    // gets the guard (which then throws unconditionally) rather than being
    // silently reinterpreted — sema rejects those first (§17.14), so this is a
    // belt-and-braces path, not the rule.
    if (auto* ci = llvm::dyn_cast<llvm::ConstantInt>(count)) {
        const llvm::APInt& v = ci->getValue();
        const bool inDomain = countUnsigned
                                  ? v.ult(bits)
                                  : (!v.isNegative() && v.slt(bits));
        if (inDomain)
            return count->getType() == l->getType()
                       ? count
                       : builder_.CreateZExtOrTrunc(count, l->getType(),
                                                    "shcnt");
    }
    // Widen the count to i64 by ITS OWN signedness, then compare signed. A
    // `ulong` count with the high bit set zexts to a NEGATIVE i64 — still out
    // of domain, so the verdict is right either way; every other case is exact.
    llvm::Value* wide =
        count->getType() == i64t
            ? count
            : (countUnsigned ? builder_.CreateZExt(count, i64t, "shcnt.z")
                             : builder_.CreateSExt(count, i64t, "shcnt.s"));
    llvm::Value* below = builder_.CreateICmpSLT(
        wide, llvm::ConstantInt::get(i64t, 0), "shcnt.neg");
    llvm::Value* above = builder_.CreateICmpSGE(
        wide, llvm::ConstantInt::get(i64t, bits), "shcnt.wide");
    emitGuardThrow(builder_.CreateOr(below, above, "shcnt.bad"),
                   "OverflowException");
    if (count->getType() == l->getType()) return count;
    // In-domain by the guard above, so this narrowing is value-preserving.
    return builder_.CreateZExtOrTrunc(count, l->getType(), "shcnt");
}

// fix #3044 (§5.4, v0.242): see the declaration in LlvmBackend_impl.hpp.
void Emitter::emitThrowBuiltinWithMessage(const char* name,
                                          llvm::Value* msgStr) {
    auto vit = builtinVtable_.find(name);
    if (!msgStr || vit == builtinVtable_.end()) {
        emitThrowBuiltin(name);
        return;
    }
    llvm::Value* obj = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64(kExcObjSize)});
    builder_.CreateStore(vit->second, obj);
    // Message ptr is at byte offset 8 - slot 1 of the raw built-in layout
    // (§31.4); calloc zero-fills InnerException/CauseChain/ParamName. The
    // built-in disposer bz$exDisposeMsg releases this slot, so the +1 the
    // caller hands over is owned from here on - the same contract
    // emitThrowContractViolation relies on.
    auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
    llvm::Value* msgSlot =
        builder_.CreateGEP(i8Ty, obj, builder_.getInt64(8));
    builder_.CreateStore(msgStr, msgSlot);
    builder_.CreateStore(obj, emitExcSlot());
    emitUnwindDisposals();
    builder_.CreateBr(unwindBB());
}


// fix #3044 (§5.4, v0.242): see the declaration in LlvmBackend_impl.hpp.
void Emitter::emitEnumCastGuardThrow(llvm::Value* cond,
                                     const sema::TypeSymbol* enumTy,
                                     llvm::Value* value, bool valueUnsigned) {
    auto* errBB = llvm::BasicBlock::Create(llvm_, "enumcast.err", currentFn_);
    auto* cont = llvm::BasicBlock::Create(llvm_, "enumcast.cont", currentFn_);
    builder_.CreateCondBr(cond, errBB, cont);
    builder_.SetInsertPoint(errBB);

    llvm::Value* msg = nullptr;
    if (enumTy && value && value->getType()->isIntegerTy()) {
        // Render the value at 64 bits under its own signedness, so a
        // `ulong`-backed enum past long.MaxValue does not print negative and a
        // negative `sbyte`-backed one does.
        llvm::Value* wide = valueUnsigned
            ? builder_.CreateZExt(value, i64(), "enumcast.msgv")
            : builder_.CreateSExt(value, i64(), "enumcast.msgv");
        llvm::Value* num = emitPrimitiveToString(
            wide, valueUnsigned ? sema::PrimitiveType::ULong
                                : sema::PrimitiveType::Long);
        // ASCII only: this is a runtime exception message, not a compiler
        // diagnostic, and §5.4 asks it to name "the enum type and the value" -
        // not to carry a section citation.
        llvm::Value* pre = lowerStringLiteral("\"enum cast: \"", false);
        llvm::Value* c1 = emitStringConcat(pre, num);
        refs_->emitStringRelease(num);  // concat took its own +1 copy
        llvm::Value* post = lowerStringLiteral(
            std::string("\" is not the underlying value of any declared "
                       "constant of enum '") + std::string(enumTy->name) +
            "'\"", false);
        msg = emitStringConcat(c1, post);
        refs_->emitStringRelease(c1);
    }
    emitThrowBuiltinWithMessage("OverflowException", msg);
    builder_.SetInsertPoint(cont);
}

// fix #2928 (§14.1 "Generic declarations" / §12 "Inheritance and Dispatch" /
// §12.1 / §23 "Properties and Indexers" / §2.8.3 rule 4, v0.240): mint (or
// return) the ACCESSOR SPECIALIZATION TAG for `ts` under the currently active
// substitution. See `accessorSpecTag_` in LlvmBackend_impl.hpp for what the tag
// is for; 0 is reserved for "the shared/erased template", so a caller with no
// substitution active can never be handed a specialization tag.
//
// The key pairs each substituted LLVM type with `typeRefIdentityKey`'s
// RECURSIVE structural encoding of its sema type, exactly as
// buildSpecializedMethodFn's cache key does and for #1947's reason: every
// class/interface type erases to `ptr`, so the LLVM vector ALONE conflates
// `Box<A>` with `Box<B>` — and their accessor bodies differ. The map is
// iterated in NAME order because `subst_` is unordered: an
// iteration-order-dependent key would make the tag (and therefore which bodies
// get emitted) vary run to run.
unsigned Emitter::accessorSpecTagFor(const sema::TypeSymbol* ts) {
    if (subst_.llvmTypes().empty()) return 0;
    std::vector<std::string_view> names;
    names.reserve(subst_.llvmTypes().size());
    for (const auto& [name, ty] : subst_.llvmTypes()) names.push_back(name);
    std::sort(names.begin(), names.end());
    std::vector<llvm::Type*> substKey;
    std::vector<std::string> idKey;
    substKey.reserve(names.size());
    idKey.reserve(names.size());
    for (std::string_view name : names) {
        substKey.push_back(subst_.llvmTypes().find(name)->second);
        auto sit = subst_.semaTypes().find(name);
        idKey.push_back(sit != subst_.semaTypes().end()
                            ? type_identity::typeRefIdentityKey(sit->second)
                            : std::string());
    }
    auto key = std::make_tuple(ts, substKey, idKey);
    auto it = accessorSpecTags_.find(key);
    if (it != accessorSpecTags_.end()) return it->second;
    unsigned tag = static_cast<unsigned>(accessorSpecTags_.size()) + 1;
    accessorSpecTags_[key] = tag;
    return tag;
}


// fix #2928 (§14.1 / §12 / §12.1 / §23 / §2.8.3 rule 4, v0.240): build (or
// return the cached) PROPERTY or INDEXER accessor for `impl` re-lowered under
// the currently active substitution, for the per-instantiation vtable/itable
// slot of `ts`.
//
// This is the accessor twin of `buildSpecializedMethodFn` (#2906's vehicle for
// a virtual METHOD slot). It cannot BE that function: an accessor slot carries
// no `sema::MethodSymbol` — its body lives on an `ast::PropertyDecl` and is
// lowered by `ensurePropertyAccessorFn` / `ensureIndexer{Getter,Setter}Fn`,
// which are memoized by the accessor's DECLARATION alone. That missing key
// dimension is the whole defect: the first emission (during `declareVtables`,
// with NO substitution active, i.e. against the ERASED `T -> i32` template
// layout) is what every later asker gets — including a per-instantiation
// vtable/itable slot whose objects do not have that layout.
//
// So rather than evicting and rebuilding the memo (which would race with the
// re-entrancy every accessor body can cause), the tag is installed for the
// duration of the build and the SAME builders memoize under it. Tag 0 remains
// the template, so nothing any existing caller sees changes.
llvm::Function* Emitter::templateAccessorFn(const sema::PropertySymbol* ps,
                                            bool isSet) {
    if (!ps) return nullptr;
    if (ps->isIndexer) {
        const auto& m = isSet ? indexerSetterFns_ : indexerGetterFns_;
        auto it = m.find(std::make_pair(ps, 0u));
        return it != m.end() ? it->second : nullptr;
    }
    auto it = propAccessorFns_.find(std::make_tuple(ps, isSet, 0u));
    return it != propAccessorFns_.end() ? it->second : nullptr;
}


llvm::Function* Emitter::buildSpecializedAccessorFn(
        const sema::TypeSymbol* ts, const sema::PropertySymbol* impl,
        bool isSet) {
    if (!ts || !impl) return nullptr;
    unsigned tag = accessorSpecTagFor(ts);
    if (tag == 0) return nullptr;
    // Save/restore rather than assume a clean slate: an accessor body can reach
    // this function again (it can construct its own or another instantiation),
    // and the outer build must resume with ITS tag and ITS snapshot.
    unsigned savedTag = accessorSpecTag_;
    auto savedSubst = accessorSpecSubst_;
    auto savedSubstSema = accessorSpecSubstSema_;
    accessorSpecTag_ = tag;
    accessorSpecSubst_ = subst_.llvmTypes();
    accessorSpecSubstSema_ = subst_.semaTypes();
    llvm::Function* fn =
        impl->isIndexer
            ? (isSet ? ensureIndexerSetterFn(ts, impl)
                     : ensureIndexerGetterFn(ts, impl))
            : ensurePropertyAccessorFn(ts, impl, isSet);
    accessorSpecTag_ = savedTag;
    accessorSpecSubst_ = std::move(savedSubst);
    accessorSpecSubstSema_ = std::move(savedSubstSema);
    return fn;
}

// #2069: does `t` STILL mention an unbound type parameter — a bare-parameter
// placeholder (a Named with a null declaration and NO generic args) — recursively
// through Named generic arguments, inline-array elements, and function
// parameter/return shapes? Used by rejectCollapsedTypeTestTarget to DEFER (not
// error) when an ENCLOSING monomorphization has not yet bound the variable: the
// guard re-runs, fully substituted, at that instantiation. Mirrors
// descTypeArgConcrete / refMentionsTypeVariable's treatment of a null-decl-no-
// args Named as a type-variable mention (distinct from a constructed null-decl
// builtin like Array<int>, which carries args).
static bool typeTestArgStillOpen(const sema::TypeRef* t) {
    if (!t) return false;
    switch (t->kind) {
        case sema::TypeRef::Kind::Named:
            if (!t->declaration && t->genericArgs.empty())
                return true;  // bare-parameter placeholder
            for (const sema::TypeRef* a : t->genericArgs)
                if (typeTestArgStillOpen(a)) return true;
            return false;
        case sema::TypeRef::Kind::InlineArray:
            return typeTestArgStillOpen(t->arrayElement);
        case sema::TypeRef::Kind::Function:
            for (const auto& p : t->funcParams)
                if (typeTestArgStillOpen(p.type)) return true;
            return typeTestArgStillOpen(t->funcReturn);
        default:
            return false;
    }
}

// §12.7/§2.8.3 rule 4/§19.3/§31.2.1 (#2012, per the #2069 ruling
// /var/tmp/bezel-scratch/impl-run-2026-07-24/rulings/misc/issue-2069.md):
// the per-monomorphization RE-RUN of the descriptor-erasure guard, as a
// conservative compile-time REJECT.
//
// A runtime type-test target (`is`/`as`, a statement- or value-form `case` typed
// binding, a `catch` arm) whose head is a CONSTRUCTED generic that MENTIONS a
// type parameter can, at a given monomorphization, have that parameter
// substituted to a GROUND but RUNTIME-ERASED kind — a function type, or any kind
// whose descriptor key (appendDescKey) collapses at ANY depth. perInstDescriptor-
// ForTarget then either falls back to the shared (erased) descriptor or mints a
// key that COLLIDES with a sibling instantiation (`Wrap<(string)->string>` and
// `Wrap<(int)->int>` share `C{Wrap}<F;>`; nested, `Wrap<Inner<(…)->…>>` collide),
// so the test matches the WRONG instantiation and binds a value at a wrong static
// type — the #2001/#2006 type-confusion class (a memory-unsafety precursor via
// the follow-on `as`). Verified live on c3ea38c (probes under
// /var/tmp/bezel-scratch/laneF/: p_is, p_nested, p_case_stmt, p_case_val,
// p_case_bareparam, p_catch_class all COMPILE rc=0 + answer TRUE).
//
// The reject is an IMPLEMENTATION-LIMITATION diagnostic (the #1943 device,
// LlvmBackend_Calls2.cpp) — NOT new language semantics: §19.3 still says "match
// the SUBSTITUTED type argument, per instantiation". The generic DECLARATION
// stays valid, and every REIFIED instantiation (`Wrap<int>`, `Wrap<string>`,
// `Wrap<[3]int>`, or a `T=int` monomorphization) still compiles and runs with the
// precise #1843 answer. The reject LIFTS automatically once function-type identity
// is reified in the descriptor key (#1939 leg 1): the substituted arguments become
// reified and the predicate below stops firing.
//
// The predicate is the STRICT sema oracle sema::typeArgRuntimeReified, which
// RECURSES into declared-Named arguments — NOT descTypeArgConcrete, whose non-
// recursion on a declared Named (`Inner<(int)->int>` → concrete without looking
// inside) admits the nested collapse and stays unsound (#2184).
//
// `targetFromTypeVar` is set at the ONE surface (emitTypeParamPatternTest) whose
// target has ALREADY been substituted from a bare `case`/`is` type-parameter
// pattern (`case o of var x: T` with T=Wrap<(int)->int>) — there the whole target
// came from a type-variable mention, so every argument counts as mentioned even
// though a further substitution is a no-op. The other three surfaces pass the
// target AS WRITTEN (`Wrap<T>`) and detect the mention per-argument via the
// TypeInstantiator::substitute pointer-change signal.
//
// Returns true iff it reported an error (the caller then bails with a well-formed
// placeholder; the reported Error makes Emitter::run() return nullptr, #628
// part 1, so the compile fails cleanly). NEVER called from a `new`/box-mint site:
// CONSTRUCTING `Wrap<(string)->string>` stays legal; only TESTING against a
// collapsed target is rejected.
bool Emitter::rejectCollapsedTypeTestTarget(const sema::TypeRef* rt,
                                            SourceLocation loc,
                                            bool targetFromTypeVar) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->genericArgs.empty())
        return false;  // only a CONSTRUCTED generic head can collapse an argument
    for (std::size_t i = 0; i < rt->genericArgs.size(); ++i) {
        const sema::TypeRef* arg = rt->genericArgs[i];
        // Resolve through the active monomorphization, exactly as
        // perInstDescriptorForTarget does. TypeInstantiator::substitute
        // allocates a FRESH TypeRef only when substitution changed something,
        // so a pointer change is the exact "this argument mentioned a bound
        // type variable" signal — a per-node identity compare, NOT any
        // pointer-keyed iteration (no #2116-class nondeterminism).
        const sema::TypeRef* subst =
            types_->substitute(arg, subst_.semaTypes());
        bool mentionedVar =
            targetFromTypeVar || (subst != arg) || typeTestArgStillOpen(arg);
        if (!mentionedVar)
            continue;  // a LITERAL ground argument — sema already ruled on it
                       // (#2006/#2012/#2018 rejects); never double-report here.
        if (typeTestArgStillOpen(subst))
            continue;  // an enclosing monomorphization will bind it — DEFER.
        if (!sema::typeArgRuntimeReified(subst)) {
            std::string paramName;
            if (rt->declaration &&
                i < rt->declaration->genericParams.size() &&
                rt->declaration->genericParams[i])
                paramName =
                    std::string(rt->declaration->genericParams[i]->name);
            ctx_.diagnostics().report(
                Severity::Error, loc,
                "runtime type-test target's generic argument is not runtime-"
                "distinguishable at this instantiation" +
                    (paramName.empty()
                         ? std::string()
                         : " (for type parameter `" + paramName + "`)") +
                    ": the substituted type argument is a still-erased type kind "
                    "(e.g. a function type), which the runtime type descriptor "
                    "collapses, so the test could match a DIFFERENT instantiation "
                    "and bind a value at a wrong static type "
                    "(\xC2\xA7""19.3 / \xC2\xA7""12.7 / \xC2\xA7""12.9 / "
                    "\xC2\xA7""14.2 / \xC2\xA7""17.4; #2069 ruling). The generic "
                    "declaration stays valid; this instantiation of it is rejected "
                    "until function-type identity is reified (#1939)");
            return true;
        }
    }
    return false;
}

bool Emitter::isFreshOwnedClassProducer(const ast::Expr* e) const {
    // #1414 stage 4 phase A: the codegen-side consumer of the shared ownership-
    // facts core. The expression-shape classification (#1039/#1053) now lives in
    // common::isFreshOwnedClassProducer; this wrapper injects codegen's
    // `resolveTypeParamRef` (backed by the active `subst_.semaTypes()`
    // monomorphization binding) as the TypeParamResolver hook. Behaviour is
    // byte-identical to the pre-extraction predicate.
    return common::isFreshOwnedClassProducer(
        e, ctx_,
        [this](const sema::TypeRef* t) { return resolveTypeParamRef(t); });
}


// §22.7 / §22.13 / §24: the entry-point (Main) static-init prologue. Runs
// the program-wide static initialization that must complete before any user
// code: the SerializationException runtime vtable, every non-lazy static
// constructor, and the allocation of each static event's backing EventSource<T>
// so a subscribe/raise on a static event reaches a real shared source.
//
// Requires builder_ positioned in the entry function (currentFn_ is the C
// `main`, whose propagateBB routes an uncaught static-init fault to
// bz_unhandled_exception — §33.3) and emitPendingCheck's unwind chain set up
// (propagateBB_/unwindTarget_ as at method-body entry). Called from
// emitFunctionBody for a synchronous Main, and from emitAsyncMethod's entry for
// an async Main — the latter returns from emitFunctionBody before the inline
// prologue site, so without this call the static event sources (and every other
// static root) were never allocated (#1502).
void Emitter::emitMainStaticInitPrologue() {
    // fix #9377 (§30.13, v0.359, ruling B): the startup thread holds the main domain's
    // claim while it runs program code — static constructors and Main's body
    // included, and an async Main's synchronous prefix (#9195). The runtime
    // gives it up around each process-edge wait; the matching
    // bz_startup_claim_exit runs when Main returns (the end of emitFunctionBody for
    // a sync Main; before bz_scheduler_shutdown for an async one).
    builder_.CreateCall(runtime_.declare("bz_startup_claim_enter",
                                         llvm::Type::getVoidTy(llvm_), {}),
                        {});
    // §2.15 / §9.8: register the SerializationException vtable with the runtime
    // so bz_ser_throw (called by JSON runtime helpers) produces a well-formed
    // exception that emitIsA's catch dispatch can identify. Must run before any
    // user code (incl. static ctors) can call serializer APIs. The vtable
    // pointer is always defined here (setupBuiltinExceptions runs in emitModule
    // before any method lowering).
    {
        auto vit = builtinVtable_.find("SerializationException");
        if (vit != builtinVtable_.end()) {
            auto* initFn = runtime_.declare("bz_ser_exc_vtable_init",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(initFn, {vit->second});
        }
    }
    // fix #4748 / stdlib §4.4 (v0.307): register the InvalidOperationException
    // vtable with the runtime so structural mutators (bz_array_add etc.) can throw
    // it when called from a sort comparator. Must run before any user code.
    {
        auto vit = builtinVtable_.find("InvalidOperationException");
        if (vit != builtinVtable_.end()) {
            auto* initFn = runtime_.declare("bz_ioe_vtable_init",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(initFn, {vit->second});
        }
    }
    // fix #8608 (§28.5 / §30.15, v0.357): likewise the ChannelClosedException
    // vtable, for the class-protocol Dispose of a Channel<T> /
    // ChannelSender<T> reached through an owned `IDisposable` slot (vtable
    // slot 2, which no call site can hand the vtable to): it faults the
    // channel's pending receivers as the typed disposal does.
    {
        auto vit = builtinVtable_.find("ChannelClosedException");
        if (vit != builtinVtable_.end()) {
            auto* initFn = runtime_.declare("bz_channel_cce_vtable_init",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(initFn, {vit->second});
        }
    }
    // issue 2330 / §31.4 / §30.9: hand the built-in exception vtable and
    // type-descriptor tables to the runtime, for the same reason and by the
    // same mechanism as the SerializationException vtable just above. The
    // pure-runtime reclaim sites that free a disposed exception without going
    // through codegen (bz_dispose_class_obj — Task.FireAndForget's
    // abandoned-then-faulted continuation and the WhenAll/WhenAllOwned
    // aggregate's input cleanup — and bz_domain_spawn's DomainFaultedException
    // wrap) have no emitted argument to carry these tables, so they read what
    // is registered here to reclaim a §31.4 CauseChain snapshot. Registered
    // BEFORE the static-constructor loop below, so it is in place before any
    // user code (and therefore before any task or domain) can run.
    {
        auto* excTablesInitFn = runtime_.declare("bz_exc_tables_init",
                                                 llvm::Type::getVoidTy(llvm_),
                                                 {ptrTy(), ptrTy()});
        builder_.CreateCall(excTablesInitFn,
                            {builtinExcVtableTablePtr(),
                             builtinExcDescTablePtr()});
    }
    // #720 / #796 / §22.13: every type with static state now initializes LAZILY
    // on first use (via bz$<T>$ensureinit at each static-access site) — non-
    // generic since #720, generic since #796. Skip any type that has a lazy
    // ensureinit; only a type WITHOUT one (none today) would run here.
    // fix #529 / §22.7 (part b): after each static-ctor call, check bz_exc. If
    // the ctor threw, its own propagate block already wrapped the original
    // exception in TypeInitializationException; emitPendingCheck routes the
    // wrapped exception through Main's normal unwind path.
    for (auto& e : staticCtors_) {
        if (e.type && ensureInitFns_.count(e.type)) continue;  // lazy
        builder_.CreateCall(e.fn, {});
        emitPendingCheck();
    }
    // §24 / §22.13 (#477 B6): allocate each static event's backing
    // EventSource<T> at program start (the single static root), so a
    // subscribe/raise on a static event reaches a real shared source. Mirrors
    // the per-instance allocation done during construction (emitInstanceInit),
    // but at the program-wide static-init point. bz_static_event_source_new also
    // registers the source for program-exit disposal (§22.13) via atexit — a
    // static owned field is disposed at program exit, not by any instance
    // disposer.
    if (!staticEventGlobals_.empty()) {
        auto* newFn =
            runtime_.declare("bz_static_event_source_new", ptrTy(), {});
        for (auto& [es, gv] : staticEventGlobals_) {
            llvm::Value* esrc = builder_.CreateCall(newFn, {});
            builder_.CreateStore(esrc, gv);
        }
    }
}


void Emitter::emitFunctionBody(sema::MethodSymbol* ms, llvm::Function* fn) {
    LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    // fix #3611 (§22.16, v0.286): publish the currently-compiled method so
    // `emitRequiresPrologue` can rebind inherited `requires` clauses'
    // IdentifierExprs against this method's parameter symbols. The RAII guard
    // restores the previous value on every exit path (early `return`s in the
    // body below, exceptions from codegen helpers, etc.) — a manual
    // save/restore at every return would be brittle and #3505 / #3551 already
    // record a "clear() + nested save/restore are one contract" ratchet for
    // per-method codegen state.
    struct CurrentMethodGuard {
        sema::MethodSymbol*& slot;
        sema::MethodSymbol* prev;
        CurrentMethodGuard(sema::MethodSymbol*& s, sema::MethodSymbol* m)
            : slot(s), prev(s) { slot = m; }
        ~CurrentMethodGuard() { slot = prev; }
    };
    CurrentMethodGuard methodGuard{currentMethod_, ms};
    // fix-forward #9457 (§22.3 / §28.3 / §28.9, v0.360): publish this
    // method's OWN store-discipline choice — the mask of the formals for
    // which the callee-side store takes the aliased slot's own reference.
    // The metadata builder ships it to the importers (§2.5 / §2.6), because
    // a caller that cannot see this body (an IMPORTED callee) must mirror
    // it exactly: the bracket's copy-in / write-back protocol and the
    // callee's store must agree (§28.9: one reference in, one out), and a
    // disagreement is a refcount soundness bug (the non-author review of
    // 4f4a34741 measured it as REGRESSION R1).
    //
    // The narrow side channel carries it (`sema/RefParamStoreSummary.hpp`);
    // a field on `sema::MethodSymbol` would rebuild every test translation
    // unit for one bit.
    if (ms && !ctx_.isImported(ms))
        refstore::publish(ms, closureRefParamStoreMask(ms));
    // fix #9138 (§28.3.11, §28.3 *Factory methods and sourceless returns*,
    // v0.359): a method whose declared return does not announce an OWNED
    // result (no `owned`, and not a Task-family / iterable / owning-type head,
    // whose unmarked type is itself the announcement) returns a BORROW: its
    // caller never disposes the result, so a `return` here must not hand a
    // chain-call result off (`borrowReturnFns_`).
    if (ms && fn && !sema::methodReturnsOwned(*ms, ctx_)) {
        const sema::TypeRef* rt = sema::methodReturnResolvedType(*ms, ctx_);
        const bool headOwns =
            rt && rt->kind == sema::TypeRef::Kind::Named &&
            (common::isTaskFamilyHead(rt->headName()) ||
             common::isIterableInterfaceHead(rt->headName()) ||
             common::isOwningTypeHead(rt->headName()));
        if (!headOwns) borrowReturnFns_.insert(fn);
    }
    // fix #6870 (§14.2 / §11.8, v0.343): the ERASED TEMPLATE's body
    // reads a reference-constrained type parameter as a `ptr` (not as the `int`
    // placeholder) — the same representation declareFunctions gave this
    // method's erased signature. The scope is pushed for this body and popped
    // afterwards, so a nested emission cannot see a stale one.
    struct ErasedRefParamsGuard {
        Emitter& e;
        ErasedRefParamsGuard(Emitter& em, const sema::MethodSymbol* m) : e(em) {
            e.pushErasedRefScope(m);
        }
        ~ErasedRefParamsGuard() { e.popErasedRefScope(); }
    } erasedRefGuard(*this, ms);
    // #4602: a record/enum/choice method's `this` is a value receiver.
    if (ms && !symbol_queries::isStaticMethod(ms)) noteCdNonClassThisFn(ms->parent, fn);
    // §2.5 / §14.1 / #783: an IMPORTED method's `methodFns_` entry is an EXTERNAL
    // declaration (the exporter holds the compiled body); never emit a body for
    // it here — doing so would multiply-define `bz$<Class>$<M>` at link time.
    // This previously held implicitly because callableInfo failed for imported
    // methods (no AST decl); a generic-class imported method now carries a
    // re-parsed ast::MethodDecl for per-instantiation inline monomorphization
    // (#783, schema v5 methodBodyText), so the guard must be explicit — mirrors
    // the disposer loop's `ctx_.isImported` skip.
    if (ctx_.isImported(ms)) return;
    CallableInfo ci;
    if (!callableInfo(ms, ci)) return;
    // fix-forward #6753 (§8.5 / §18.5, v0.340): the scan root for the
    // `Object`-local narrowing is THIS body — statement list or expression —
    // set here, BEFORE the async / iterator routing below, so every route
    // (state machine or plain, block or arrow) scans the body it lowers.
    setOpaqueSlotScanRoot(ci.stmts, ci.exprBody);

    // #817 / §14.2: mark this as an unspecialized generic TEMPLATE body when the
    // method belongs to a generic class or is itself a generic method. emitReturn
    // consults this to neutralize an irreconcilable placeholder-vs-concrete
    // return-type mismatch in the (dead) template — see emittingGenericTemplateBody_.
    {
        bool genericTemplate = false;
        // §19.3 (v0.182, #1852): collect the generic parameter names in scope so
        // a type-parameter pattern in the (dead) template body is recognizable
        // even with no active substitution (subst_.semaTypes() empty there).
        templateGenericParamNames_.clear();
        // fix #4193 (per-method codegen state; #3505's "clear() + nested
        // save/restore are one contract" ratchet, cited a few lines above):
        // `postGetterFootprint_` is populated by `lowerExprInner`'s
        // `IdentifierExpr` handling (LlvmBackend_Exprs.cpp) and consumed
        // within the SAME statement's `lowerCallDispatch`
        // (LlvmBackend_Calls2.cpp) — never across an `emitFunctionBody`
        // boundary — so nothing here needs to survive into the NEXT method's
        // lowering. Left uncleared it accumulates for the whole
        // `Emitter::run()` lifetime instead of bounding to one method's worth
        // of entries, the same class of defect `smLocalFields_` /
        // `smForInSrcFields_` / `frameLocalPreBoxTy_` are `.clear()`'d against
        // at their own (state-machine-specific) lowering boundaries.
        postGetterFootprint_.clear();
        // fix #3143 (§14.1 / §2.5, v0.254): the parent's parameter names through
        // the one both-sources walk. (`emitFunctionBody` returns above for an
        // imported method, so no imported parent reaches here today — converted
        // with the family so the read cannot answer differently from its
        // siblings if that early-out ever moves.)
        {
            const std::vector<std::string_view> gpNames =
                sema::genericParamNames(ms->parent);
            if (!gpNames.empty()) {
                genericTemplate = true;
                for (std::string_view gp : gpNames)
                    templateGenericParamNames_.insert(gp);
            }
        }
        if (ms->decl) {
            // SEAM-ACCESSOR: gated on the outer `if (ms->decl)` just above --
            // never null when reached; not a bug. #3152
            if (auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl))
                if (!md->genericParams.empty()) {
                    genericTemplate = true;
                    for (const auto& gp : md->genericParams)
                        templateGenericParamNames_.insert(gp.name);
                }
        }
        emittingGenericTemplateBody_ = genericTemplate;
    }

    // §29.3 / §30.7 / #442: detect iterator and async-iterator methods BEFORE
    // creating the entry block (emitIteratorMethod / emitAsyncIteratorMethod
    // handle their own entry block + bindParameters).
    //
    // Routing rules (applied in order):
    //   1. async + yield in body  → emitAsyncIteratorMethod (fused).
    //   2. async + return type is IAsyncEnumerable<T>/IAsyncEnumerator<T>
    //      (even with NO yield — empty or await-only body) →
    //      emitAsyncIteratorMethod. Fix #442: without this check a body with
    //      no yield is misrouted to emitAsyncMethod, which emits a bz_task*
    //      result; an `await for` that loads a vtable from the task pointer
    //      then crashes (SIGSEGV).
    //   3. non-async + yield in body  → emitIteratorMethod (sync).
    //   4. async (non-iterator return type, no rule above matched) →
    //      emitAsyncMethod.
    if (ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts &&
        isAsyncMethod(ms) &&
        (containsYield(*ci.stmts) || returnsAsyncIteratorType(ms))) {
        emitAsyncIteratorMethod(ms, fn, ci);
        return;
    }
    if (ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts &&
        !isAsyncMethod(ms) &&
        containsYield(*ci.stmts)) {
        emitIteratorMethod(ms, fn, ci);
        return;
    }

    // §30.1 / §30.2: detect (non-yield, non-async-iterator) async methods.
    // emitAsyncMethod builds the entry + Resume functions itself (mirrors
    // emitIteratorMethod). Gated to the Task / Task<T> / OwningTask<T> forms;
    // the async-iterator forms (async + yield, or async + IAsyncEnumerable
    // return type) are handled by the iterator path above.
    if (ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts &&
        isAsyncMethod(ms)) {
        emitAsyncMethod(ms, fn, ci);
        return;
    }

    // §30.1: an EXPRESSION-bodied async method (`async method M(): Task<T> =>
    // expr`) must also flow through the async state-machine lowering. The async
    // detection above requires a Block body, so an expression body fell through
    // to the regular expression path below, which emitted a raw `ret <value>`
    // whose type is the UNWRAPPED result, not the Task<T> the function returns —
    // malformed IR ("return type does not match operand"). Synthesize a single
    // `return <exprBody>` and route it exactly like a block body. The synthesized
    // ReturnStmt BORROWS the AST-owned exprBody; release it after lowering so the
    // synthesized body's destructor does not free the AST node.
    if (ci.bodyKind == ast::MethodBodyKind::Expression && ci.exprBody &&
        isAsyncMethod(ms)) {
        std::vector<std::unique_ptr<ast::Stmt>> synthBody;
        auto ret = std::make_unique<ast::ReturnStmt>();
        ret->span = ci.exprBody->span;
        ret->value.reset(const_cast<ast::Expr*>(ci.exprBody));
        synthBody.push_back(std::move(ret));
        CallableInfo aci = ci;
        aci.bodyKind = ast::MethodBodyKind::Block;
        aci.stmts = &synthBody;
        aci.exprBody = nullptr;
        if (returnsAsyncIteratorType(ms))
            emitAsyncIteratorMethod(ms, fn, aci);
        else
            emitAsyncMethod(ms, fn, aci);
        // Release the borrowed exprBody so synthBody's destructor does not free
        // the AST-owned expression node.
        static_cast<ast::ReturnStmt*>(synthBody[0].get())->value.release();
        return;
    }

    currentFn_ = fn;
    currentThis_ = nullptr;
    locals_.clear();
    paramSlots_.clear();
    refParams_.clear();
    outOwnedRecipients_.clear();  // §28.11 / #889: per-body out-owned recipients
    disposeStack_.clear();
    loopStack_.clear(); finallyStack_.clear();
    propagateBB_ = nullptr;
    pendingArgsDisposal_.reset();
    unwindTarget_ = nullptr;
    currentCaughtExc_ = nullptr;
    currentCaughtName_ = {};
    unwindScopeDepth_ = 0;
    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", fn));

    // §28.3: compute which owned locals/params are unwind-disposal
    // ELIGIBLE (never moved / disposed / reassigned) before lowering, so
    // registration can consult unwindIneligible_. Block bodies only — an
    // expression body has no statements that could leak an owned local on
    // unwind, and no dispose scope for owned params (a documented gap).
    unwindIneligible_.clear();
    unwindIneligibleFn_ = fn;
    // §15.3 (#747): which move-only owning inline-array locals are TRANSFERRED
    // out (so the rest stay eligible for scope-end slot disposal).
    moveOnlyArrayTransferred_.clear();
    moveOnlyArrayTransferredFn_ = fn;
    currentReturnTypeNode_ = ci.returnType;  // §8.6: for return-value boxing
    // #422 / §4.6 / §28.9: which `var` string locals may be released at scope
    // end (mirrors collectUnwindIneligible; consulted in lowerLocalDecl).
    stringReleaseEligible_.clear();
    // fix #3782 (§28.9, v0.286): the STRING twin of the clear the #3757/#3762
    // fix added ~30 lines below for `closureLocalCandidates_`, and it had the
    // identical asymmetry. `stringLocalCandidates_` (fix #2817) is repopulated
    // only by `collectStringReleaseEligible`, which this function calls under a
    // `ci.bodyKind == Block && ci.stmts` gate — so an EXPRESSION-bodied method
    // never runs it, while `stringReleaseEligibleFn_ = fn` on the next line
    // pins the token unconditionally. That is the two-halves clear()+populate
    // contract (LANE_RULES §8) broken in exactly the shape #3762 was: the fn
    // gate in `returnedStringLocalOwnsPlusOne` is satisfied for this body while
    // its body-membership set still holds the PREVIOUS body's decls, and the
    // arrow-body string mint further down (`ci.exprBody`, the #694/#2262 site)
    // consults that predicate directly — a stale hit there SKIPS the +1 the
    // caller's scope-end release is about to discharge, which is the
    // under-retain (premature free) direction, not a leak.
    //
    // NOT EXPLOITABLE TODAY, and the reason is an accident rather than an
    // invariant: `returnedStringLocalOwnsPlusOne` requires the returned
    // identifier to resolve to a `sema::LocalSymbol`, and an expression-bodied
    // method has no locals of its own, so the only names it can return are
    // parameters and members — and `ParameterSymbol` is not a `LocalSymbol`.
    // Nothing pins that; the first refactor that lets a parameter or a captured
    // binding satisfy the candidate predicate turns this into the #3762
    // conflation. The invariant must hold at every clear site, not only the
    // ones a repro happens to reach today. Measured with `bezelc -c` and `cmp`
    // over 31 programs — this fix's own three arrow-body/block-body pairings
    // plus the whole #3773 over-mint grid — 31 SAME, 0 DIFF, so this line
    // changes no emitted code today (LANE_RULES §11: SAME is conclusive). The
    // test beside it documents the invariant rather than a behaviour change.
    stringLocalCandidates_.clear();
    stringReleaseEligibleFn_ = fn;
    // fix #8162 (stdlib §3.3, v0.355): the `new ReadOnlyStringSpan(source,
    // start, length)` construction sites whose `Source` argument is a
    // CALL-BOUNDED BORROW (the map from the NewExpr node to the LocalDecl
    // node it initializes). The clear()+populate contract (mirrors every
    // sibling set above): the map is populated ONLY by
    // collectCtorSpanBorrowEligible, which runs under the
    // `ci.bodyKind == Block && ci.stmts` gate a few lines below — so the
    // map is cleared here unconditionally, and an expression-bodied method
    // never inherits the previous body's verdict.
    ctorSpanBorrowDecl_.clear();
    // #1003 / stdlib §5 / §28: which plain `var` borrowing-Array locals bound to a
    // fresh materializer (ToArray/Sorted/Reversed) may have their backing reclaimed
    // at scope end (mirrors stringReleaseEligible_; consulted in lowerLocalDecl).
    borrowingArrayFreeEligible_.clear();
    borrowingArrayFreeEligibleFn_ = fn;
    // #1028: dict-materializer eligibility, populated by the same pass.
    dictMaterializerFreeEligible_.clear();
    dictMaterializerFreeEligibleFn_ = fn;
    // #1930: which plain `var g := <src>.GroupBy(sel).First()/…` locals (a bare-
    // GroupBy element-returning terminal) may have the returned grouping freed at
    // scope end. Populated by collectBorrowingArrayFreeEligible; consulted in
    // lowerLocalDecl (mirrors borrowingArrayFreeEligible_).
    groupingFreeEligible_.clear();
    groupingFreeEligibleFn_ = fn;
    // fix #3720: DictionaryEntry-Key-release eligibility, populated by the
    // same pass (mirrors groupingFreeEligible_ just above).
    dictEntryKeyReleaseEligible_.clear();
    dictEntryKeyReleaseEligibleFn_ = fn;
    // fix #9372 (§28.9 / §28.11, v0.359): the DISPLACED-Key release set —
    // populated by the same pass (mirrors the Key set just above).
    dictEntryKeyReassignReleaseEligible_.clear();
    dictEntryKeyReassignReleaseEligibleFn_ = fn;
    // fix #6470: DictionaryEntry-VALUE-release eligibility, populated by the
    // same pass (mirrors the Key sibling just above).
    dictEntryValueReleaseEligible_.clear();
    dictEntryValueReleaseEligibleFn_ = fn;
    // #2142: Set<T>-literal eligibility, populated by the same pass.
    setLiteralFreeEligible_.clear();
    setLiteralFreeEligibleFn_ = fn;
    // #2143: Dictionary<K,V>-literal eligibility, populated by the same pass.
    dictLiteralFreeEligible_.clear();
    dictLiteralFreeEligibleFn_ = fn;
    // fix #3880: dict-backed TakeCurrent() eligibility, populated by the same
    // pass (mirrors dictLiteralFreeEligible_ just above).
    takeCurrentDictFreeEligible_.clear();
    takeCurrentDictFreeEligibleFn_ = fn;
    // fix #2660: nested-literal aggregate roots, populated by the same pass.
    // This site pins dictLiteralFreeEligibleFn_ (which #2660 reuses as its
    // staleness guard) WITHOUT calling collectBorrowingArrayFreeEligible, so
    // the set must be cleared here too or the guard would admit a previous
    // body's entries. Not exploitable today — the set is keyed on
    // `const ast::LocalDecl*`, unique per AST node, and a decl is emitted in
    // exactly one function — but the invariant the disposer comment states
    // must actually hold.
    literalTreeAggregateEligible_.clear();
    dictFlatValueFreeSafe_.clear();  // fix #5106 follow-up: same guard
    // #422 / §27.5 / §28.9: which `var` closure (function-typed) locals may be
    // released at scope end (mirrors stringReleaseEligible_).
    closureReleaseEligible_.clear();
    // fix #4434 (§27.5 / §28.9, v0.298): the captured-cell sets must clear
    // alongside closureReleaseEligible_ HERE too — see the
    // closureLocalCandidates_ comment immediately below for the same
    // invariant on the sibling set. An EXPRESSION-bodied method that
    // bypasses collectClosureReleaseEligible must not inherit the previous
    // body's captured-cell verdict; the envdtor-consumes-the-cell
    // invariant relies on these sets being correct for the CURRENT function.
    closureLocalCapturedCell_.clear();
    closureLocalCapturedCellReassigned_.clear();
    // fix #4434 (§27.5 / §28.9, v0.298): the per-slot call-counter used by
    // the LocalSymbol arm in emitClosureCall resets here, so each function's
    // first call-site release opportunity fires fresh. (LocalDecl pointers
    // are unique per AST, so cross-function collisions are structurally
    // impossible — but clearing here matches the sibling sets' contract and
    // makes the per-function-scope reset explicit.)
    closureLocalCallCounts_.clear();
    // fix #9032 (§14.1, §27.5, v0.359): `lastCallGenericSubst_` is a transient
    // call -> next-`var`-decl channel, but a call whose result is not bound by a
    // `var` (`t := t + Use<string>(s)`) never consumes it, so the substitution
    // survived into whichever body was emitted next and was recorded as the
    // first pointer local's `localGenericSubst_` there. A body starts with
    // nothing published.
    lastCallGenericSubst_.clear();
    // fix #3757 follow-up (review nit): closureLocalCandidates_ must clear
    // alongside closureReleaseEligible_ HERE too, not only inside
    // collectClosureReleaseEligible below — an EXPRESSION-bodied method
    // (ci.bodyKind != Block) never reaches the `collectClosureReleaseEligible`
    // call a few lines down (it is gated on `ci.bodyKind == Block && ci.stmts`),
    // so without this line closureLocalCandidates_ would carry over whatever
    // the PREVIOUS body's scan left in it while this arrow-bodied method's own
    // closureReleaseEligibleFn_ is pinned below — the same two-halves
    // clear()+populate contract every sibling site in this family already
    // holds. No reachable exploit found for this specific site (an
    // arrow-bodied method's own ReturnStmt/expr-return path does not consult
    // returnedClosureLocalOwnsPlusOne the way a lambda body's does), but the
    // invariant must hold at every clear site, not only the ones a repro
    // happens to reach today.
    closureLocalCandidates_.clear();
    // fix #2714 (§27.5 / §28.9, v0.286): the parallel borrow-side sets
    // `closureBorrowAll_` and `closureBorrowRetainEligible_` must clear HERE
    // too, alongside `closureReleaseEligible_` and `closureLocalCandidates_`.
    // An EXPRESSION-bodied method never reaches the collectClosureReleaseEligible
    // call below (same gate — `ci.bodyKind == Block && ci.stmts`), so the
    // borrow-side sets would carry over the PREVIOUS body's entries while the
    // new arrow-bodied method's own closureReleaseEligibleFn_ is pinned — the
    // same two-halves clear()+populate contract the sibling sets above
    // already hold. No reachable exploit found for this specific venue (an
    // arrow-bodied method's own `armClosureLocalRefcount` consults them only
    // when its `closureReleaseEligibleFn_` token matches, and the new token
    // is just about to be pinned two lines down), but the invariant must hold
    // at every clear site, not only the ones a repro happens to reach today.
    closureBorrowAll_.clear();
    closureBorrowRetainEligible_.clear();
    closureReleaseEligibleFn_ = fn;
    // #422 / §8.6 / §28.9: which `var` Object/interface locals holding a boxed
    // VALUE may be released at scope end (mirrors stringReleaseEligible_).
    boxReleaseEligible_.clear();
    boxReassignedLocals_.clear();  // fix #2960
    // fix #1747 / §28.9 / §9.7 / §28.3: which plain `var` RECORD locals bound
    // from a record-returning CALL (`var p := Mk()`) may have their string
    // fields released at scope end (mirrors stringReleaseEligible_;
    // consulted in lowerLocalDecl). The narrow scope the lane pinned: a
    // NewExpr-init local, a copy, a with-copy, a by-value-arg, a collection/
    // field store, or a nullable result are all EXCLUDED (the walker only
    // admits the call-result pattern with a record-with-string-fields
    // return type and a conservative non-escape verdict).
    recordCallResultReleaseEligible_.clear();
    recordCallResultReleaseEligibleFn_ = fn;
    // fix #8964 (§9.7 / §28.9 / §28.3): the CLOSURE twin of the two lines
    // just above — which plain `var` RECORD locals bound from a construction
    // whose FUNCTION-TYPED argument is a +1 closure producer may have their
    // closure components released at scope end (mirrors
    // recordCallResultReleaseEligible_; consulted in lowerLocalDecl). It is a
    // SEPARATE set because the two releases are gated by different ownership
    // proofs (the string arm of the freshness proof vs its function-typed
    // arm) — see the set's declaration comment.
    recordClosureReleaseEligible_.clear();
    recordClosureReleaseEligibleFn_ = fn;
    recordClosureFnLocalReads_.clear();
    recordClosureBorrowedReads_.clear();  // #10028
    recordTakenFnArgs_.clear();
    recordTakenFnArgsDone_.clear();
    recordClosureReleaseRegistered_.clear();
    recordClosureCopyRetain_.clear();
    // fix #9628 (§35.3 / §28.9, v0.360): the value-like CHOICE twin of the
    // record closure set just above (a function-typed choice PAYLOAD).
    valueLikeChoiceClosureReleaseEligible_.clear();
    valueLikeChoiceClosureReleaseEligibleFn_ = fn;
    inlineArrayStringCallResultReleaseEligible_.clear();
    inlineArrayStringCallResultReleaseEligibleFn_ = fn;
    inlineArrayStringCallResultIdentityRelease_.clear();  // fix #10481
    inlineArrayStringDeclareThenAssignSite_.clear();
    // fix #2428 / §9.8 / §28.9 / §35.4: which plain `var` VALUE-LIKE CHOICE
    // locals bound from a call to the type's own synthesized `Deserialize`
    // factory may have their reachable strings released at scope end
    // (mirrors recordCallResultReleaseEligible_ just above; consulted in
    // lowerLocalDecl). See isSynthesizedValueLikeChoiceDeserializeCall for
    // why the admitted call shape is narrower than #1747's own record-side
    // gate.
    valueLikeChoiceCallResultReleaseEligible_.clear();
    valueLikeChoiceCallResultReleaseEligibleFn_ = fn;
    boxReleaseEligibleFn_ = fn;
    objectStringReleaseEligibleFn_ = fn;  // fix #2900
    // §27.5 / §28.9 / #672: which +1-box-producer locals are captured by exactly
    // one lambda env, so the owning lambda's envdtor may perform the deferred
    // (escape-suppressed) scope-end box release.
    boxCaptureLocals_.clear();
    singleCaptureLocals_.clear();          // #694
    assignedCaptureVars_.clear();          // fix #2706
    returnedCaptureVars_.clear();          // fix #4198
    definitelyEscapingLambdas_.clear();    // #694
    boxCaptureLocalsFn_ = fn;
    // #429 / §27.5: which captured locals/params have ALL-non-escaping lambdas
    // and may have their boxed cells freed at outer-scope exit.
    cellFreeEligible_.clear();
    unwindUnsafeCellFree_.clear();  // fix #2334
    sharedCellEnvdtorFreeOwner_.clear();  // fix #3426
    cellFreeEligibleFn_ = fn;
    if (ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts) {
        collectUnwindIneligible(*ci.stmts);
        collectMoveOnlyArrayTransferred(*ci.stmts);
        collectCdFreeEligible(*ci.stmts);  // #4602
        // fix #2900: must run BEFORE collectStringReleaseEligible so the
        // source `s`'s producer/borrow walks see the populated
        // `objectStringBorrowAll_` set and admit `var o: Object := s;` as
        // a borrow.
        collectObjectStringReleaseEligible(*ci.stmts);
        collectStringReleaseEligible(*ci.stmts);
        // fix #8307 (§17.4 / §28.9, v0.357): the `Object`-alias walk above
        // consults `stringBorrowAll_` (its `borrowRetainedAliases`) to read
        // `var b := o as string;` as a copy into a retained-at-bind local,
        // but that set belongs to THIS body only now that
        // collectStringReleaseEligible has run (it still held the previous
        // body's declarations during the first walk, so the bind fell to the
        // conservative escape and the alias `o` kept its reference: a leak
        // per bind). Walk the aliases again with the set in place. The
        // candidate scan is a function of the body alone, so
        // `objectStringBorrowAll_` — the half the string walk needed first —
        // is recomputed unchanged, and the verdicts can only move from
        // escape to release (the walker reads the set only to RELAX).
        collectObjectStringReleaseEligible(*ci.stmts);
        collectRecordCallResultReleaseEligible(*ci.stmts);  // fix #1747
        collectInlineArrayStringCallResultReleaseEligible(*ci.stmts);  // fix #4296
        collectValueLikeChoiceCallResultReleaseEligible(*ci.stmts);  // fix #2428
        collectValueLikeChoiceClosureReleaseEligible(*ci.stmts);  // fix #9628
        // fix #7558: the borrowing-array walk now runs AFTER
        // collectCellFreeEligible (see below) — it consults `cellFreeEligible_`.
        // fix #4434 (§27.5 / §28.9, v0.298): walk closure-typed locals to
        // classify captured-cell status BEFORE the recursive
        // `collectClosureReleaseEligible(lam.stmts)` calls inside lowerLambda
        // (LlvmBackend_Exprs2.cpp's `Emitter::lowerLambda`) clobber the outer
        // scope's set. See
        // `collectCapturedCellClosureLocals` for the full rationale — kept
        // SEPARATE from `collectClosureReleaseEligible` precisely because
        // that helper is invoked from BOTH function entry AND every nested
        // lambda, while this one runs only at function entry.
        collectCapturedCellClosureLocals(*ci.stmts);
        collectClosureReleaseEligible(*ci.stmts);
        collectBoxReleaseEligible(*ci.stmts);
        collectBoxCaptureLocals(*ci.stmts);
        collectDefinitelyEscapingLambdas(*ci.stmts);  // #694
        // Must run AFTER collectClosureReleaseEligible (uses the result).
        collectCellFreeEligible(*ci.stmts);
        // fix #7558 (§27.5 / §28.9, v0.359): moved here from before
        // collectCapturedCellClosureLocals (#1003). Nothing between the two
        // positions reads `borrowingArrayFreeEligible_`; the walk needs
        // `cellFreeEligible_` so a borrowed Array local captured only by
        // non-escaping lambdas is still reclaimed at scope end.
        collectBorrowingArrayFreeEligible(*ci.stmts, /*yieldIsBorrowIterYield=*/false,
                                          /*lambdaCaptureBorrow=*/true);  // #1003
    } else if (ci.bodyKind == ast::MethodBodyKind::Expression && ci.exprBody) {
        // fix #8905 (§27.5 / §28.9, v0.359): an EXPRESSION-bodied method's
        // capture-cell pre-scan must see the body its BLOCK-bodied twin has.
        //
        // THE DEFECT. Every collector in the branch above is gated on
        // `ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts`, so an
        // expression-bodied method ran NONE of them:
        //   * `definitelyEscapingLambdas_` stayed empty — the returned lambda was
        //     never classified as definitely escaping;
        //   * `singleCaptureLocals_` stayed empty — the captured parameter was
        //     never counted as a sole holder;
        //   * `cellFreeEligible_` / `sharedCellEnvdtorFreeOwner_` /
        //     `declsCapturedByEscaping_` stayed empty — the scope-end and
        //     shared-cell reclaim routes had no verdict.
        // `lowerLambda`'s captured-PARAM branch (LlvmBackend_Exprs2.cpp, the
        // #4261-FORWARD arm) arms `ce.freeCellInEnvdtor` only when the lambda IS
        // definitely escaping AND the parameter IS captured by exactly one env;
        // neither held, so the envdtor did not free the cell. The #7611
        // refcounted-cell route declined as well: for a `string` parameter the
        // cell's CONTENTS are already managed by #2689's per-capture retain
        // (that is exactly what `pContentsAlsoManaged` says), so the refcount
        // route is for the cells that leak today — and this cell is one of them.
        // The 8-byte capture cell `boxLocalSlot` allocated was then freed by
        // NOBODY.
        //
        // MEASURED (r30-c1 @ a40ba4c2f, `bezelc --sanitize=address`):
        //   method Ident(p: string): () -> string => lambda() => p;
        //     -> 1600 B / 200 allocations (8 B each), allocated in `Program.Ident`.
        //   method Ident(n: int): () -> int => lambda() => n;
        //     ->  800 B / 200 allocations (4 B each).
        // The BLOCK-bodied twins (`{ return lambda() => p; }` and
        // `{ var q := p; return lambda() => q; }`) leak NOTHING — they run the
        // collectors — which is the discriminator the issue reports.
        //
        // THE FIX. Run the SAME capture-cell pre-scan over the body the
        // expression-bodied method WOULD have had: a single `return <exprBody>;`
        // statement. That is exactly the block-bodied twin's shape, so the two
        // spellings classify identically — the returned lambda is marked
        // definitely escaping, the captured parameter is counted as a sole
        // holder, and `lowerLambda` arms the envdtor's cell free.
        //
        // WHY THE SYNTHESIS AND NOT A NEW COLLECTOR. The four collectors walk a
        // STATEMENT list; the expression-bodied method has none. Synthesizing
        // the one statement the block-bodied twin has keeps the two spellings on
        // ONE code path, so a future change to the block-bodied classification
        // cannot leave the expression-bodied spelling behind — the same reason
        // the ASYNC path already synthesizes `return <exprBody>;` for its own
        // pre-scan (see the synthesis above, ~L11545).
        //
        // The synthesized ReturnStmt BORROWS the AST-owned exprBody (as that
        // async synthesis does); its `value` is released below so the
        // synthesized statement's destructor does not free the AST-owned node.
        std::vector<std::unique_ptr<ast::Stmt>> synthBody;
        auto ret = std::make_unique<ast::ReturnStmt>();
        ret->span = ci.exprBody->span;
        ret->value.reset(const_cast<ast::Expr*>(ci.exprBody));
        synthBody.push_back(std::move(ret));
        // The ORDER is load-bearing (see the block-body branch above):
        // collectCellFreeEligible consumes collectClosureReleaseEligible's
        // result and reads definitelyEscapingLambdas_, so it must run last.
        collectClosureReleaseEligible(synthBody);
        collectBoxCaptureLocals(synthBody);
        collectDefinitelyEscapingLambdas(synthBody);
        collectCellFreeEligible(synthBody);
        // fix #9826: the returned construction of a `T` parameter.
        collectParamRawStoreRetainArgs(synthBody);
        // fix #10772 (§35.3 / §28.9, v0.362): the RETURN position of the
        // choice construction scan. The expression-bodied method is the
        // `return <exprBody>;` its block-bodied twin has, so the same
        // collector runs over the same synthesized statement — the same
        // synthesis the #9826 call above uses.
        collectParamChoiceForeignStoreRetainArgs(synthBody);
        // Release the borrowed exprBody so synthBody's destructor does not free
        // the AST-owned expression node.
        static_cast<ast::ReturnStmt*>(synthBody[0].get())->value.release();
    }

    // fix #633 / §33.4: Main(args: Array<string>) has C ABI signature
    // `i32(i32 argc, ptr argv)` — NOT `i32(ptr args)` (the Bezel type).
    // The OS passes argc as an i32 in the first integer register and argv as
    // a ptr in the second; if the function is declared `i32(ptr)`, the CPU
    // puts argc (e.g. 1) in the pointer register and args dereferences it →
    // SIGSEGV.  The fix: declare main with (i32, ptr) and convert to
    // Array<string> in the prolog via bz_args_array (runtime helper).
    // §33.4 rule: "The program's own executable path is not included;
    // args[0] is the first user-supplied argument."  bz_args_array skips
    // argv[0] to enforce exactly that.
    if (isMain(ms) && !ms->params.empty()) {
        // The LLVM function has exactly two args: i32 argc, ptr argv.
        auto argIt = fn->args().begin();
        llvm::Value* argc = &*argIt++;   // i32
        llvm::Value* argv = &*argIt;     // ptr (char**)
        // Call bz_args_array(int32_t argc, char** argv) → void* (bz_array_t*).
        auto* bz_args_fn = runtime_.declare("bz_args_array", ptrTy(), {i32(), ptrTy()});
        llvm::AllocaInst* argsSlot = entryAlloca(ptrTy());
        llvm::Value* argsArr = builder_.CreateCall(bz_args_fn, {argc, argv},
                                                    "main.args");
        builder_.CreateStore(argsArr, argsSlot);
        // Wire the param symbol → slot so body reads (IdentifierExpr of args)
        // resolve correctly via paramSlots_.
        paramSlots_[ms->params[0]] = argsSlot;
        // Register the array for collection disposal at scope end (both normal
        // exit and unwind).  No scope is open yet — defer to lowerScopedBlock
        // via pendingArgsDisposal_, mirroring pendingOwnedParams_.
        // bz_array_free(arr, bz_string_release) disposes each string element
        // (rc-decremented to 0 → freed) and then frees the array header.
        pendingArgsDisposal_ = Disposal{argsSlot, nullptr};
        pendingArgsDisposal_->collection = true;
        pendingArgsDisposal_->collectionElemDisposer = stringElementReleaseThunk();
    } else {
        bindParameters(fn, /*hasThis=*/!symbol_queries::isStaticMethod(ms), &ms->params);
    }
    // fix #2696 / §28.1 / §28.9: an ASSIGNED-TO `string` parameter's slot must
    // own an independent +1, or the assignment's drop-on-overwrite release
    // frees the CALLER's borrow (a use-after-free). Block bodies only — an
    // expression body has no assignment statement.
    // fix #5253: this body's root lowerScopedBlock (below) drains the
    // parameter's scope-end release, so arm it — unless an `ensures` clause
    // could read the parameter after that release (the COMPILER runs the
    // epilogue after the body's scope-end disposals; spec §22.16's
    // normal-return-edge row and Appendix C.15 put it BEFORE — an observable
    // divergence, held as an open spec-question).
    if (ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts)
        retainAssignedStringParams(*ci.stmts, ms->params,
                                   /*setterValueAnchor=*/nullptr,
                                   /*armScopeEndRelease=*/!hasEnsuresClause(ms));
    // fix #10673 (§22.16 / §28.9, v0.361): the member's DECLARATION, read
    // ONCE here and handed to retainAssignedClosureParams below, which
    // decides the scope-end release PER PARAMETER. This is the SAME AST-gated
    // read the requires prologue below makes — hoisted so that the read COUNT
    // does not rise (the site moves, it does not multiply).
    // SEAM-ACCESSOR: gated on the `ms->decl` test on this very line -- never
    // null when reached; not a bug. #3152
    const ast::MethodDecl* md = (ms && ms->decl) ? dynamic_cast<const ast::MethodDecl*>(ms->decl) : nullptr;
    // fix #4174 follow-up: the closure twin of the retain just above — see
    // retainAssignedClosureParams' own comment. Paired with the
    // collectClosureReleaseEligible(*ci.stmts) / closureReleaseEligibleFn_ =
    // fn pin earlier in this function.
    //
    // fix #8764 (§28.9, v0.359): the scope-end release of the parameter's
    // FINAL value — the closure twin of the string twin's own
    // `armScopeEndRelease` above. This body's root lowerScopedBlock drains
    // the queued release, so arm it — unless an `ensures` clause could read
    // the parameter after that release (the COMPILER runs the epilogue after
    // the body's scope-end disposals; spec §22.16's normal-return-edge row and
    // Appendix C.15 put it BEFORE — an observable divergence, held as an open
    // spec-question).
    //
    // fix #10673 (§22.16 / §28.9, v0.361): that gate is PER MEMBER, but the
    // requirement is PER PARAMETER — a clause that reads none of the
    // parameters cannot read the one whose value the frame released, so the
    // release stands and the value the callee left in an `out` slot is given
    // back instead of leaking once per call. `ensuresDecl` is the member's own
    // declaration (read once above), so the decision is made per parameter.
    if (ci.bodyKind == ast::MethodBodyKind::Block && ci.stmts)
        retainAssignedClosureParams(*ci.stmts, ms->params,
                                    /*armScopeEndRelease=*/!hasEnsuresClause(ms),
                                    /*ensuresDecl=*/md);

    // §22.16 (v0.203, #2053): the requires prologue. A `requires` clause
    // evaluates on EVERY invocation, AFTER argument binding completes and
    // BEFORE any of the member's own execution — before the body's first
    // statement, before static-init triggers sibling-type init, before the
    // checked-disposal guard fires for a public method on a disposed object
    // (clause violations are caller bugs, not disposal-state bugs). Always-on:
    // the runtime check is emitted in every build mode (§22.16 "Failure
    // semantics"). Static methods and entry points are admitted — clauses on
    // them evaluate the same way.
    if (ms->decl) {
        // fix #10673: the declaration was read ONCE above (the SEAM-ACCESSOR
        // site), so this block uses that value — the read COUNT does not rise.
        if (md) {
            // §22.16 (v0.250, #3038): allocate one frame slot per
            // `old(E)` CallExpr in the entry block. Must run BEFORE the
            // requires prologue so the allocas are placed at the top of
            // the entry block (LLVM's alloca-required-in-entry rule).
            allocateOldCaptureSlots(fn, md->contractClauses);
            // fix #5187 (§28.2 / §22.16, v0.330): capture every `old(E)`
            // operand into its slot, BEFORE the requires prologue and BEFORE
            // the checked-disposal guard (emitGuardThrow). A failed
            // requires skips the captures — correct, because ensures clauses
            // are never evaluated on a throws path (§22.16 "no clause
            // evaluation of any kind; the ordinary exception-path discharge
            // unwinds the frame").
            //
            // fix #5686 (§22.16 / §6.1, v0.330): #5187's stated REASON for
            // this position ("captureOldOperands uses SetInsertPoint(entryBB)
            // which appends after existing instructions") no longer holds —
            // captureOldOperands now runs in its own `old.cap` block and
            // leaves the builder on the last block of its own chain, so it
            // is safe from any position whose block is unterminated. The
            // ordering is retained because it is the method path's twin of
            // the constructor path's, and both were changed together.
            captureOldOperands(fn, md->contractClauses);
            if (!md->contractClauses.empty()) {
                std::vector<const ast::ContractClause*> localPtrs;
                localPtrs.reserve(md->contractClauses.size());
                for (const auto& c : md->contractClauses) localPtrs.push_back(&c);
                emitRequiresPrologue(
                    localPtrs,
                    ms->parent ? ms->parent->name : std::string_view{},
                    md->name);
            }
            // fix #3611 (§22.16 / §12.1, v0.286): an OVERRIDE must lower
            // the base member's `requires` clauses in its own prologue
            // (§22.16 "inherited, never restated"). Sema populated
            // `ms->inheritedRequiresClauses` at the override-validation
            // site (TypeResolution_Checks.cpp); each pointer addresses a
            // base-MethodDecl `ContractClause` whose expression references
            // the override's parameters by NAME — name-based identifier
            // resolution (lowerExpr's `paramSlots_` lookup, keyed on the
            // symbol NAME, not the AST node) finds the override's slots
            // because the symbol table is keyed by name and the override
            // declared a parameter of the same name as the base. The
            // emitted message names the OVERRIDE's type and member (the
            // base's prologue would name the base's), which is the surface
            // the runtime raises against. The local-clause prologue
            // (`md->contractClauses`) above has already produced its own
            // throw edges — running a SECOND throw chain here just stacks
            // additional basic blocks before the body's first statement,
            // ordering inherited-throws before local-throws (consistent
            // with §22.16's "requires clauses, then the invariant"
            // ordering — base clauses run first because they are listed
            // first on the override's logical contract surface). Skipped
            // when the override inherits nothing (the common case for
            // methods with no base `requires`).
            if (!ms->inheritedRequiresClauses.empty()) {
                emitInheritedRequiresPrologue(
                    ms,
                    ms->parent ? ms->parent->name : std::string_view{},
                    md->name);
            }
            // §22.16 (v0.240, #2941): public method entry — the class
            // invariant is evaluated AFTER `requires` clauses (the §22.16
            // ordering: "requires clauses, then the invariant") and BEFORE
            // any body execution. Restricted to PUBLIC INSTANCE methods
            // (§22.16 "The visibility boundary": non-public calls are the
            // implementation's interior where an algorithm may pass through
            // broken intermediate states; static methods are exempt per the
            // never-instrumented list).
            //
            // fix #4597 (§22.16, v0.306): the this-receiver unchecked-face
            // refinement this comment used to defer as "a follow-up" is
            // implemented — see `uncheckedFaceFor`. It is NOT an optimisation:
            // §22.16 states it normatively ("Every instrumented public member
            // compiles to a checked face … and an unchecked face"), and
            // without it the sentence two lines further on — "a clause may
            // call a `pure` public method of the same instance WITHOUT
            // RECURSION" — was simply false. `insideInvariantCheck_` is a
            // compile-time flag held while a predicate is LOWERED; it never
            // reached the emitted call, so `invariant(Ok());` over a public
            // `Ok()` self-recursed until the stack died (SIGSEGV, exit 139,
            // measured on origin/main @ cafdfc52).
            //
            // `emittingUncheckedFace_` is what makes this function emit the
            // OTHER face: same body, same `requires` prologue (§22.16
            // "evaluated on every invocation"), same `ensures` epilogue
            // ("every normal-completion path") — only the two invariant
            // instrumentation points stand down.
            const bool isPublicInstanceMethod =
                !symbol_queries::isStaticMethod(ms) &&
                ms->visibility == ast::Visibility::Public &&
                ms->parent &&
                ms->parent->kind == ast::TypeDeclKind::Class &&
                ms->name != std::string_view("Dispose");
            if (isPublicInstanceMethod && !emittingUncheckedFace_) {
                emitInvariantCheck(currentThis_, ms->parent);
            }
            // §22.16 (v0.203, #2053) Slice 4b: arm the ensures single-exit
            // epilogue before lowering the body. If armed, emitReturn
            // redirects every normal-completion path through the epilogue
            // block, which evaluates the ensures clauses and only then
            // performs the original ret. The §22.16 (v0.240, #2941) exit-
            // edge invariant check (after ensures, before ret) is wired
            // through the `invariantClass` parameter. Finalized after the
            // body is complete (below).
            //
            // §22.16 (v0.203, #2053) Slice 4b: arm the ensures single-exit
            // epilogue before lowering the body. If armed, emitReturn
            // redirects every normal-completion path through the epilogue
            // block, which evaluates the ensures clauses and only then
            // performs the original ret. The §22.16 (v0.240, #2941) exit-
            // edge invariant check (after ensures, before ret) is wired
            // through the `invariantClass` parameter. Finalized after the
            // body is complete (below).
            armEnsuresEpilogue(fn, md->contractClauses, md->returnType.get(),
                               ms->parent ? ms->parent->name
                                          : std::string_view{},
                               md->name,
                               // fix #4597 (§22.16, v0.306): the EXIT half of
                               // the face split. An unchecked face still runs
                               // its `ensures` clauses — only the invariant
                               // that follows them is suppressed, which is
                               // exactly what "no invariant evaluation at that
                               // call's entry or exit" says.
                               (isPublicInstanceMethod &&
                                !emittingUncheckedFace_)
                                   ? ms->parent : nullptr);
            // fix #5187 (§28.2 / §22.16, v0.330): the checked-disposal
            // guard. Must run AFTER captureOldOperands (so the capture stores
            // land before this block's terminator) and AFTER
            // armEnsuresEpilogue (so the ensures epilogue is wired before the
            // guard can throw). The requires prologue and invariant check are
            // already done, so throwing here is correct.
            if (checkedDisposal_ && !symbol_queries::isStaticMethod(ms) && !isMain(ms) &&
                ms->parent && ms->parent->kind == ast::TypeDeclKind::Class) {
                llvm::StructType* st = classStruct(ms->parent);
                unsigned fi = disposedFlagIndex(ms->parent);
                llvm::Value* flagAddr =
                    builder_.CreateStructGEP(st, currentThis_, fi, "cd.flag");
                llvm::Value* disposed = builder_.CreateICmpNE(
                    builder_.CreateLoad(disposedFlagTy(), flagAddr),
                    llvm::ConstantInt::get(disposedFlagTy(), 0),
                    "cd.disposed");
                emitGuardThrow(disposed, "DisposedAccessException");
            }
        }
    }

    // CG47: run every static constructor once, before the program's
    // body. The entry point Main is the single root, so calling them at
    // its start runs them before any user code (§22.7).
    // fix #529 / §22.7 (part b): after each static-ctor call, check bz_exc.
    // If the ctor threw, the ctor's own propagate block has already wrapped the
    // original exception in TypeInitializationException (see
    // emitStaticConstructorBody). emitPendingCheck then routes the wrapped
    // exception through Main's normal unwind path — if Main's body has an
    // enclosing try/catch (e.g. in a test), the TypeInitializationException
    // reaches the catch arm; otherwise it propagates to Main's propagateBB
    // (bz_unhandled_exception).
    // §22.7 / §22.13 / §24: the entry-point (Main) static-init prologue —
    // SerializationException vtable, static ctors, and static-event backing
    // sources. Factored into emitMainStaticInitPrologue so the async-Main entry
    // (emitAsyncMethod, which returns from emitFunctionBody before this point)
    // can run the same prologue before driving its state machine (#1502).
    if (isMain(ms))
        emitMainStaticInitPrologue();

    // CG30: for enum instance methods, record the enum type so that
    // `case this` arms can resolve enum constant patterns.
    const sema::TypeSymbol* savedEnumMethod = currentEnumMethod_;
    if (!symbol_queries::isStaticMethod(ms) && ms->parent &&
        ms->parent->kind == ast::TypeDeclKind::Enum)
        currentEnumMethod_ = ms->parent;
    // R36: an extension method ON an enum (`extension Color ... method ToInt()`)
    // needs the same wiring so a `case this` over the enum's constants resolves.
    // An extension method has NO parent type (functionName names it after its
    // target), so the check above misses it; consult the resolved target type.
    // Without this, enumTypeOf(this) returns null, the enum-constant arms never
    // match, patternMatches bails, and lowerCaseExpr leaves `case.end`
    // unterminated → an IR-verify failure in `bz$ext$<Enum>$<method>`.
    else if (isExtensionMethod(ms) && ms->extensionDecl &&
             ms->extensionDecl->targetType) {
        if (auto* rt = ctx_.resolvedType(*ms->extensionDecl->targetType))
            if (rt->declaration &&
                rt->declaration->kind == ast::TypeDeclKind::Enum)
                currentEnumMethod_ = rt->declaration;
    }

    // #720 / §22.13: a static method call triggers its declaring type's lazy
    // initialization before the body runs ("once initialization begins for a
    // type, all of its static fields are initialized before any of its methods
    // can run"). No-op for a type without lazy static state.
    // #917 / #918: this fires for Main too. Invoking the entry point IS the
    // first use of its declaring class, so §22.13 requires that class's static
    // fields to be initialized before Main's body runs — otherwise a static
    // field initializer with observable side effects (e.g. `static w := new
    // Widget()` whose ctor mutates another type's static state, or a `static
    // owned` field) never runs unless Main's body happens to read that class's
    // own static state. Placed at Main's body entry: an own-class static-init
    // failure wraps as TypeInitializationException and routes through Main's
    // normal unwind chain to bz_unhandled_exception, which is the spec-correct
    // outcome for an unhandled static-init failure at the entry point. (The
    // prior "skip Main so its body can catch its own init failure" behaviour
    // itself violated §22.13, since init must complete before the body runs.)
    if (symbol_queries::isStaticMethod(ms))
        emitEnsureStaticInit(ms->parent);

    bool terminated = false;
    if (ci.bodyKind == ast::MethodBodyKind::Expression && ci.exprBody) {
        // fix #8905 (§27.5 / §28.9, v0.359): open the function-body ROOT
        // dispose scope around the arrow-body lowering.
        //
        // The capture-cell pre-scan above now runs for an arrow body, so the
        // pre-scan's NON-escaping route fires for a lambda that captures a
        // parameter and does not escape — and that route registers the
        // scope-end `boxedCellFree` in `disposeStack_.back()`
        // (`consumeLastLambdaCapturedCells`). The arrow body had NO scope, so
        // that write read `.back()` of an EMPTY vector: undefined behaviour,
        // MEASURED as a `bezelc` SIGSEGV on
        //
        //     method Run1(p: int): int    => Apply(lambda() => p + 1);
        //     method Run1(p: string): int => (lambda() => p.Length)();
        //     method Show(p: int)          => Console.WriteLine(Apply(lambda() => p + 1));
        //
        // (backtrace: consumeLastLambdaCapturedCells <- lowerCallDispatch <-
        // lowerCall <- lowerExpr <- emitFunctionBody). The block-bodied twin
        // of each shape has the scope `lowerScopedBlock` opens, so the two
        // spellings must agree: same pre-scan verdict, same registration,
        // same scope-end free.
        //
        // The scope's disposals are emitted just before the return, in the
        // ReturnStmt arm's order (`emitAllDisposals(); emitReturn(...)`): the
        // returned value is computed first, then the in-scope values are
        // disposed (§28.3), then control leaves.
        disposeStack_.emplace_back();
        const std::size_t arrowBodyScopeDepth = disposeStack_.size() - 1;
        // #9543 (§22.3, v0.375): the root scope of an arrow body releases what
        // its by-value parameters took when they were bound.
        for (auto& [psym, slot] : pendingOwnedParams_)
            ownStringSlotsOf(psym, slot, /*bind=*/false);
        // fix #633 / §33.4: the same root-scope drain `lowerScopedBlock`
        // performs — Main's args-array disposal is queued in the prolog,
        // before any scope exists. Draining it here gives the array the same
        // scope-end free the block body gives it, and keeps the arrow body
        // from leaving a STALE pending disposal for a later body to pick up.
        if (pendingArgsDisposal_) {
            disposeStack_.back().push_back(std::move(*pendingArgsDisposal_));
            pendingArgsDisposal_.reset();
        }
        llvm::Value* v = nullptr;
        // fix #6325 (§15.4 *Collection literals*, v0.338): an arrow body whose
        // whole expression is a collection literal lowers against the
        // DECLARED return type. §15.4 admits "`return [1, 2, 3]` … when the
        // enclosing method's return type determines the target type", and an
        // arrow body IS that method's return — but `lowerExpr` returns null
        // for a `CollectionLiteralExpr` (it is not a general expression), so
        // `v` stayed null, `emitReturn`'s `v ? v : null` substituted a
        // zero/null return, and #2491's note printed while the caller read
        // Count 0 off the null. The statement face has carried this arm since
        // #465/#781; `lowerReturnCollectionLiteral` is that arm, now shared.
        if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(
                ci.exprBody))
            v = lowerReturnCollectionLiteral(
                cl, currentReturnTypeNode_
                        ? ctx_.resolvedType(*currentReturnTypeNode_)
                        : nullptr);
        // fix #9138 (§28.3.11 *Unbound owned temporaries*, v0.359): the arrow
        // body IS a `return <exprBody>;` — the same return position as the
        // block-bodied face (LlvmBackend_Stmts.cpp's ReturnStmt arm, which
        // hands its operand off the same way). A chain-call result the arrow
        // body RETURNS is transferred into the return slot, so the CG60 arm
        // registers no §28.3.11 disposal of its own for it.
        //
        // ONLY when the body's value IS returned. A UNIT arrow method
        // (`method Fire() => C.Make()();`, no declared return type, so `fn`
        // returns void) returns nothing: `emitReturn` drops the value, the
        // result is §28.3.11's unbound temporary ("not bound to any name, not
        // `move`d, and not returned"), and the CG60 registration is its only
        // disposal. Handing it off there leaked it on every call.
        //
        // Nor when the method returns a BORROW (`borrowReturnFns_`, set at
        // this function's entry): the caller never disposes it, so the CG60
        // registration stays the value's only disposal.
        // fix #9622 (§27.3 *Admission at a target-typed non-call position*,
        // §5.1, v0.360): the arrow body IS a `return <exprBody>;`, so a lambda
        // literal it spells is at a `return` against a declared function-typed
        // return type — the same target the ReturnStmt arm threads. See there.
        const sema::TypeRef* savedArrowLambdaTarget = expectedFunctionType_;
        const ast::LambdaExpr* savedArrowTargetLam = targetSlotLambda_;
        if (!v && currentReturnTypeNode_) {
            if (const auto* arrowLam =
                    dynamic_cast<const ast::LambdaExpr*>(ci.exprBody)) {
                if (const sema::TypeRef* rt =
                        ctx_.resolvedType(*currentReturnTypeNode_);
                    rt && rt->kind == sema::TypeRef::Kind::Function) {
                    expectedFunctionType_ = rt;
                    targetSlotLambda_ = arrowLam;
                }
            }
        }
        // fix #9864 (§28.3.11 *The return slot*, K8, v0.360): the arrow body
        // IS a `return <exprBody>;`, so its unbound temporaries are discharged
        // after the return slot's reference is taken (the mints below), not
        // when the body's lowerExpr returns — the ReturnStmt arm's hold.
        K8BoundaryHold k8ArrowHold(*this, ci.exprBody);
        requestOwningReturn(ci.exprBody);
        if (!v)
            v = (fn->getReturnType()->isVoidTy() || borrowReturnFns_.count(fn))
                    ? lowerExpr(*ci.exprBody)
                    : lowerChainCallHandedOff(ci.exprBody);
        takeOwningReturnReferences(ci.exprBody, v);
        // #9543 step F1: the body's value with its cleanup's handle.
        ManagedValue arrowMv = followManaged(ManagedValue{}, v);
        expectedFunctionType_ = savedArrowLambdaTarget;
        targetSlotLambda_ = savedArrowTargetLam;
        // CG40 / §17.12: an expression body whose whole expression diverges
        // (`=> throw E`, or any expr that branches to the unwind/propagate
        // target) has already terminated the current block — lowerExpr returns
        // a non-null poison placeholder and sets diverged_. Emitting a return
        // into the already-terminated block would give it two terminators
        // (malformed IR that crashes the optimizer). Mirror the ReturnStmt path
        // (LlvmBackend_Stmts.cpp): if diverged_, the block is already correctly
        // ended — skip emitReturn (and boxForTarget, which must not add
        // instructions to a terminated block).
        if (diverged_) {
            // The body already branched to the unwind/propagate target, and
            // that edge discharged the scope. Nothing to emit here — the
            // block is terminated, and emitting into it would give it two
            // terminators.
            while (disposeStack_.size() > arrowBodyScopeDepth)
                disposeStack_.pop_back();
            terminated = true;
        } else {
            // §8.6: box a value-typed `=> expr` result returned through an
            // Object/interface return type (so the caller's is/as/dispatch works).
            if (v && currentReturnTypeNode_) {
                v = boxForTarget(v, ctx_.resolvedType(*currentReturnTypeNode_),
                                 ci.exprBody);
                arrowMv = followManaged(arrowMv, v);
            }
            // §29.2 / §4.3 (#1310): wrap an array/user-class `=> expr` result
            // returned as IEnumerable<T> into the vtable-backed enumerator (a raw
            // array/instance returned as IEnumerable → SIGSEGV on the caller's
            // for-in / scope-end iterEnumDispose). Mirrors the ReturnStmt path.
            // #1916: ownLazyPipeline=true — a lazy pipeline `=> xs.Select(…)` is
            // drained into an OWNING enumerator the caller disposes (leak-free).
            if (v && currentReturnTypeNode_)
                v = wrapAsIEnumerableForTarget(
                    v, ctx_.resolvedType(*currentReturnTypeNode_), ci.exprBody,
                    /*ownLazyPipeline=*/true,
                    /*outWrapMade=*/nullptr,
                    /*srcOwnedByCallee=*/
                    returnSourceIsCalleeOwnedCollection(ci.exprBody));
            // #694 residue-1 / §4.6 / §28.9 / §28.3: an arrow-body (`=> expr`)
            // string-returning method must mint EXACTLY +1 just like the explicit
            // ReturnStmt path (LlvmBackend_Stmts.cpp line ~750). Without this,
            // a `=> fieldRef` or `=> param` body returns a raw borrow (rc stays 0
            // above what the caller expects), so the caller's release under-counts.
            // Mirror the ReturnStmt logic exactly: TRANSFER if `ci.exprBody` is
            // already a +1 producer or a returned-local-owns-plus-one; else RETAIN.
            //
            // fix #2262 (§28.3 / §22.3, v0.282): the arrow-body half of the
            // nullable-string return-mint (#2196 un-gated the ReturnStmt half
            // and the caller-side isUserMethodStringReturnCall recognition, but
            // missed THIS site). A `=> fieldRef` / `=> param` body whose declared
            // return type is `string?` returns a raw borrow — the caller now
            // classifies the call as a +1 producer (the +1 side of #2196) and
            // arms a scope-end release (collectStringReleaseEligible) that has
            // NO matching retain to release, so the borrow's rc drops one below
            // its true count: premature free of the field's string, then UAF on
            // the next read, or a double-free at object disposal. `bz_string_retain`
            // is null-safe (no-op on a sentinel/null), so emitting it for an
            // arrow body that returns `null` or a string literal is harmless.
            // The `isPlusOneStringProducer` / `returnedStringLocalOwnsPlusOne`
            // TRANSFER predicates already short-circuit correctly for nullable
            // returns (a `=> "a"+"b"` arrow body for a `string?` method still
            // passes the producer through without an extra retain — the producer
            // row was never gated `!nullable`).
            if (v && currentReturnTypeNode_ && v->getType()->isPointerTy()) {
                const sema::TypeRef* declRet =
                    ctx_.resolvedType(*currentReturnTypeNode_);
                if (declRet &&
                    declRet->kind == sema::TypeRef::Kind::Primitive &&
                    declRet->primitive == sema::PrimitiveType::String &&
                    !isPlusOneStringProducer(ci.exprBody) &&
                    !returnedStringLocalOwnsPlusOne(ci.exprBody))
                    refs_->emitStringRetain(v);
                // fix #8537 (§28.9 / §8.6, v0.357): the expression-bodied
                // `Object`/interface-returning twin (`F(x: string): Object
                // => x;`).
                mintObjectReturnStringRef(v, ci.exprBody, declRet);
                // fix-forward #9061 (§28.9, v0.359): a minting method's
                // expression body (`Get(): Object? => _o;`).
                mintDynFnvalReturnRef(followManaged(arrowMv, v), ci.exprBody);
            }
            // fix #8141 (§22.2 / §28.9 / §21.7, v0.355): the CLOSURE twin of
            // the string mint just above, which this face never had. §22.2:
            // "`=> expression` replaces the block" — the arrow body IS the
            // method's `return` operand, so it must mint exactly what the
            // ReturnStmt arm's "#429 (closure RETURN category)" mint
            // (LlvmBackend_Stmts.cpp) mints for `return <same expr>;`. The
            // caller cannot tell the two spellings apart:
            // `isUserMethodClosureReturnCall` classifies EVERY call to a user
            // method with a function return type as a +1 producer, so
            // `var g := h.Get();` arms a scope-end `bz_closure_release`, and
            // the chain-call site (`h.Get()(1)`, LlvmBackend_Calls2.cpp)
            // releases once after the call (fix-forward #8141: it no longer
            // infers a count from the callee's body). Without this mint
            // `=> this.Fn` / `=> this.Items[0]` handed back +0 (a bare
            // `=> param` is rejected by §28.14 before codegen), so the
            // caller's release dropped the field's ONLY reference: the
            // §28.9 runtime-managed closure was freed while its holder still
            // stored it (heap-use-after-free on the next read). Same predicate,
            // same transfer exclusions, same `currentReturnTypeNode_` key
            // (so an accessor read face, axiom A4, still mints nothing).
            if (v && currentReturnTypeNode_ && v->getType()->isPointerTy()) {
                const sema::TypeRef* declRet =
                    ctx_.resolvedType(*currentReturnTypeNode_);
                if (declRet && declRet->kind == sema::TypeRef::Kind::Function)
                    retainFnValue(followManaged(arrowMv, v));
            }
            // #843 / §7.1: an arrow body returning a nullable VALUE type must
            // wrap (and widen) the bare value into the `{i8, T}` struct, exactly
            // as the ReturnStmt path does. Without this `=> 42` for a `long?`
            // method `ret`'d a bare i32 against the nullable-struct return type
            // (IR_FAIL).
            if (v && currentReturnTypeNode_) {
                if (const sema::TypeRef* declRet =
                        ctx_.resolvedType(*currentReturnTypeNode_))
                    v = coerceReturnToNullableValue(
                        v, declRet, isUnsignedTargetExpr(*ci.exprBody),
                        /*sourceIsNullableRef=*/false,
                        ci.exprBody);  // #2925: the constant-narrowing gate
            }
            // §5.1 (#1778): a numeric arrow-body result narrower than the
            // declared return type is implicitly WIDENED (`=> 42` for a `long`
            // method, `=> 1.5f` for a `double`, `=> byte(5)` for `int`, …).
            // The ReturnStmt path (the ReturnStmt arm of `Emitter::lowerStmt`)
            // applies the
            // same coercion; the arrow path emitted the bare narrow value as the
            // `ret` operand (e.g. `ret i32` into an `i64` function) — malformed
            // IR that fails the verifier for VALID code. A no-op for ptr/struct
            // returns and for an already-matching width, so the nullable-value
            // case coerced just above is unaffected.
            // fix #2925: `coerceInitializerToSlot` for §5.1's OTHER direction —
            // `method B(): byte => 77;` and `=> K` (a `const` identifier that
            // loads its i32 slot) are well-typed under §5.1 "Constant
            // narrowing" and must `ret i8`. See the ReturnStmt site.
            if (v && ci.exprBody && !fn->getReturnType()->isVoidTy())
                v = coerceExprValueToSlot(v, fn->getReturnType(), ci.exprBody,
                                          isUnsignedTargetExpr(*ci.exprBody));
            // #2491 (twin of #2434): arrow-body (`=> expr`) return expression
            // failed to lower — emitReturn's `v ? v : null` fallback would
            // silently substitute a zero/null return. See the ReturnStmt site
            // in LlvmBackend_Stmts.cpp for the full rationale (Warning, not
            // Error, per §3/#605's permissive shapes; !hasErrors() guard).
            //
            // fix #2963 (§21.7/§4.7, v0.240): EXEMPT a unit-returning arrow
            // body. `=> s.Send(42)` in a callable with NO declared return type
            // lowered fine and has no value because that is what `Send` yields;
            // this note fired on it and claimed a degrade that never happened.
            // `arrowBodyLoweredAsUnit` is the shared predicate for this face
            // and the generic-specialization one (#2924: this message is
            // already hand-copied four times — do not make it five).
            //
            // fix #10591 (§14.1, §3.6 rule 2, v0.361): the ARROW-BODY twin
            // of #10577's RETURN-statement gate. #10577 gated the
            // `return expr;` face's #2491 report on `!emittingGenericTemplate-
            // Body_`; this is the OTHER face of the same statement — the
            // `method M(): int => expr;` spelling — and it was still
            // ungated, so the dead generic TEMPLATE's arrow body kept
            // emitting the note.
            //
            // WHY THE TEMPLATE'S DEGRADE CANNOT MATTER. A generic body's
            // UNSPECIALIZED TEMPLATE is written against the ABSTRACT type
            // parameter: `this.V[0]` on a bare `T` has no indexer to lower
            // to, so the template's arrow value ALWAYS degrades to the
            // zero/null fallback. §3.6 rule 2 evaluates every generic
            // requirement PER INSTANTIATION, at the instantiation site
            // (§14.1 *Instantiation and its site*), and the instantiation is
            // what the LIVE call binds — the specialization
            // (`buildSpecializedMethodFn`, which CLEARS this flag) or the
            // inlined instantiation with the substitution bound. What the
            // ABSTRACT body fails to lower says nothing about any
            // instantiation's result, while #2491's diagnostic exists
            // precisely to expose a lowering failure that CAN MATTER.
            //
            // MEASURED on the base (r30-c1), the issue's literal repro
            // printed exactly this one `internal:` line while the program
            // itself printed `10` and exited 0 — the SPECIALIZATION is
            // lowered correctly and is what runs; only the DEAD template's
            // copy degraded.
            //
            // THE ZERO/NULL DEGRADE IS UNCHANGED: the fallback is outside
            // this branch, so the template's arrow body still yields the
            // zero/null its dead body needs to verify. Only the REPORT is
            // suppressed, and only in the template body — the LIVE
            // specialization's own arrow body keeps its #2491 note, which is
            // reported from `buildSpecializedMethodFn`'s own copy of this
            // message (src/codegen/LlvmBackend_Calls2.cpp), where the flag is
            // already FALSE.
            //
            // ⚠ THE ONE EXCEPTION, measured rather than assumed (the same one
            // #10577 recorded): an IMPORTED generic method is NOT dead across
            // a module boundary — the importer binds the erased template
            // itself (#6907), so the template body IS the live code there. The
            // flag cannot distinguish that case (it is a fact about the
            // IMPORTING module, not about the body being emitted), so this
            // suppression also silences the template's warning in that one
            // shape; the wrong answer that shape can produce is a
            // PRE-EXISTING defect of the erased-template dispatch path (the
            // importer calls the ERASED TEMPLATE — #7261; and #2477's note on
            // the same path), NOT of this site.
            //
            // ⚠ AND THE EXCEPTION IS WIDER THAN "IMPORTED" — MEASURED while
            // landing this fix, and filed as #10617: a METHOD-LEVEL generic
            // of a NON-generic class, called with an INFERRED type argument
            // (`class C { public method Get<T>(x: T): int => x[0]; }` +
            // `c.Get(1)`), binds the ERASED TEMPLATE in the SAME module too
            // — the IR shows `bz$M.C$Main` calling `bz$M.C$Get` (whose `T`
            // parameter is the `i32` placeholder) with NO clone built at all,
            // so the template's degraded value IS the program's result. The
            // flag cannot see that either (it is a fact about the CALL SITE's
            // type-argument inference, not about the body being emitted), so
            // this suppression silences the only note about a LIVE degrade
            // there. The BLOCK-bodied twin of the same program DOES build a
            // clone (`C$Get$spec`), so #10577's RETURN-path gate keeps its
            // live copy's note — the loss is SPECIFIC to this ARROW face,
            // where no clone is built. The right fix for that shape belongs to
            // the erased-template dispatch path (#7261's family; #10617), NOT
            // to this gate: the generic-CLASS shape this gate silences really
            // is dead code, and its silence is correct.
            if (ci.exprBody && !v && !ctx_.diagnostics().hasErrors() &&
                !arrowBodyLoweredAsUnit(ci.exprBody, ci.returnType) &&
                !emittingGenericTemplateBody_) {
                ctx_.diagnostics().report(
                    Severity::Warning, ci.exprBody->span.begin,
                    "internal: return-value expression failed to lower to a "
                    "value (degraded to a zero/null return value) — #2491");
            }
            // fix #8905 (§27.5 / §28.9, v0.359): dispose the root scope
            // opened above, THEN return — the ReturnStmt arm's order, so the
            // returned value reflects pre-disposal state (§28.3). The scopes
            // are discharged innermost-first, exactly as `lowerScopedBlock`
            // discharges its own.
            // fix #10481 (§28.9 / §15.1, v0.361): the arrow-body face of the
            // ReturnStmt arm's call (LlvmBackend_Stmts.cpp).
            if (!diverged_)
                retainReturnedSlotsIdenticalToStringParams(ci.exprBody, v);
            flushHeldK8RecvTemps();  // fix #9864: the body's K8 boundary
            while (disposeStack_.size() > arrowBodyScopeDepth) {
                emitDisposals(disposeStack_.back());
                disposeStack_.pop_back();
            }
            terminated = emitReturn(fn, v);
        }
    } else if (ci.bodyKind == ast::MethodBodyKind::Block) {
        terminated = lowerScopedBlock(*ci.stmts);
    }
    if (!terminated) emitImplicitReturn(fn);
    // §22.16 (v0.203, #2053) Slice 4b: if the ensures epilogue was armed,
    // finalize it now — populate the epilogue block (evaluating the clauses
    // over the result temp + frame state) and emit the original ret. Any
    // normal-completion path the body reached (explicit return, fall-through,
    // expression-body completion) was redirected to the epilogue block by
    // emitReturn; we emit the epilogue AFTER the body's terminator so the
    // epilogue block is the last block in the function and the body's
    // scope-end work (the §28.3 dispose registrations) was already collected
    // during lowering.
    finalizeEnsuresEpilogue();
    // fix #9377 (§30.13, v0.359, ruling B): a sync Main releases the main domain's claim
    // for good when it returns — after its scope-end disposals, which already
    // ran before each `ret`. Placed on the finished body so every return path
    // (explicit return, fall-through, the ensures epilogue) is covered.
    if (isMain(ms)) {
        auto* exitFn = runtime_.declare("bz_startup_claim_exit",
                                        llvm::Type::getVoidTy(llvm_), {});
        std::vector<llvm::ReturnInst*> rets;
        for (llvm::BasicBlock& bb : *fn)
            if (auto* ret = llvm::dyn_cast_or_null<llvm::ReturnInst>(
                    terminatorOrNull(&bb)))
                rets.push_back(ret);
        for (llvm::ReturnInst* ret : rets) {
            llvm::IRBuilder<> b(ret);
            b.CreateCall(exitFn, {});
        }
    }
    currentEnumMethod_ = savedEnumMethod;
}


void Emitter::emitStaticConstructorBody(sema::ConstructorSymbol* cs,
                               const sema::TypeSymbol* type,
                               llvm::Function* fn) {
    // cs may be null (synthesized field-init-only function); in that case
    // there is no user-written ConstructorDecl body to lower.
    const ast::ConstructorDecl* cd = nullptr;
    if (cs) {
        cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl);
        if (!cd) return;  // malformed AST — nothing to emit
    }

    currentFn_ = fn;
    currentReturnTypeNode_ = nullptr;  // ctors return void
    currentThis_ = nullptr;
    locals_.clear();
    paramSlots_.clear();
    refParams_.clear();
    outOwnedRecipients_.clear();  // §28.11 / #889: per-body out-owned recipients
    disposeStack_.clear();
    loopStack_.clear(); finallyStack_.clear();
    propagateBB_ = nullptr;
    unwindTarget_ = nullptr;
    currentCaughtExc_ = nullptr;
    currentCaughtName_ = {};
    unwindScopeDepth_ = 0;
    // fix-forward #6753 (§8.5 / §18.5, v0.340): the `Object`-local narrowing
    // scans THIS static-constructor body; the synthesized field-init-only
    // function (no `cd`) has no user body and declines.
    setOpaqueSlotScanRoot(cd ? &cd->body : nullptr, nullptr);

    // fix #6766 (§22.12 / §27.5 / §28.9, v0.359): the closure-local analysis
    // for the STATIC constructor body — the same gap emitConstructorBody had
    // (see the comment there): no closure token was pinned, so a lambda-valued
    // local's closure was never released (MEASURED 80 B / 3 allocations for
    // the one run of `static constructor() var f := lambda() => ...; f();`).
    // The synthesized field-init-only function (no `cd`) has no user body, so
    // its sets are only cleared and the tokens pinned to it (inert).
    closureReleaseEligible_.clear();
    closureLocalCapturedCell_.clear();
    closureLocalCapturedCellReassigned_.clear();
    closureLocalCallCounts_.clear();
    closureLocalCandidates_.clear();
    closureBorrowAll_.clear();
    closureBorrowRetainEligible_.clear();
    closureReleaseEligibleFn_ = fn;
    boxCaptureLocals_.clear();
    singleCaptureLocals_.clear();
    assignedCaptureVars_.clear();
    returnedCaptureVars_.clear();
    definitelyEscapingLambdas_.clear();
    boxCaptureLocalsFn_ = fn;
    cellFreeEligible_.clear();
    unwindUnsafeCellFree_.clear();
    sharedCellEnvdtorFreeOwner_.clear();
    cellFreeEligibleFn_ = fn;
    if (cd) {
        collectCapturedCellClosureLocals(cd->body);
        collectClosureReleaseEligible(cd->body);
        collectBoxCaptureLocals(cd->body, /*analysesStrings=*/false);
        collectDefinitelyEscapingLambdas(cd->body);
        // Must run AFTER collectClosureReleaseEligible (uses its result).
        collectCellFreeEligible(cd->body);
    }

    // fix #529 / §22.7 (part a): establish the entry block FIRST so that
    // builder_ has a valid insert point, then pre-seed propagateBB_ with a
    // custom block that wraps the escaping exception in TypeInitializationException
    // before returning to the caller.
    //
    // Any uncaught exception inside the static-ctor body eventually branches to
    // propagateBB().  The lazy propagateBB() would produce a plain `ret void`
    // for a non-main void function, leaving bz_exc pointing at the ORIGINAL
    // exception.  By pre-seeding propagateBB_ we intercept every uncaught-
    // exception exit and:
    //   1. Load bz_exc (the original exception that escaped the ctor).
    //   2. Allocate a TypeInitializationException (kExcObjSize / 48 bytes —
    //      the uniform built-in exception block, §31.4; #1033 requires the
    //      full size so the disposer's ParamName@32 read stays in bounds):
    //        [offset  0] vtable ptr    — identifies the type at runtime
    //        [offset  8] message ptr   — null (calloc zeroes it; §31.4)
    //        [offset 16] InnerException — the original exception (§22.7)
    //   3. Store the wrapped exception back into bz_exc.
    //   4. Return void — the caller's emitPendingCheck (in Main's prologue,
    //      fix #529 part b) observes the non-null bz_exc and routes the
    //      TypeInitializationException through Main's normal unwind path,
    //      reaching a catch arm if one is in scope.
    //
    // An exception that IS caught inside the static-ctor body (via try/catch)
    // never reaches propagateBB_ — lowerTry handles it before the propagate
    // branch; the ctor then returns normally (ret void with bz_exc == null).
    //
    // NOTE (#1033): the TypeInitializationException disposer is bz$exDisposeMsg
    // (built-in exceptions share it), which releases Message@8 / ParamName@32
    // (both null for a TIE → no-op) and does NOT recurse into InnerException@16;
    // the inner object is therefore not freed at program exit when the exception
    // is not caught. This is an acceptable simplification for the process-exit
    // path; tracked as a follow-on to issue #529.
    auto* entryBB = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entryBB);

    // Pre-seed propagateBB_ before lowering the body so that every throw inside
    // the body (direct throw or emitPendingCheck on a nested call) reaches the
    // wrapping block.
    propagateBB_ = llvm::BasicBlock::Create(llvm_, "sinit.propagate", fn);
    {
        // Temporarily switch to the propagate block to emit its body.
        auto* savedInsert = builder_.GetInsertBlock();
        builder_.SetInsertPoint(propagateBB_);
        llvm::Value* origExc = builder_.CreateLoad(ptrTy(), emitExcSlot());
        auto vit = builtinVtable_.find("TypeInitializationException");
        if (vit != builtinVtable_.end()) {
            auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
            // #1553 / §22.7 (v0.181): if the escaping exception is ITSELF a
            // TypeInitializationException — the §22.13 cycle backstop synthesizes
            // one, and a nested static init may have already wrapped — it is
            // cached DIRECTLY, not wrapped again. Compare its vtable (offset 0)
            // with the TIE vtable; on a match, leave bz_exc unchanged. A null
            // exc (defensive; propagate is only reached with a pending exc) also
            // needs no wrapping.
            auto* retBB     = llvm::BasicBlock::Create(llvm_, "sinit.prop.ret",  fn);
            auto* notNullBB = llvm::BasicBlock::Create(llvm_, "sinit.prop.nn",   fn);
            auto* wrapBB    = llvm::BasicBlock::Create(llvm_, "sinit.prop.wrap", fn);
            llvm::Value* isNull = builder_.CreateICmpEQ(
                origExc, llvm::ConstantPointerNull::get(ptrTy()));
            builder_.CreateCondBr(isNull, retBB, notNullBB);

            builder_.SetInsertPoint(notNullBB);
            llvm::Value* vt = builder_.CreateLoad(ptrTy(), origExc);  // vtable@0
            llvm::Value* isTie = builder_.CreateICmpEQ(vt, vit->second);
            builder_.CreateCondBr(isTie, retBB, wrapBB);

            builder_.SetInsertPoint(wrapBB);
            llvm::Value* tie = builder_.CreateCall(
                callocFn(),
                {builder_.getInt64(1), builder_.getInt64(kExcObjSize)});
            // vtable at offset 0
            builder_.CreateStore(vit->second, tie);
            // message at offset 8: null (calloc zeroed it)
            // InnerException at offset 16 (kExcInnerOffset)
            llvm::Value* innerSlot =
                builder_.CreateGEP(i8Ty, tie, builder_.getInt64(kExcInnerOffset));
            builder_.CreateStore(origExc, innerSlot);
            builder_.CreateStore(tie, emitExcSlot());
            builder_.CreateBr(retBB);

            builder_.SetInsertPoint(retBB);
            builder_.CreateRetVoid();
        } else {
            builder_.CreateRetVoid();
        }
        builder_.SetInsertPoint(savedInsert);
    }

    // fix #582 / §22.13: emit runtime stores for every non-constant static
    // field initializer of `type`, in textual declaration order.  This runs
    // BEFORE the user-written constructor body (if any), satisfying §22.13:
    // "Within a single type, static fields are initialized in textual
    // declaration order" and "the static constructor … runs after all static
    // field initializers complete."
    //
    // fix #7647 / §22.12 rule 1 / §22.13 (v0.361): the stores belong to the
    // SYNTHESIZED sfinit function ALONE (`cs == null`).  A type that declares
    // BOTH a static field initializer and a `static constructor` used to get
    // them TWICE — once in the sfinit and again as this function's preamble —
    // and `emitEnsureInitFns` calls the sfinit and THEN the cctor, so the
    // field initializer ran twice for one type: §22.12 rule 1 ("a type's
    // static initializer runs exactly once process-wide") admits one run, and
    // §22.13's "the constructor body runs after all field initializers have
    // completed" is satisfied by the ensureinit's sfinit-then-cctor order, not
    // by a second copy of the stores inside the cctor.  MEASURED on the base
    // (r30-c1): a class with `static readonly A: int := Helper.Next();` (the
    // initializer prints) and a `static constructor` printed "init" twice;
    // with the stores in the sfinit alone it prints once.
    //
    // The `cs == null` arm is the sfinit — the whole of its body.  The
    // user-written cctor (`cs != null`) now carries ONLY the user's body
    // (lowerScopedBlock(cd->body) below); the field initializers it needs
    // already ran, in the sfinit, ahead of it.
    //
    // Only non-constant initializers are emitted here; constant initializers
    // (int/bool/float/string literals) are already encoded as the global's
    // LLVM initializer by constInitFor, so they need no runtime store.
    if (!cs && type) {
        for (const sema::Symbol* m : type->members) {
            // fix #3749 (§23.1 / §22.13, v0.286): a static auto-property's
            // NON-constant inline initializer (`static readonly property X:
            // int := calc();`) now gets the same runtime-store treatment as a
            // static field's, in the SAME textual-order walk over
            // `type->members` — so a property declared between two static
            // fields runs at the right point relative to both, per §22.13
            // "within a single type, static fields are initialized in textual
            // declaration order" (§23.1: the auto-property's backing field is
            // assigned "in the declaring type's own static initialization",
            // the same phase this loop implements for fields). The CONSTANT
            // case (the common form, `:= 42`) is unaffected — it is still
            // baked straight into the global's LLVM initializer by
            // declareStatics's constInitForExpr call (#1146) and needs no
            // runtime store here; this arm only fires for the non-foldable
            // shape (a method call / static-member reference) that #3749
            // measured as silently never running at all, even single-module.
            //
            // §23.1 note: `owned` "applies only to fields" (not to properties
            // or other members), so — unlike the FieldSymbol arm below —
            // there is no atexit disposal registration to emit here: a static
            // auto-property can never be `owned`. Nor is there a collection-
            // literal / inline-array shape to materialize: §22.12 rule 2
            // forms (iii)/(iv) both restrict the inline-array and owning-
            // inline-array mutable-static admissions to "fields only", so a
            // static auto-property's declared type is never an inline array.
            // A GENERIC type's static auto-property is a separate, unfiled
            // gap: this arm still runs for the (unreachable at runtime)
            // TEMPLATE-level global, mirroring the field path's own
            // "template-level store … handles the (unreachable) template
            // path" comment below, but the PER-INSTANTIATION carriage that
            // #709/#1513 built for fields (genericInstStaticGlobals_ /
            // genericInstSfinitFn) has no property analogue — filed
            // separately rather than attempted here.
            if (auto* ps = dynamic_cast<const sema::PropertySymbol*>(m)) {
                if (!isStaticAutoProperty(ps)) continue;
                // SEAM-ACCESSOR: `type->members` here (like the FieldSymbol
                // arm below) is always a LOCAL type's member list — this
                // function's only callers build `type` from `ctx_.symbols()`
                // (staticCtors_ / sfinitFnOf_ / cctorFnOf_, all populated
                // above from the local-only declareFunctions() walk), never
                // from an imported symbol, so `ps->decl` is never null here.
                // #3152
                auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
                if (!pd || !pd->autoInitializer) continue;
                const ast::Expr* pInitExpr = pd->autoInitializer.get();
                // Mirrors needsRuntimeFieldInit's gate: a static
                // auto-property bakes ANY constant-literal initializer
                // unconditionally (declareStatics), regardless of
                // `readonly` — unlike a field, which bakes only a readonly
                // one (isBakedStaticFieldInit) — so the skip test here is
                // the bare constant-literal predicate, not the field rule.
                //
                // fix #10777 (§8.6 / §22.13, v0.362): the recorded bake
                // decision replaces the bare predicate: a literal that does not
                // fold into the slot's own type (a boxed value at an `Object`
                // slot — §8.6's runtime allocation) is stored at runtime.
                if (staticInitBaked(ps)) continue;
                auto pGvIt = staticGlobals_.find(ps);
                if (pGvIt == staticGlobals_.end()) continue;  // no backing global
                llvm::Value* pVal = lowerExpr(*pInitExpr);
                if (!pVal) {
                    // #1386-style ICE, mirroring the field arm below.
                    ctx_.diagnostics().report(
                        Severity::Error, pInitExpr->span.begin,
                        "internal: lowerExpr returned null for static "
                        "auto-property initializer — #1386");
                    continue;
                }
                // fix #2903-style coercion (§5.1 / §7.2 / §22.13 / §23.1):
                // the same numeric-direction + tagged-nullable-slot wrap the
                // field runtime-store path applies below, so a non-foldable
                // initializer of a narrow or nullable type stores correctly
                // rather than zero-filled bits or an unwrapped payload.
                const sema::TypeRef* pRt =
                    pd->type ? ctx_.resolvedType(*pd->type) : nullptr;
                // fix #10777 (§8.6 / §22.13, v0.362): §8.6's BOXING — the
                // helper every sibling path uses; a no-op unless the slot is
                // an `Object` / interface one.
                pVal = boxForTarget(pVal, pRt, pInitExpr);
                pVal = coerceInitializerToSlot(pVal, pGvIt->second->getValueType(),
                                               isUnsignedTargetExpr(*pInitExpr));
                if (pRt && isNullableValueTy(pRt))
                    pVal = coerceReturnToNullableValue(
                        pVal, pRt, isUnsignedTargetExpr(*pInitExpr));
                builder_.CreateStore(pVal, pGvIt->second);
                // fix #3774 (§22.13 / §23.1, v0.286): advance the owning type's
                // init-progress past this auto-property's slot, exactly as the
                // FieldSymbol arm below does for a field. Without this the
                // property arm stored its value but left progress where the
                // preceding field slot put it, so every later static — property
                // OR field — kept testing as "assigned" and the partial-state
                // read guard never fired on a forward reference through one.
                {
                    auto pPgIt = initProgressGV_.find(type);
                    int pSlotIdx = staticInitSlotIndex(ps);
                    if (pPgIt != initProgressGV_.end() && pSlotIdx >= 0)
                        builder_.CreateStore(
                            llvm::ConstantInt::get(i32(),
                                static_cast<uint64_t>(pSlotIdx) + 1),
                            pPgIt->second);
                }
                continue;
            }
            auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
            if (!fs || !isStaticField(fs)) continue;
            auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
            if (!fd || !fd->initializer) continue;
            const ast::Expr* initExpr = fd->initializer.get();
            // #1309 / §22.13: skip only the BAKED initializers (readonly
            // literal) — constInitFor already encoded those as the global's LLVM
            // initializer, so they need no runtime store. A MUTABLE static's
            // literal initializer is NOT baked; it is stored here in textual
            // order so a forward reference to it from an earlier initializer hits
            // the partial-state guard instead of silently reading a compile-time
            // value.
            //
            // fix #10777 (§8.6 / §22.13, v0.362): the recorded bake decision
            // (declareStatics) — a literal that does not fold into the slot's
            // own type (a boxed value at an `Object` slot) is NOT baked and is
            // stored here, boxed per §8.6.
            if (staticInitBaked(fs)) continue;
            // Non-constant initializer: evaluate it and store into the global.
            auto gvIt = staticGlobals_.find(fs);
            if (gvIt == staticGlobals_.end()) continue;  // no backing global
            // #1553 / §22.13 (v0.181): after this field's initializer store lands,
            // advance the owning type's init-progress to (this field's index + 1),
            // so a re-entrant read of a later (not-yet-stored) static observes it
            // as unassigned and the partial-state guard raises. `bumpProgress` is
            // emitted on every store path (inline-array early-continue included).
            auto pgIt = initProgressGV_.find(type);
            int fieldIdx = staticFieldInitIndex(fs);
            auto bumpProgress = [&]() {
                if (pgIt != initProgressGV_.end() && fieldIdx >= 0)
                    builder_.CreateStore(
                        llvm::ConstantInt::get(i32(),
                            static_cast<uint64_t>(fieldIdx) + 1),
                        pgIt->second);
            };
            llvm::Value* val = nullptr;
            // R40 / #743 / §15.4: a COLLECTION-LITERAL static initializer
            // (`static All: Array<T> := [a, b, c]`, or a dict literal) — lowerExpr
            // returns null for a CollectionLiteralExpr, so without this the store
            // was skipped and the static global stayed null → null deref on first
            // access (`Type.All.Length` → SIGSEGV). Materialize the heap collection
            // against the field's declared type, exactly as the instance-field and
            // local-decl init paths do (materializeHeapCollectionLiteral also
            // delegates an empty `[]` with a dict target to the dict materializer).
            if (auto* cl =
                    dynamic_cast<const ast::CollectionLiteralExpr*>(initExpr)) {
                const sema::TypeRef* fty =
                    fd->type ? ctx_.resolvedType(*fd->type) : nullptr;
                if (fty)
                    val = cl->isDict ? materializeHeapDictLiteral(cl, fty)
                                     : materializeHeapCollectionLiteral(cl, fty);
            }
            // §15.1 (#1098): an INLINE-ARRAY static field
            // (`static _arr: [N]T := [a, b, c]`). The backing global is an
            // `[N x T]` aggregate; the heap-materialize above returns null for a
            // non-heap inline array and lowerExpr returns null for a
            // CollectionLiteralExpr, so the literal was dropped and the static
            // array stayed zero. Store each element into the global, mirroring
            // the local inline-array init path (lowerLocalDecl §15.1).
            if (!val) {
                auto* cl =
                    dynamic_cast<const ast::CollectionLiteralExpr*>(initExpr);
                auto* arrTy = llvm::dyn_cast<llvm::ArrayType>(
                    gvIt->second->getValueType());
                if (cl && !cl->isDict && !cl->elements.empty() && arrTy) {
                    llvm::Type* elemTy = arrTy->getElementType();
                    // §22.13 (#1212): detect [N owned]T fields so each stored
                    // slot can be registered for atexit disposal below.
                    const sema::TypeRef* ft =
                        fd->type ? ctx_.resolvedType(*fd->type) : nullptr;
                    // fix #4467 (§8.6 / §15.1, v0.298 — 3rd sibling of #4335
                    // local-decl-init / #4427 instance-field-auto-property /
                    // #4317 IndexExpr/whole-array/return): box a value-typed
                    // (record) element into its box representation before the
                    // store below. `ft` is the field's resolved TypeRef; for
                    // an `[N]IHolder`-typed static field this resolves to the
                    // `InlineArray` TypeRef whose `arrayElement` is the
                    // interface `IHolder` — exactly the `elemSemaTy`
                    // boxForTarget needs to classify an interface target.
                    // `ft == nullptr` is the safe no-op per boxForTarget's own
                    // guard (returns v unchanged on a null declTy), AND an
                    // inferred array type could not have deduced an interface
                    // element from a `new RecHolder(...)` first element in
                    // the first place, so the only case that matters (the
                    // declared-element-type case) is covered. boxForTarget
                    // is a no-op for a CLASS element (already a bare pointer,
                    // isBoxableValueType false) and for any non-
                    // Object/interface element type, so every already-working
                    // shape is unaffected.
                    const sema::TypeRef* elemSemaTy =
                        (ft && ft->kind == sema::TypeRef::Kind::InlineArray)
                            ? ft->arrayElement
                            : nullptr;
                    bool isOwnedInlineArr =
                        ft && ft->kind == sema::TypeRef::Kind::InlineArray &&
                        ft->arrayOwned;
                    llvm::Function* regFn = nullptr;
                    if (isOwnedInlineArr)
                        regFn = runtime_.declare("bz_register_static_owned",
                                                 llvm::Type::getVoidTy(llvm_),
                                                 {ptrTy(), ptrTy()->getPointerTo()});
                    for (std::size_t i = 0; i < cl->elements.size(); ++i) {
                        if (!cl->elements[i]) continue;
                        llvm::Value* ev = lowerCollectionElementAtTargetType(
                            *cl->elements[i], elemSemaTy);
                        if (!ev) {
                            // fix #3712 (§3.2 / §15.1 / §17.11, v0.286): a
                            // UNIT-typed element is not a lowering failure —
                            // see lowerCollectionLiteralElementOrUnitNull
                            // (hoisted from fix #3528's local-decl guard).
                            ev = lowerCollectionLiteralElementOrUnitNull(
                                *cl->elements[i], elemTy);
                            if (!ev) {
                                // #1386: ICE — lowerExpr returned null for a
                                // static field inline-array initializer element.
                                ctx_.diagnostics().report(
                                    Severity::Error,
                                    cl->elements[i]->span.begin,
                                    "internal: lowerExpr returned null for "
                                    "static field inline-array initializer "
                                    "element — #1386");
                                continue;
                            }
                        }
                        // fix #4467 (§8.6 / §15.1): see block comment above.
                        ev = boxForTarget(ev, elemSemaTy,
                                          cl->elements[i].get());
                        // fix #10761 (§5.1 / §15.4 / §15.1, v0.361): the ONE element conversion
                        // (see lowerLocalDecl's inline-array literal arm, #10620).
                        ev = inlineArraySlotValue(ev, elemSemaTy,
                                                             cl->elements[i].get());
                        if (ev->getType() != elemTy &&
                            ev->getType()->isIntegerTy() &&
                            elemTy->isIntegerTy()) {
                            unsigned eb = ev->getType()->getIntegerBitWidth();
                            unsigned db = elemTy->getIntegerBitWidth();
                            ev = db > eb ? builder_.CreateSExt(ev, elemTy)
                                         : builder_.CreateTrunc(ev, elemTy);
                        }
                        llvm::Value* gep = builder_.CreateGEP(
                            arrTy, gvIt->second,
                            {builder_.getInt32(0),
                             builder_.getInt32(static_cast<unsigned>(i))});
                        builder_.CreateStore(coerceToNullableSlot(elemTy, ev),
                                             gep);
                        // §22.13 (#1212): register each owned slot for atexit
                        // disposal (reverse init order). Only class-typed slots
                        // have a vtable and a bz_register_static_owned call.
                        if (regFn && ev->getType()->isPointerTy()) {
                            // #5472: pass slot address. Phase A of bz_dispose_static_owned's
                            // two-phase drain nulls it BEFORE Phase B frees.
                            auto* slotAddr = builder_.CreatePointerCast(
                                gep, ptrTy()->getPointerTo());
                            builder_.CreateCall(regFn, {ev, slotAddr});
                        }
                    }
                    bumpProgress();  // #1553: inline-array field now assigned
                    continue;  // inline-array literal stored element-wise
                }
            }
            if (!val) val = lowerExpr(*initExpr);
            if (!val) {
                // #1386: ICE — lowerExpr returned null for a static field
                // initializer; the expression kind is not yet handled by codegen.
                ctx_.diagnostics().report(
                    Severity::Error, initExpr->span.begin,
                    "internal: lowerExpr returned null for static field "
                    "initializer — #1386");
                continue;
            }
            // fix #2903 (§5.1 / §7.2 / §22.13 / §23.1, v0.240): the runtime
            // (textual-order) store for a NON-baked static — a mutable static,
            // or a readonly one whose initializer is not a foldable literal —
            // had NEITHER of §5.1's numeric directions NOR §7.2's tagged-slot
            // wrap, while the readonly BAKED path (constInitForExpr) and the
            // instance-field path (emitInstanceInit) have both. Measured on
            // c7404bf: `static _ml: long := -42;` read 4294967254 (the i32 bits
            // zero-filled into the i64 global), `static _mq: byte? := 200;` read
            // `null`, and `static _mn: sbyte := -1;` wrote 4 bytes over its
            // 1-byte global. Same two lines, same order, as the instance site.
            {
                const sema::TypeRef* fRt =
                    fd->type ? ctx_.resolvedType(*fd->type) : nullptr;
                // fix #10777 (§8.6 / §22.13, v0.362): §8.6's BOXING — the
                // helper every sibling path uses (the instance-field
                // initializer path calls boxForTarget with the field's own
                // declared type; the local-decl, assignment, call-argument and
                // return paths call it with theirs).  It is a no-op unless the
                // slot is an `Object` / interface one, so every other shape
                // here is untouched; for such a slot it converts a value-typed
                // initializer into its box (the shape #10777 names) and a
                // function value into its object view (fix #5978 — the
                // conversion fnValForObjectTarget made on its own).
                val = boxForTarget(val, fRt, initExpr);
                val = coerceInitializerToSlot(val, gvIt->second->getValueType(),
                                              isUnsignedTargetExpr(*initExpr));
                if (fRt && isNullableValueTy(fRt))
                    val = coerceReturnToNullableValue(
                        val, fRt, isUnsignedTargetExpr(*initExpr));
            }
            builder_.CreateStore(val, gvIt->second);
            bumpProgress();  // #1553 / §22.13: this field is now assigned
            // §22.13 (#1212): a static OWNED class/interface field is disposed
            // at program exit in reverse init order (bz_dispose_static_owned,
            // installed via atexit on first registration).  Register the value
            // right after the store so the atexit handler holds a fully-
            // initialized pointer.  Only owned class/interface fields have a
            // vtable Dispose; collections, Shared/Weak, and Subscription fields
            // have separate runtime free paths and are excluded by the predicate.
            if (isOwnedReferenceField(fs) || isOwnedBuiltinExceptionField(fs)) {
                // #5472: pass slot address. Phase A of bz_dispose_static_owned's
                // two-phase drain nulls it BEFORE Phase B frees, breaking external
                // reachability so a skipped disposal is a direct leak and visible to LSan.
                auto* regFn = runtime_.declare("bz_register_static_owned",
                                               llvm::Type::getVoidTy(llvm_),
                                               {ptrTy(), ptrTy()->getPointerTo()});
                auto* slotAddr = builder_.CreatePointerCast(
                    gvIt->second, ptrTy()->getPointerTo());
                builder_.CreateCall(regFn, {val, slotAddr});
            }
            // fix #709 / §22.12: also store into every per-instantiation global
            // for this field that was created lazily by staticFieldGlobal().
            // Per-instantiation globals are created on FIRST ACCESS (method body
            // emission, which precedes static-ctor body emission in emitModule),
            // so by the time we arrive here, genericInstStaticGlobals_ already
            // contains all instantiations referenced in this compilation unit.
            // The template-level store above handles the (unreachable) template
            // path; every concrete instantiation needs its own runtime store.
            // fix #5884: an instantiation whose OWN once-guarded sfinit already
            // stores this field stands down — see the skip below, which this
            // loop's original "every concrete instantiation needs its own
            // runtime store" wording predates.
            // Note: this only covers T-independent initializers — expressions
            // that depend on T would need per-instantiation emit, which requires
            // larger machinery tracked separately.  The getValueType() guard
            // keeps that "unchanged behavior" literally true: if a field's TYPE
            // depends on T (e.g. `static x: T`), its per-instantiation globals
            // have differing LLVM types, so storing this single (placeholder-
            // typed) val would emit malformed IR — skip those, leaving them as
            // before rather than miscompiling.
            for (auto& [key, instGV] : genericInstStaticGlobals_) {
                if (key.first != static_cast<const sema::Symbol*>(fs)) continue;
                // fix #5884 (§22.12 rule 1 / §22.13, v0.334): stand down for a
                // cell this instantiation's OWN once-guarded sfinit already
                // initialized. #1513 gave every instantiation its own
                // LinkOnceODR ensureinit+sfinit pair, so from then on TWO
                // independent once-guards write the same per-instantiation
                // cell — this per-TYPE one and that per-instantiation one —
                // and §22.12 rule 1 ("a type's static initializer runs exactly
                // once process-wide") has no room for both. Measured (#5884) on
                // `class B<T> { static _c: int := 0; virtual VBump() ... }`,
                // `class D<T>: B<T>`, a `D<string>` upcast to `B<string>` and a
                // later direct `new B<string>()`: the per-instantiation
                // `bz$M.B$string$sfinit` ran at the first `VBump` (state 0->2),
                // and this per-TYPE `bz$B$sfinit` ran afterwards at the `new`,
                // re-storing the `:= 0` initializer over a live cell — so
                // `k.VBump()` returned 10 instead of 30 and the following
                // `B<string>._c` read agreed with the clobbered cell. No
                // diagnostic at any severity; exit code 0 throughout.
                //
                // The skip is keyed on the field ACTUALLY stored (not merely on
                // the instantiation having an sfinit), so the shapes
                // genericInstSfinitFn deliberately declines — collection-literal
                // and inline-array initializers — keep this loop as their only
                // writer, exactly as before this fix.
                {
                    // The key is read off the GLOBAL's own owner record rather
                    // than re-derived from `type` here — getOrCreateGenericInstStaticGlobal
                    // recorded exactly the (TypeSymbol*, typeArgMangle) pair
                    // genericInstSfinitFn is keyed by, so this cannot drift on
                    // symbol identity the way a re-derivation could.
                    auto gk = genericInstGlobalKeyOf_.find(instGV);
                    if (gk == genericInstGlobalKeyOf_.end()) {
                        // no owner record => no per-instantiation sfinit => this
                        // loop is the only writer, unchanged behaviour.
                    } else {
                        auto owned = genericInstSfinitStored_.find(gk->second);
                        if (owned != genericInstSfinitStored_.end() &&
                            owned->second.count(
                                static_cast<const sema::Symbol*>(fs)))
                            continue;
                    }
                }
                if (instGV->getValueType() == val->getType())
                    builder_.CreateStore(val, instGV);
            }
        }
    }

    // Lower the user-written static constructor body (cs != null).
    if (cd) {
        if (!lowerScopedBlock(cd->body)) builder_.CreateRetVoid();
    } else {
        builder_.CreateRetVoid();
    }
}


// #720 / #796 / §22.13 / §22.7 / #1391: build the per-type lazy-init function
// `bz$<T>$ensureinit` for every type that has static state (an sfinit and/or a
// cctor) — non-generic (#720) and generic (#796).
// The function runs that type's initializer exactly once PROCESS-WIDE (§22.12
// rule 1), guarded by a per-type state global (0=uninit, 1=in-progress,
// 2=done, 3=failed):
//   * done      → return immediately (atomic ACQUIRE load/observation, #1391 —
//                 synchronizes-with the RELEASE store below so every static
//                 field write is visible, not just the state byte itself).
//   * in-progress, SAME thread as the owner → return immediately (a re-entrant
//                   access during this type's own init sees its partially-
//                   initialized state, per §22.13 textual order; this also
//                   prevents unbounded recursion and keeps the compile-time/
//                   runtime cycle backstop, StaticInitCycles.cpp +
//                   emitStaticPartialReadGuard, deadlock-free — see the
//                   chksame block below).
//   * in-progress, a DIFFERENT (cross-domain) thread → BLOCK until that
//                   thread's init completes or fails (§22.12 rule 1's second
//                   clause, #1391) via bz_static_init_wait
//                   (bezel_runtime_concurrency.cpp), then re-check and route
//                   into the done/failed handling below (see the crosswait
//                   block below). A genuine cross-domain init CYCLE that the
//                   compile-time detector cannot see deadlocks here — §22.13's
//                   own text accepts this bound explicitly ("no cross-domain
//                   waits-for detection is promised").
//   * failed    → re-raise the saved TypeInitializationException (§22.7).
//   * uninit    → CAS to in-progress (0->1, AcquireRelease/Acquire, #1391);
//                 the CAS winner runs sfinit then cctor; if either leaves a
//                 pending exception (already wrapped in TypeInitializationException
//                 by emitStaticConstructorBody), save it, mark failed (atomic
//                 RELEASE store, #1391), and leave it pending for the caller's
//                 emitPendingCheck to route. Otherwise mark done (atomic
//                 RELEASE store, #1391).
// For a GENERIC type the guard is per-TYPE: the single sfinit initializes every
// instantiation at once, so first use of ANY instantiation runs it once (§22.13
// timing fixed; per-instantiation INIT-timing independence for T-dependent
// initializers stays a follow-up — see #796).
void Emitter::emitEnsureInitFns() {
    // Collect every type that has static state — non-generic (#720) AND generic
    // (#796). For a generic type the single per-type sfinit initializes ALL of
    // its instantiations at once (it stores each T-independent initializer into
    // every per-instantiation global — emitStaticConstructorBody / #709), so a
    // per-TYPE lazy guard defers that all-at-once init to first use, exactly as
    // for a non-generic type. (Per-INSTANTIATION init *timing* independence —
    // only observable for T-DEPENDENT initializers, which are not yet supported,
    // emitStaticConstructorBody L~3647 — remains a tracked follow-up.)
    std::vector<const sema::TypeSymbol*> types;
    std::unordered_set<const sema::TypeSymbol*> seen;
    auto consider = [&](const sema::TypeSymbol* t) {
        if (!t) return;
        if (seen.insert(t).second) types.push_back(t);
    };
    // Object reproducibility: both maps are keyed on TypeSymbol POINTERS, so
    // their iteration order — and with it the order the per-type globals and
    // ensureinit functions below are emitted in — depended on where the symbols
    // landed in memory. Visit them in mangled-name order instead (the name the
    // emitted `bz$<T>$ensureinit` symbol carries, so unique per type). Each
    // type's block below is independent of every other's, so only the order of
    // the emitted definitions changes.
    {
        std::vector<const sema::TypeSymbol*> withInit;
        for (auto& [t, fn] : sfinitFnOf_) withInit.push_back(t);
        for (auto& [t, fn] : cctorFnOf_) withInit.push_back(t);
        std::vector<std::pair<std::string, const sema::TypeSymbol*>> keyed;
        keyed.reserve(withInit.size());
        for (const sema::TypeSymbol* t : withInit)
            if (t) keyed.emplace_back(type_identity::mangledTypeName(t), t);
        std::stable_sort(keyed.begin(), keyed.end(),
                         [](const auto& a, const auto& b) {
                             return a.first < b.first;
                         });
        for (const auto& [name, t] : keyed) consider(t);
    }
    // #798: also emit an (exported) ensureinit for every LOCAL public non-generic
    // type that has a static MEMBER but no static STATE (const-only static fields
    // / static methods). The importer calls bz$<T>$ensureinit at each cross-module
    // static-member access; since all imported types are public, the symbol must
    // exist even when the type's init is a no-op — otherwise the importer would
    // reference a missing ensureinit and the link would fail. A type with no
    // static member is never init-triggered, so it needs none.
    auto isStaticMod = [](const sema::MemberSymbol* m) {
        return std::find(m->modifiers.begin(), m->modifiers.end(),
                         std::string_view("static")) != m->modifiers.end();
    };
    auto hasAnyStaticMember = [&](const sema::TypeSymbol* t) {
        for (const sema::Symbol* m : t->members) {
            if (auto* fs = dynamic_cast<const sema::FieldSymbol*>(m)) {
                if (isStaticMod(fs)) return true;
            } else if (auto* ms = dynamic_cast<const sema::MethodSymbol*>(m)) {
                if (isStaticMod(ms)) return true;
            } else if (auto* ps = dynamic_cast<const sema::PropertySymbol*>(m)) {
                if (isStaticMod(ps)) return true;
            } else if (auto* cs = dynamic_cast<const sema::ConstructorSymbol*>(m)) {
                if (cs->isStatic) return true;
            }
        }
        return false;
    };
    for (const auto& sym : ctx_.symbols()) {
        auto* t = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!t || ctx_.isImported(t)) continue;
        if (!t->genericParams.empty()) continue;   // generics: cross-module deferred
        if (t->visibility != ast::Visibility::Public) continue;
        if (hasAnyStaticMember(t)) consider(t);
    }

    auto* voidFnTy = llvm::FunctionType::get(
        llvm::Type::getVoidTy(llvm_), {}, /*isVarArg=*/false);
    auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
    // #1553 / §22.13 (v0.181): the same-thread re-entrancy backstop needs the
    // id of the thread currently touching a type, to tell a SAME-thread re-entrant
    // touch of an in-progress initializer (→ synthesize TypeInitializationException)
    // apart from a cross-domain touch on another pool thread (→ §22.12 rule-1
    // blocking, #1391 — see waitFn/notifyFn below).
    llvm::Function* tidFn = runtime_.declare("bz_current_thread_id", i64(), {});
    // §22.12 rule 1 (v0.228) / #1391: the cross-domain blocking pair. waitFn
    // blocks the calling (non-owner) thread until the per-type state global it
    // is given reaches done(2) or failed(3), returning that terminal value;
    // notifyFn wakes any thread parked in waitFn for a given state global.
    // Both are process-wide runtime entry points (bezel_runtime_concurrency.cpp)
    // shared by every type's ensureinit, declared once here rather than per type.
    llvm::Function* waitFn =
        runtime_.declare("bz_static_init_wait", i8Ty, {ptrTy()});
    llvm::Function* notifyFn =
        runtime_.declare("bz_static_init_notify", llvm::Type::getVoidTy(llvm_), {ptrTy()});

    // Save the per-function builder state (emitEnsureInitFns runs during setup,
    // before/around other function emission).
    llvm::Function* savedFn = currentFn_;
    auto* savedInsert = builder_.GetInsertBlock();

    for (const sema::TypeSymbol* t : types) {
        // #1488: qualified by module for `ensureinit` below (ExternalLinkage
        // when exported); the state/exc/owner/progress globals that also use
        // `cls` stay InternalLinkage regardless, so the longer name is inert
        // for them — kept as one shared `cls` for the whole per-type block.
        std::string cls = type_identity::mangledTypeName(t);
        // Per-type state guard + saved-exception globals.
        auto* stateGV = new llvm::GlobalVariable(
            *module_, i8Ty, /*isConstant=*/false,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantInt::get(i8Ty, 0), "bz$" + cls + "$initstate");
        auto* excGV = new llvm::GlobalVariable(
            *module_, ptrTy(), /*isConstant=*/false,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantPointerNull::get(ptrTy()), "bz$" + cls + "$initexc");
        // #1553 / §22.13 (v0.181): owner-thread tracking. Set to the id of the
        // thread that moved the state to in-progress (1); read back when a touch
        // finds the state still in-progress, to classify it as SAME-thread
        // re-entrancy (the cycle backstop) vs. a cross-domain touch. 0 = no owner.
        auto* ownerTidGV = new llvm::GlobalVariable(
            *module_, i64(), /*isConstant=*/false,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantInt::get(i64(), 0), "bz$" + cls + "$initowner");
        // #1553 / §22.13 (v0.181): initialization progress — the count of this
        // type's non-constant static-field initializers (sfinit-stored, textual
        // order) that have completed. sfinit bumps it after each store; the
        // partial-state read guard compares a field's declaration index against
        // it to tell an already-assigned static from a not-yet-assigned one.
        auto* progressGV = new llvm::GlobalVariable(
            *module_, i32(), /*isConstant=*/false,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantInt::get(i32(), 0), "bz$" + cls + "$initprogress");
        // fix #4486 (§22.13, v0.306): this type's snapshot of the thread-local
        // monotonic bz_static_init_epoch at the moment ITS OWN CAS wins (set
        // in initB below) — see that global's comment (bezel_runtime_
        // concurrency.cpp) and emitStaticPartialReadGuard for the same-type-
        // vs-cross-type comparison this feeds.
        auto* epochGV = new llvm::GlobalVariable(
            *module_, i32(), /*isConstant=*/false,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantInt::get(i32(), 0), "bz$" + cls + "$initepoch");
        initStateGV_[t]    = stateGV;
        initOwnerGV_[t]    = ownerTidGV;
        initProgressGV_[t] = progressGV;
        initEpochGV_[t]    = epochGV;

        // #798: a public non-generic type's ensureinit is EXPORTED so an importer
        // can trigger its static init on first cross-module use (§22.13). The
        // per-type state/exc globals stay internal — only this module's ensureinit
        // body touches them, so the single guard is shared via the one exported
        // function. Non-public / generic types keep internal linkage.
        bool exportInit = t->visibility == ast::Visibility::Public &&
                          t->genericParams.empty();
        auto* fn = llvm::Function::Create(
            voidFnTy,
            exportInit ? llvm::GlobalValue::ExternalLinkage
                       : llvm::GlobalValue::InternalLinkage,
            "bz$" + cls + "$ensureinit", module_.get());
        ensureInitFns_[t] = fn;

        currentFn_ = fn;
        auto* entry   = llvm::BasicBlock::Create(llvm_, "entry",   fn);
        auto* failedB = llvm::BasicBlock::Create(llvm_, "reraise", fn);
        auto* initB   = llvm::BasicBlock::Create(llvm_, "doinit",  fn);
        auto* failB   = llvm::BasicBlock::Create(llvm_, "setfail", fn);
        auto* doneB   = llvm::BasicBlock::Create(llvm_, "setdone", fn);
        auto* retB    = llvm::BasicBlock::Create(llvm_, "ret",     fn);

        // #1391 / §22.12 rule 1 (v0.163+): "a type's static initializer runs
        // exactly once process-wide". The fast DONE check is an atomic ACQUIRE
        // load (was a plain, unordered `load i8`, #1391 as filed): pairs with
        // the RELEASE stores below (doneB/failB) so a domain that observes
        // state==2 also observes every write sequenced-before that release —
        // in particular the static field stores sfinit/cctor performed while
        // becoming done. Without this pairing the C++/LLVM memory model makes
        // no such guarantee even on architectures (x86) where it happens to
        // hold in practice; the compiler is otherwise free to reorder around a
        // plain load/store pair.
        builder_.SetInsertPoint(entry);
        llvm::LoadInst* sLI = builder_.CreateLoad(i8Ty, stateGV, "state");
        sLI->setAlignment(llvm::Align(1));
        sLI->setAtomic(llvm::AtomicOrdering::Acquire);
        llvm::Value* s = sLI;
        llvm::Value* isDone =
            builder_.CreateICmpEQ(s, llvm::ConstantInt::get(i8Ty, 2));
        auto* chkFailed = llvm::BasicBlock::Create(llvm_, "chkfail", fn);
        builder_.CreateCondBr(isDone, retB, chkFailed);

        builder_.SetInsertPoint(chkFailed);
        llvm::Value* isFailed =
            builder_.CreateICmpEQ(s, llvm::ConstantInt::get(i8Ty, 3));
        auto* tryClaim = llvm::BasicBlock::Create(llvm_, "tryclaim", fn);
        builder_.CreateCondBr(isFailed, failedB, tryClaim);

        // tryclaim: #1391 — the UNINIT/IN-PROGRESS cases collapse to a single
        // atomic compare-exchange (0 -> 1, strong, AcquireRelease-on-success /
        // Acquire-on-failure) instead of the old "plain load; if ==1 return;
        // else fall through and unconditionally `store 1`" sequence. That old
        // sequence had a TOCTOU race: two domains could both observe state==0
        // (the entry `s` load above is racy on its own) and BOTH fall through
        // to doinit, each running sfinit/cctor — double-init, and per §22.13
        // each recording its OWN field stores/disposal-order entries (double-
        // dispose at exit). The CAS makes the 0->1 transition a single atomic
        // decision: at most one domain's CAS can observe the old value 0 and
        // "win" (becomes the sole initializer, `initB`); every other domain's
        // CAS necessarily fails and observes the ACTUAL current value at the
        // CAS instant (never stale, unlike the outer `s`), which chkOld below
        // dispatches on exactly like the done/failed checks above.
        //
        // The failure branch's Acquire ordering gives the same done/failed
        // happens-before guarantee as the entry fast-load above when a domain
        // races the CAS against another domain's doneB/failB release store.
        //
        // A domain whose CAS fails with old==1 (in-progress, owned by ANOTHER
        // domain) is routed by chkOld/chkOldFailed below to chksame, which
        // tells apart the two in-progress cases §22.12 rule 1 and §22.13
        // require different treatment for: the owning thread's OWN recursive
        // touch (proceed immediately — a same-type helper call during the
        // type's own init, or the re-entrancy the cycle backstop relies on
        // seeing as ordinary same-thread execution) versus a genuine CROSS-
        // domain touch on a different thread, which now BLOCKS via
        // bz_static_init_wait (#1391) instead of proceeding immediately.
        builder_.SetInsertPoint(tryClaim);
        llvm::Value* zero8 = llvm::ConstantInt::get(i8Ty, 0);
        llvm::Value* one8  = llvm::ConstantInt::get(i8Ty, 1);
        llvm::AtomicCmpXchgInst* cas = builder_.CreateAtomicCmpXchg(
            stateGV, zero8, one8, llvm::MaybeAlign(1),
            llvm::AtomicOrdering::AcquireRelease,
            llvm::AtomicOrdering::Acquire);
        llvm::Value* won = builder_.CreateExtractValue(cas, 1, "cas.won");
        auto* chkOld = llvm::BasicBlock::Create(llvm_, "chkold", fn);
        builder_.CreateCondBr(won, initB, chkOld);

        builder_.SetInsertPoint(chkOld);
        llvm::Value* old = builder_.CreateExtractValue(cas, 0, "cas.old");
        llvm::Value* oldDone =
            builder_.CreateICmpEQ(old, llvm::ConstantInt::get(i8Ty, 2));
        auto* chkOldFailed = llvm::BasicBlock::Create(llvm_, "chkoldfail", fn);
        builder_.CreateCondBr(oldDone, retB, chkOldFailed);

        builder_.SetInsertPoint(chkOldFailed);
        llvm::Value* oldFailed =
            builder_.CreateICmpEQ(old, llvm::ConstantInt::get(i8Ty, 3));
        auto* chkSameThread = llvm::BasicBlock::Create(llvm_, "chksame", fn);
        builder_.CreateCondBr(oldFailed, failedB, chkSameThread);

        // chksame: old==1 (in-progress). §22.12 rule 1 (v0.228) / #1391:
        // distinguish the OWNER thread's own re-entrant touch — which must
        // proceed immediately (it is that thread's own initializer running;
        // there is no other thread that could ever complete it, and this is
        // exactly the same-type-helper-call / cycle-backstop shape §22.13
        // documents as ordinary self-execution, see emitStaticPartialReadGuard
        // and StaticInitCycles.cpp's compile-time approximation) — from a
        // genuine CROSS-domain touch on a DIFFERENT thread, which rule 1's
        // second clause requires to BLOCK. ownerTidGV was recorded (plain
        // store, initB below) by whichever thread won the CAS; this load/
        // compare mirrors emitStaticPartialReadGuard's identical same-thread
        // test for the partial-read backstop (same global, same idiom, same
        // "torn/stale read degrades to the pre-#1391 proceed-immediately
        // behavior, never to a new unsoundness" reasoning — see that
        // function's comment).
        builder_.SetInsertPoint(chkSameThread);
        llvm::Value* ownerTidLoad =
            builder_.CreateLoad(i64(), ownerTidGV, "cw.owner");
        llvm::Value* curTid = builder_.CreateCall(tidFn, {}, "cw.self");
        llvm::Value* sameThread = builder_.CreateICmpEQ(ownerTidLoad, curTid);
        auto* crossWait = llvm::BasicBlock::Create(llvm_, "crosswait", fn);
        builder_.CreateCondBr(sameThread, retB, crossWait);

        // crosswait: genuine cross-domain touch of an in-progress init.
        // BLOCK (§22.12 rule 1's second clause) until the owning thread's
        // initializer completes or fails (§22.7), via bz_static_init_wait
        // (bezel_runtime_concurrency.cpp) — a real OS-thread block (ensureinit
        // runs as ordinary synchronous code on the caller's thread, not a
        // domain-queue operation), holding no domain mutex while parked (see
        // that function's own comment for the lock-ordering argument and the
        // accepted cross-domain-init-cycle deadlock bound §22.13 itself
        // states). The returned state is always terminal — 2 (done) or 3
        // (failed); the wait loop never returns 1.
        builder_.SetInsertPoint(crossWait);
        llvm::Value* waited = builder_.CreateCall(waitFn, {stateGV}, "cw.state");
        llvm::Value* waitedFailed =
            builder_.CreateICmpEQ(waited, llvm::ConstantInt::get(i8Ty, 3));
        builder_.CreateCondBr(waitedFailed, failedB, retB);

        // doinit: state is already 1 (the winning CAS above set it); record the
        // owner thread (§22.13 owner-thread tracking — same-thread-scoped use
        // only, see emitStaticPartialReadGuard, so a plain store/load pair is
        // sufficient there), run sfinit then cctor with pending-exc checks.
        builder_.SetInsertPoint(initB);
        builder_.CreateStore(builder_.CreateCall(tidFn, {}, "owntid"), ownerTidGV);
        // fix #4486 (§22.13, v0.306): bump the thread-local monotonic
        // bz_static_init_epoch and snapshot the NEW value as `t`'s own —
        // see that global's comment (bezel_runtime_concurrency.cpp) for why
        // this (not a save/restore-around-this-run marker) is the signal
        // emitStaticPartialReadGuard needs to tell a same-type forward-
        // reference escape from genuine cross-type re-entrancy.
        llvm::Function* epochBumpFn =
            runtime_.declare("bz_static_init_epoch_bump", i32(), {});
        builder_.CreateStore(
            builder_.CreateCall(epochBumpFn, {}, "epoch.new"), epochGV);
        // #792 / §22.13: snapshot any PRE-EXISTING in-flight exception before
        // running sfinit/cctor. The lazy init can be triggered while an exception
        // is already propagating — most notably an async-iterator `finally`
        // disposing its frame during a body-throw unwind touches a static member,
        // which lazily runs the owner's sfinit with bz_exc already set. Without
        // this snapshot the post-sfinit "did it throw?" check (`bz_exc != null`)
        // misreads the pre-existing exception as "sfinit threw", spuriously
        // marking the type failed and raising a TypeInitializationException.
        // Compare the FRESH load against the snapshot: sfinit/cctor "threw" iff
        // bz_exc CHANGED (its propagate-block wraps the original in a fresh TIE,
        // so the pointer differs). When no exception was in flight the snapshot
        // is null and this reduces exactly to the old `e != null` test.
        llvm::Value* initPreExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "init.preexc");
        auto sfIt = sfinitFnOf_.find(t);
        auto ccIt = cctorFnOf_.find(t);
        auto* afterSf = llvm::BasicBlock::Create(llvm_, "after_sf", fn);
        if (sfIt != sfinitFnOf_.end()) {
            builder_.CreateCall(sfIt->second, {});
            llvm::Value* e = builder_.CreateLoad(ptrTy(), emitExcSlot());
            llvm::Value* thrown = builder_.CreateICmpNE(e, initPreExc);
            builder_.CreateCondBr(thrown, failB, afterSf);
        } else {
            builder_.CreateBr(afterSf);
        }
        builder_.SetInsertPoint(afterSf);
        if (ccIt != cctorFnOf_.end()) {
            builder_.CreateCall(ccIt->second, {});
            llvm::Value* e = builder_.CreateLoad(ptrTy(), emitExcSlot());
            llvm::Value* thrown = builder_.CreateICmpNE(e, initPreExc);
            builder_.CreateCondBr(thrown, failB, doneB);
        } else {
            builder_.CreateBr(doneB);
        }

        builder_.SetInsertPoint(doneB);
        // #1391 / §22.12 rule 1: RELEASE store — publishes every static-field
        // write sfinit/cctor just performed together with the state
        // transition, so another domain's Acquire-ordered observation of
        // state==2 (the entry fast-load, or a failed CAS above) is guaranteed
        // to see the completed initialization, not a torn or reordered view.
        {
            llvm::StoreInst* doneSI =
                builder_.CreateStore(llvm::ConstantInt::get(i8Ty, 2), stateGV);
            doneSI->setAlignment(llvm::Align(1));
            doneSI->setAtomic(llvm::AtomicOrdering::Release);
        }
        // #1391 / §22.12 rule 1: wake any thread parked in bz_static_init_wait
        // (crosswait above) for this type — MUST come after the release store
        // (a waiter's post-wake re-check must see the completed state) and
        // before this function returns, on EVERY path out of initB (success
        // here, failure below), so a waiter never blocks past its wake signal
        // regardless of which terminal state the initializer reached.
        builder_.CreateCall(notifyFn, {stateGV});
        builder_.CreateBr(retB);

        // setfail: bz_exc holds the TypeInitializationException (inner=original;
        // sfinit/cctor self-wrap in emitStaticConstructorBody). §22.7 requires the
        // FIRST instance to be the one cached and rethrown for the life of the
        // failed state, so cache the TIE itself, not a re-wrap of its inner.
        //
        // #5872: the cached TIE must NOT be reclaimed by any handler that catches
        // it, or the next access re-reads a freed block (heap-use-after-free,
        // measured). It is marked RUNTIME-OWNED via bz_exc_mark_runtime_owned —
        // a process-wide registry, NOT the hold table (g_exc_holds) that
        // bz_is_exc_borrowed consults — so every disposal site that calls
        // bz_exc_is_runtime_owned skips it: emitReclaimBlock's terminal free
        // here in codegen, plus bz_dispose_class_obj, bz_domain_spawn's
        // fault-wrap and bz_scope_dispose_exc in the runtime. It is deliberately
        // NOT bz_mark_exc_borrowed: that is a hold, released by the handling
        // that took it, while this instance is process-global. The
        // runtime-owned mark is permanent by design: the
        // instance is process-lifetime by §31.4 (the runtime-owned exemption
        // from §31.1's dispose-after-arm rule), so it is never unmarked and
        // never becomes reclaimable.
        //
        // The block is never freed, and LeakSanitizer stays silent about it only
        // because excGV below is a module-scope global still pointing at it, so
        // the allocation is REACHABLE from a root at exit rather than leaked.
        // That is incidental, not designed: nothing clears or replaces excGV
        // (the two failB sites are its only writers), but any future path that
        // did would turn this bounded per-failed-type leak into a reported one.
        builder_.SetInsertPoint(failB);
        llvm::Value* tie0 = builder_.CreateLoad(ptrTy(), emitExcSlot());
        builder_.CreateStore(tie0, excGV);
        builder_.CreateCall(
            runtime_.declare("bz_exc_mark_runtime_owned", llvm::Type::getVoidTy(llvm_),
                             {ptrTy()}),
            {tie0});
        // #1391 / §22.12 rule 1: RELEASE store, same rationale as doneB — this
        // publishes the excGV write just above (and the failed-state itself)
        // to any domain that later observes state==3 via an Acquire load.
        {
            llvm::StoreInst* failSI =
                builder_.CreateStore(llvm::ConstantInt::get(i8Ty, 3), stateGV);
            failSI->setAlignment(llvm::Align(1));
            failSI->setAtomic(llvm::AtomicOrdering::Release);
        }
        // #1391 / §22.12 rule 1: wake any waiter (same rationale as doneB —
        // an initializer that THROWS still must publish the failed state to
        // every blocked cross-domain waiter, or they would block forever;
        // this is the path an adversarial "initializer throws while a
        // different domain is blocked on it" scenario exercises).
        builder_.CreateCall(notifyFn, {stateGV});
        builder_.CreateBr(retB);

        // reraise: failed state — raise the CACHED TypeInitializationException
        // (§22.7: "the instance constructed on first failure is the one cached and
        // rethrown; the triggering access and every subsequent access see the same
        // cached TypeInitializationException instance"). #5872: the cached TIE is
        // the block built by emitStaticConstructorBody's self-wrap, already a
        // uniform kExcObjSize (48) allocation carrying the TIE vtable and its
        // inner at offset 16, and marked runtime-owned above so no handler
        // reclaims it — so it is safe to raise the same pointer on every later
        // access.
        builder_.SetInsertPoint(failedB);
        {
            // §31.2 (v0.357) "The chain is per raise, not per instance": the
            // owner's re-raise of the cached TIE clears its
            // `SupersededChain` first (the generic-instantiation twin above
            // does the same).
            llvm::Value* cachedTie = builder_.CreateLoad(ptrTy(), excGV);
            builder_.CreateCall(
                runtime_.declare("bz_exc_superseded_clear",
                                 llvm::Type::getVoidTy(llvm_), {ptrTy()}),
                {cachedTie});
            builder_.CreateStore(cachedTie, emitExcSlot());
        }
        builder_.CreateBr(retB);

        builder_.SetInsertPoint(retB);
        builder_.CreateRetVoid();
    }

    currentFn_ = savedFn;
    if (savedInsert) builder_.SetInsertPoint(savedInsert);
}


// #720 / #796 / #798: at a static-access site, ensure `owner`'s static state is
// initialized (lazy, §22.13) before the access, routing a possible
// TypeInitializationException through the current unwind target. No-op for a type
// with no lazy ensureinit (a type with no static initializer at all).
//
// fix #5878 (§22.7, v0.334): the member-kind walk the `$ensureinit` exporter
// gates on (see the lambda at the ensureinit emission loop below), hoisted so
// `emitImplicitBase`'s new call site can share the rule instead of restating it.
bool Emitter::hasAnyStaticMember(const sema::TypeSymbol* t) {
    if (!t) return false;
    auto isStaticMod = [](const sema::MemberSymbol* m) {
        return std::find(m->modifiers.begin(), m->modifiers.end(),
                         std::string_view("static")) != m->modifiers.end();
    };
    for (const sema::Symbol* m : t->members) {
        if (auto* fs = dynamic_cast<const sema::FieldSymbol*>(m)) {
            if (isStaticMod(fs)) return true;
        } else if (auto* ms = dynamic_cast<const sema::MethodSymbol*>(m)) {
            if (isStaticMod(ms)) return true;
        } else if (auto* ps = dynamic_cast<const sema::PropertySymbol*>(m)) {
            if (isStaticMod(ps)) return true;
        } else if (auto* cs = dynamic_cast<const sema::ConstructorSymbol*>(m)) {
            if (cs->isStatic) return true;
        }
    }
    return false;
}

void Emitter::emitEnsureStaticInit(const sema::TypeSymbol* owner) {
    if (!owner) return;
    auto it = ensureInitFns_.find(owner);
    if (it != ensureInitFns_.end()) {
        // #792 / §22.13: snapshot bz_exc around the ensureinit call and route
        // ONLY an exception the init RAISED (sfinit/cctor failed → TIE), not a
        // PRE-EXISTING in-flight exception. The static-init guard can fire while
        // an exception is already propagating — e.g. an async-iterator `finally`
        // disposing its frame during a body-throw unwind touches a static member,
        // running the owner's lazy init with bz_exc already set. Unconditionally
        // re-checking bz_exc here would route the pre-existing exception at the
        // access site, skipping the field access (e.g. the `flag := true` store
        // that records frame disposal). The ensureinit itself is guarded against
        // misattributing the pre-existing exception (doinit block, above), so if
        // bz_exc is UNCHANGED the init succeeded and the access should proceed;
        // the pre-existing exception stays in bz_exc and routes at the next
        // natural pending check. Mirrors the #1468 disposer-body "is-new" gate.
        llvm::Value* preExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "si.preexc");
        builder_.CreateCall(it->second, {});
        llvm::Value* postExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "si.postexc");
        emitPendingCheckIf(builder_.CreateICmpNE(preExc, postExc, "si.raised"));
        return;
    }
    // #798 / §2.5 / §22.13: an IMPORTED type's static init runs in its DEFINING
    // module. The importer triggers it on first cross-module static-member access
    // by calling the exported `bz$<T>$ensureinit` (declared external here). Every
    // imported type is public, and the defining module exports an ensureinit for
    // each public non-generic type with a static member — so the symbol resolves
    // at link. Generic imported types are excluded (cross-module generic static
    // init is the #428 family).
    if (ctx_.isImported(owner) && owner->genericParams.empty()) {
        std::string name = "bz$" + type_identity::mangledTypeName(owner) + "$ensureinit";
        llvm::Function* fn = module_->getFunction(name);
        if (!fn) {
            auto* voidFnTy = llvm::FunctionType::get(
                llvm::Type::getVoidTy(llvm_), {}, /*isVarArg=*/false);
            fn = llvm::Function::Create(
                voidFnTy, llvm::GlobalValue::ExternalLinkage, name,
                module_.get());
        }
        // #792: same pre/post snapshot as the local ensureinit above — route
        // only an exception the cross-module init raised, not a pre-existing one.
        llvm::Value* preExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "si.preexc");
        builder_.CreateCall(fn, {});
        llvm::Value* postExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "si.postexc");
        emitPendingCheckIf(builder_.CreateICmpNE(preExc, postExc, "si.raised"));
    }
}


// #1553 / §22.13 (v0.181); #1309: true iff sfinit stores `f` at RUNTIME in
// textual order — a static-field initializer with a backing global that is NOT
// compile-time-baked. A readonly static's constant-literal initializer is
// already in the global (constInitFor), so it is always assigned and contributes
// no init-progress step. A MUTABLE static's literal initializer is NOT baked
// (#1309): it is runtime-stored in textual order, so it DOES contribute an
// init-progress step — and the partial-state read guard then fires on a forward
// reference to it from an earlier initializer (§22.13: "Partially-initialized
// statics are never observable"), instead of silently observing a baked value.
//
// fix #10777 (§8.6 / §22.13, v0.362): the bake test reads the decision
// declareStatics RECORDED (`baked`), not a re-derived predicate: a literal that
// does not fold into the slot's own type (a boxed value at an `Object` slot) is
// not baked and IS stored at runtime, so it owns an init-progress step like any
// other runtime-stored slot. The two maps must agree, so they are read
// together.
static bool isSfinitStoredStaticField(const sema::FieldSymbol* f,
    const std::unordered_map<const sema::Symbol*, llvm::GlobalVariable*>& globals,
    const std::unordered_map<const sema::Symbol*, bool>& baked) {
    if (!f) return false;
    bool isStatic = false;
    for (auto mod : f->modifiers) if (mod == "static") { isStatic = true; break; }
    if (!isStatic) return false;
    auto* fd = dynamic_cast<const ast::FieldDecl*>(f->decl);
    if (!fd || !fd->initializer) return false;
    auto bit = baked.find(f);
    if (bit != baked.end() && bit->second) return false;  // baked: no store
    return globals.count(f) != 0;
}

int Emitter::staticFieldInitIndex(const sema::FieldSymbol* fs) {
    return staticInitSlotIndex(fs);
}

// fix #3774 (§22.13 / §23.1, v0.286): the auto-property companion of
// `isSfinitStoredStaticField` — true iff emitStaticConstructorBody's
// PropertySymbol arm stores `ps` at RUNTIME in textual order. Its gate has to
// be the SAME triple that arm applies (static auto-property, an
// `autoInitializer` that is not a constant literal, and a backing global),
// because the index this feeds must count exactly the slots sfinit's stores
// advance init-progress through. Note the constant-literal test is the BARE
// predicate, not `isBakedStaticFieldInit`: a static auto-property bakes any
// constant-literal initializer regardless of `readonly` (declareStatics),
// unlike a field, and that arm's own skip already says so.
//
// fix #10777 (§8.6 / §22.13, v0.362): the bake test reads the decision
// declareStatics RECORDED, like the field companion above — a literal that
// does not fold into the slot's own type (a boxed value at an `Object` slot)
// is stored at runtime and owns an init-progress step.
static bool isSfinitStoredStaticAutoProperty(const sema::PropertySymbol* ps,
    const std::unordered_map<const sema::Symbol*, llvm::GlobalVariable*>& globals,
    const std::unordered_map<const sema::Symbol*, bool>& baked) {
    if (!ps || ps->isIndexer) return false;
    bool isStatic = false;
    for (auto mod : ps->modifiers) if (mod == "static") { isStatic = true; break; }
    if (!isStatic) return false;
    // SEAM-ACCESSOR: the only caller is `staticInitSlotIndex`, which returns
    // -1 for a member of an IMPORTED type before reaching here, so `ps->decl`
    // is never null on this path. (`PropertySymbol::isAutoProperty` is not the
    // symbol-side channel for this question — it is an INSTANCE-storage
    // predicate, cleared on `static` by both SymbolCollection's
    // `hasAstAutoPropertyDecl` and ModuleMetadataBuilder.) #3152
    auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
    if (!pd || pd->isIndexer || pd->bodyKind != ast::PropertyBodyKind::Auto)
        return false;
    if (!pd->autoInitializer) return false;
    auto bit = baked.find(ps);
    if (bit != baked.end() && bit->second) return false;  // baked: no store
    return globals.count(ps) != 0;
}

int Emitter::staticInitSlotIndex(const sema::MemberSymbol* m) {
    if (!m || !m->parent) return -1;
    // fix #3774 / #3152: the ordinals below are THIS module's sfinit
    // numbering. An IMPORTED type's init-progress counter is written by the
    // defining module's sfinit against its own member list, so this module
    // cannot index into it — and `initStateGV_` / `initProgressGV_` are keyed
    // by local types only (emitEnsureInitFns skips `ctx_.isImported(t)`; its
    // other two sources, sfinitFnOf_ / cctorFnOf_, come from the local-only
    // declareFunctions walk), so `emitStaticPartialReadGuard` would have
    // bailed anyway. Bailing HERE makes locality a structural property of
    // this function rather than an ordering accident at one call site, which
    // is what licenses the SEAM-ACCESSOR decl reads in the two slot
    // predicates it calls.
    if (ctx_.isImported(m->parent)) return -1;
    // Which slot kind is `m`? A member sfinit does not runtime-store owns no
    // slot and needs no guard.
    auto isSlot = [&](const sema::Symbol* s) {
        if (auto* f = dynamic_cast<const sema::FieldSymbol*>(s))
            return isSfinitStoredStaticField(f, staticGlobals_, staticInitBaked_);
        if (auto* p = dynamic_cast<const sema::PropertySymbol*>(s))
            return isSfinitStoredStaticAutoProperty(p, staticGlobals_,
                                                   staticInitBaked_);
        return false;
    };
    if (!isSlot(m)) return -1;
    int idx = 0;
    // Walk `parent->members` in declaration order — the SAME order
    // emitStaticConstructorBody's loop walks, so slot n's store is the n'th
    // bumpProgress and a read of slot k with progress <= k is a read of a
    // not-yet-assigned static (§22.13's partial-state condition).
    for (const sema::Symbol* mem : m->parent->members) {
        if (!isSlot(mem)) continue;
        if (mem == m) return idx;
        ++idx;
    }
    return -1;
}

void Emitter::emitSynthesizeCycleTIE(const std::string& typeName) {
    auto vit = builtinVtable_.find("TypeInitializationException");
    if (vit == builtinVtable_.end()) return;
    auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
    llvm::Value* tie = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64(kExcObjSize)});
    builder_.CreateStore(vit->second, tie);  // vtable at offset 0
    // ASCII-only message (width-1 bz_string): names the re-entrant type per
    // §22.13 and prints cleanly on the uncaught-exception path.
    llvm::Value* msg = lowerStringLiteral(
        "\"The static initializer for type '" + typeName +
            "' was re-entered during its own initialization on the same "
            "thread (static-initialization cycle)\"",
        /*verbatim=*/false);
    builder_.CreateStore(
        msg, builder_.CreateGEP(i8Ty, tie, builder_.getInt64(kExcMsgOffset)));
    // InnerException at offset 16 stays null (calloc): no original exception.
    builder_.CreateStore(tie, emitExcSlot());
}

void Emitter::emitStaticPartialReadGuard(const sema::TypeSymbol* owner,
                                         const sema::MemberSymbol* fs) {
    if (!owner || !fs) return;
    auto stIt = initStateGV_.find(owner);
    if (stIt == initStateGV_.end()) return;   // no static state → no guard
    int idx = staticInitSlotIndex(fs);
    if (idx < 0) return;                        // always-assigned slot → no guard
    auto ownIt = initOwnerGV_.find(owner);
    auto prIt  = initProgressGV_.find(owner);
    auto epIt  = initEpochGV_.find(owner);
    if (ownIt == initOwnerGV_.end() || prIt == initProgressGV_.end() ||
        epIt == initEpochGV_.end()) return;
    if (!currentFn_) return;

    auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
    // Fast path: only an IN-PROGRESS type can expose a partially-initialized
    // static; a completed / failed / uninitialized state cannot, so the common
    // post-init read falls straight through.
    llvm::Value* st = builder_.CreateLoad(i8Ty, stIt->second, "pg.state");
    llvm::Value* isProg =
        builder_.CreateICmpEQ(st, llvm::ConstantInt::get(i8Ty, 1));
    auto* chkBB  = llvm::BasicBlock::Create(llvm_, "pg.chk",   currentFn_);
    auto* raiseBB = llvm::BasicBlock::Create(llvm_, "pg.raise", currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "pg.cont",  currentFn_);
    builder_.CreateCondBr(isProg, chkBB, contBB);

    // chk: raise only if this is the OWNER thread (same-thread re-entrancy) AND
    // the field has not been assigned yet (its index is at or beyond how far
    // sfinit has progressed). A genuine cross-domain in-progress touch cannot
    // reach this guard via the normal ensureinit-gated access path any more
    // (#1391, §22.12 rule 1): emitEnsureStaticInit's ensureinit call now BLOCKS
    // a different thread until the type leaves the in-progress state (crosswait,
    // emitEnsureInitFns above), so by the time control reaches a field access
    // here the state this reads is done/failed for every thread but the owner —
    // isProg above is true only for the owner's own re-entrant touch.
    builder_.SetInsertPoint(chkBB);
    llvm::Value* ownerTid = builder_.CreateLoad(i64(), ownIt->second, "pg.owner");
    llvm::Value* self =
        builder_.CreateCall(runtime_.declare("bz_current_thread_id", i64(), {}), {},
                            "pg.self");
    llvm::Value* sameThread = builder_.CreateICmpEQ(ownerTid, self);
    llvm::Value* progress = builder_.CreateLoad(i32(), prIt->second, "pg.progress");
    llvm::Value* notAssigned = builder_.CreateICmpUGE(
        llvm::ConstantInt::get(i32(), static_cast<uint64_t>(idx)), progress);
    // fix #4486 (§22.13, v0.306): the backstop's own wording distinguishes a
    // touch that is "ordinary execution" (a same-type forward reference that
    // escaped StaticInitCycles.cpp's compile-time approximation through a
    // function value, virtual dispatch, or a module boundary) from one that
    // is "re-entrant" (the T -> U -> T signature). See
    // bz_static_init_epoch's comment (bezel_runtime_concurrency.cpp) for why
    // the signal is a monotonic epoch comparison, not a "currently executing
    // type" marker: CURRENT > OWNER's own snapshot means some OTHER type's
    // init has started on this thread since OWNER's own began (even if that
    // type has since finished) — genuine cross-type re-entrancy; equal means
    // none has — a same-type escape. Only the cross-type case raises the
    // synthesized TypeInitializationException below; the same-type case
    // falls through to contBB and lets the caller's plain load observe the
    // field's raw not-yet-assigned (null-watermark, for a non-nullable
    // reference) value — checked-disposal mode's ordinary watermark guard
    // (emitFieldWatermarkGuard, called at both static-field read sites in
    // LlvmBackend_Exprs.cpp) then raises NullReferenceException, and an
    // unchecked build observes the watermark with undefined behavior,
    // exactly as §22.13's text states.
    //
    // SCOPE (fix #4486 review follow-up, caught by
    // static_foldable_forward_ref_1309_test.cpp regressing): this same-type
    // carve-out applies ONLY to a `static readonly` field. §22.13's
    // same-type residual is specifically the escape hatch for the
    // READONLY-only forward-reference compile-time check ("Forward
    // references between `static readonly` fields of the same type are a
    // compile error") — a MUTABLE static field was never subject to that
    // check (fix #1309, isReadonlyStaticField above, same file), so it has
    // no residual to escape: rule 2's general cycle backstop governs it
    // unconditionally, same-type or cross-type, exactly as before this fix.
    // `isReadonly` is a compile-time property of `fs`, so a mutable field
    // skips the epoch machinery entirely rather than branching on it at
    // runtime.
    bool isReadonly = false;
    for (auto mod : fs->modifiers) {
        if (mod == "readonly") { isReadonly = true; break; }
    }
    llvm::Value* shouldRaise;
    if (isReadonly) {
        llvm::Value* curEpoch = builder_.CreateCall(
            runtime_.declare("bz_static_init_epoch_get", i32(), {}), {}, "pg.curepoch");
        llvm::Value* ownerEpoch =
            builder_.CreateLoad(i32(), epIt->second, "pg.ownerepoch");
        llvm::Value* crossType = builder_.CreateICmpUGT(curEpoch, ownerEpoch);
        shouldRaise = builder_.CreateAnd(
            builder_.CreateAnd(sameThread, notAssigned), crossType);
    } else {
        shouldRaise = builder_.CreateAnd(sameThread, notAssigned);
    }
    builder_.CreateCondBr(shouldRaise, raiseBB, contBB);

    // raise: synthesize the backstop TIE (naming the owner). It escapes via the
    // emitPendingCheck below, unwinds out of the in-progress initializer, and the
    // ordinary §22.7 failed-state machinery caches it — partial state never read.
    builder_.SetInsertPoint(raiseBB);
    emitSynthesizeCycleTIE(std::string(owner->name));
    builder_.CreateBr(contBB);

    builder_.SetInsertPoint(contBB);
    emitPendingCheck();  // route a raised TIE through the current unwind target
}


void Emitter::emitConstructorBody(sema::ConstructorSymbol* cs, llvm::Function* fn) {
    // fix #3611 (§22.16, v0.286): set `currentMethod_` so the requires-prologue
    // rebind sees the constructor's parameter symbols (constructors are NOT
    // overridable, so the rebind is a same-identifier no-op for the local-
    // clause path — but the helper runs uniformly for every prologue emit).
    sema::MethodSymbol* savedCurrentMethod = currentMethod_;
    currentMethod_ = nullptr;  // ctors have no MethodSymbol — use ms==nullptr
                                // and let the rebind use an empty param list
                                // (no IdentifierExpr in a ctor `requires` clause
                                // is a parameter symbol — sema rejects the
                                // shape — so the empty list is sound).
    auto* cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl);
    if (!cd) { currentMethod_ = savedCurrentMethod; return; }
    // #4602: a record/enum/choice constructor's `this` is a value receiver.
    noteCdNonClassThisFn(cs->parent, fn);
    // fix #4056 / §9.4 / CG29 / §22.3 (v0.294): a record CONSTRUCTOR's `this`
    // is the receiver POINTER (CG29), but callees expecting the record STRUCT
    // (e.g. a static method's record parameter or a non-`this` instance-method
    // parameter of a record type) need the struct loaded at the call site. The
    // receiver-pointer → record-struct load is `coerceThisRecordValue`'s job,
    // and that consults `currentReceiverRecordType()` — which uses a
    // methodFns_/currentSpecMethodSymbol_ reverse-lookup that misses ctor
    // bodies (ctors have no MethodSymbol and are never registered in
    // methodFns_). Stash the ctor's parent TypeSymbol here so the lookup
    // falls through to it; cleared on every exit below.
    const sema::TypeSymbol* savedCtorParentRecord = currentCtorParentRecord_;
    currentCtorParentRecord_ = (cs->parent &&
        cs->parent->kind == ast::TypeDeclKind::Record)
        ? cs->parent : nullptr;
    currentFn_ = fn;
    currentReturnTypeNode_ = nullptr;  // ctors return void
    currentThis_ = nullptr;
    locals_.clear();
    paramSlots_.clear();
    refParams_.clear();
    outOwnedRecipients_.clear();  // §28.11 / #889: per-body out-owned recipients
    disposeStack_.clear();
    loopStack_.clear(); finallyStack_.clear();
    propagateBB_ = nullptr;
    unwindTarget_ = nullptr;
    currentCaughtExc_ = nullptr;
    currentCaughtName_ = {};
    unwindScopeDepth_ = 0;
    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", fn));
    // §28.3: eligibility of owned ctor params for unwind disposal.
    unwindIneligible_.clear();
    unwindIneligibleFn_ = fn;
    collectUnwindIneligible(cd->body);
    // fix-forward #6753 (§8.5 / §18.5, v0.340): the `Object`-local narrowing
    // scans THIS constructor body (MEASURED before: a reassigned local in a
    // constructor body rendered as its initializer's builder and SEGVed).
    setOpaqueSlotScanRoot(&cd->body, nullptr);
    moveOnlyArrayTransferred_.clear();
    moveOnlyArrayTransferredFn_ = fn;
    collectMoveOnlyArrayTransferred(cd->body);  // §15.3 (#747)
    // fix #4077 (§27.5 / §28.14, v0.295): capture-cell eligibility for the
    // CONSTRUCTOR BODY. The chain-call lowering at emitChainCall (#4077) ends
    // its §28.14 release half by calling consumeLastLambdaCapturedCells() —
    // the helper reads `lastLambdaCapturedCells_`, which `boxLocalSlot`
    // populates ONLY when `currentFn_ == cellFreeEligibleFn_`. emitFunctionBody
    // sets that token (`Emitter::emitFunctionBody`) so method bodies
    // already track and free their captured cells; emitConstructorBody never
    // did, so a chain-call
    // ctor with a lambda argument (which allocates a fresh capture cell for
    // each captured local/param inside lowerLambda) leaked that cell at the
    // chain-call site. Mirror the function-body setup: token + collect on the
    // ctor's own `cd->body`, before bindParameters and the chain call. The
    // pure walk has no IR effect and the helper's per-cell soundness checks
    // (#966 owner-disposal deferral, #969/#3403 shallower-scope skip) gate
    // every actual free.
    //
    // fix #6766 (§27.5 / §28.9, v0.359): the `var` CLOSURE-LOCAL refcount
    // analysis for the constructor body. EVERY consumer of the closure sets
    // gates on `currentFn_ == closureReleaseEligibleFn_`, and this function
    // set `currentFn_` but never pinned that token (nor ran
    // collectClosureReleaseEligible), so the scope-end `bz_closure_release`
    // of a lambda-valued local in a constructor body was never registered:
    // `var f := lambda(): int => this.X;` leaked its closure + env on every
    // construction (MEASURED 80 B in 3 allocations for one `new P(7)`, 8000 B
    // over 100). The destructor-body site (Disposal.cpp, #2887) is the
    // template: clear the sets the analysers' preconditions assume, classify
    // the captured cells (function entry only, #4434), classify the closure
    // locals, then run collectCellFreeEligible AFTER (it consumes
    // closureReleaseEligible_'s result). The scope-end releases themselves
    // are registered by lowerScopedBlock below, after §22.8 steps 1/2.
    closureReleaseEligible_.clear();
    closureLocalCapturedCell_.clear();
    closureLocalCapturedCellReassigned_.clear();
    closureLocalCallCounts_.clear();
    closureLocalCandidates_.clear();
    closureBorrowAll_.clear();
    closureBorrowRetainEligible_.clear();
    closureReleaseEligibleFn_ = fn;
    boxCaptureLocals_.clear();
    singleCaptureLocals_.clear();
    assignedCaptureVars_.clear();
    returnedCaptureVars_.clear();
    definitelyEscapingLambdas_.clear();
    boxCaptureLocalsFn_ = fn;
    collectCapturedCellClosureLocals(cd->body);
    collectClosureReleaseEligible(cd->body);
    collectBoxCaptureLocals(cd->body);
    collectDefinitelyEscapingLambdas(cd->body);
    cellFreeEligible_.clear();
    unwindUnsafeCellFree_.clear();      // fix #2334
    sharedCellEnvdtorFreeOwner_.clear();  // fix #3426
    cellFreeEligibleFn_ = fn;
    // Must run AFTER collectClosureReleaseEligible (uses its result).
    collectCellFreeEligible(cd->body);
    bindParameters(fn, /*hasThis=*/true, &cs->params);
    // fix #4174 follow-up: the closure twin of retainAssignedStringParams
    // below, co-gated with the release the pin above arms (a function-typed
    // parameter assigned in the body must own an independent +1, or the
    // drop-on-overwrite release frees the CALLER's borrow).
    //
    // fix #8764 (§28.9, v0.359): the scope-end release of the parameter's
    // final value — the closure twin of the string twin's own
    // `armScopeEndRelease`. The constructor body's root lowerScopedBlock
    // (below) drains the queued release, so arm it — unless an `ensures`
    // clause could read the parameter after that release (§22.16's epilogue
    // runs after the body's scope-end disposals). The gate takes the
    // constructor's DECL — `cd` is this `cs`'s own `ast::ConstructorDecl`
    // (the null case returned above), so the answer is the same as the
    // symbol-keyed twin's, and no `cs->decl` read is added here.
    retainAssignedClosureParams(cd->body, cs->params,
                                /*armScopeEndRelease=*/!hasEnsuresClause(cd));
    // fix #2817 / #2807 / #429 / §4.6 / §28.9 / §28.3 / §22.8 (v0.240): run the
    // `var` STRING-local refcount analysis for the COMPILED constructor body and
    // pin the token to this fn. EVERY consumer of the three string sets gates on
    // `currentFn_ == stringReleaseEligibleFn_`, and this function sets currentFn_
    // but never touched that token, so no string local in any constructor body
    // was ever retained OR released: both allocations (bz_string header +
    // payload) leaked, per local, per construction (#2817 — measured 1904 bytes /
    // 80 allocations for 20 constructions x 2 locals).
    //
    // ORDERING. The analysis is a pure walk of `cd->body`'s own AST, so running
    // it here (before the chain call, the field initializers and the body) simply
    // describes the function about to be emitted; it registers no IR. The
    // scope-end releases themselves are registered by lowerScopedBlock below —
    // AFTER §22.8's step 1 (base/this chain) and step 2 (own field initializers),
    // which is the only ordering the §22.8 sequence constrains. A string local
    // cannot be live before its own declaration, so no release can precede a
    // field initializer that might read the same heap string; and an escaping
    // local (one stored into a field — `Name := built;`) is excluded by the
    // escape walk, so a field that OUTLIVES the constructor never has its value
    // released underneath it. The ctor's throw edge routes to `ctor.cleanup`,
    // which runs only the owned-field / base-subobject disposals and never
    // emitUnwindDisposals — so a body throw still LEAKS these locals exactly as
    // it does today (the safe direction, unchanged by this fix).
    //
    // fix #2696 / §28.1: retainAssignedStringParams is now CALLED here, where
    // before it was deliberately absent. That decision was conditioned entirely
    // on the token being unset ("a COMPILED constructor never sets
    // stringReleaseEligibleFn_, so both drop-on-overwrite releases are gated OFF
    // in its body"); the pin above turns those releases ON, and a `string`
    // parameter's single reference belongs to the CALLER (§28.1: on a `string`,
    // "`owned` is a compile error: such values carry no disposal obligation to
    // transfer (§28.9)"), so the retain must move with the release or `s := s +
    // "-x"` on a ctor parameter frees the caller's borrow — the #2696
    // use-after-free. Emitted right after bindParameters, in the entry block,
    // which dominates every assignment in the body.
    collectStringReleaseEligible(cd->body);
    stringReleaseEligibleFn_ = fn;
    retainAssignedStringParams(cd->body, cs->params);
    // fix #4068 / §28.3 / §28.9 / stdlib §5 (v0.295): the constructor body
    // was running ONLY the string-release eligibility walk — every other
    // borrowing-`Array`-materializer (#1003 / #4042) analysis was missing,
    // so a `var items := seq.Sorted();` in a constructor body whose lifetime
    // extends across an `if`/else that consumes `items` on only one branch
    // was never admitted to `borrowingArrayFreeEligible_`, and the scope-
    // end `bz_array_free` was never emitted on the unconsumed branch —
    // leaking the local every construction (issue's measured 20468 B / 602
    // allocs over 300 iterations × 2 holders, where the if-branch consumes
    // and the else-branch does not). Mirror the method-body call site in
    // `Emitter::emitFunctionBody` here so the path-sensitive walker (the
    // matching fix in `collectBorrowingArrayFreeEligible`'s candidates loop)
    // runs against the ctor body too. The token
    // `borrowingArrayFreeEligibleFn_` is set right after so the
    // lowerLocalDecl / scope-end-disposal consumers gate on this exact
    // function — same staleness discipline every method-body call applies.
    borrowingArrayFreeEligible_.clear();
    borrowingArrayFreeEligibleFn_ = fn;
    collectBorrowingArrayFreeEligible(cd->body, /*yieldIsBorrowIterYield=*/false,
                                      /*lambdaCaptureBorrow=*/true);  // fix #7558

    // §22.16 (v0.203, #2053): a constructor's `requires` clauses evaluate
    // AFTER argument binding completes and BEFORE any of the member's own
    // execution — explicitly before the `base(...)`/`this(...)` chain (which
    // is the constructor's first execution step). A violation here faults
    // before any state is touched (clauses are pure: parameters bound, no
    // body effect has occurred, the object and all arguments are exactly as
    // the caller left them).
    if (!cd->contractClauses.empty()) {
        // §22.16 (v0.250, #3038): per the spec, `old` and `result` are
        // forbidden in constructor clauses (fields sit at the §22.7
        // null watermark, no pre-state exists for `old`, and constructors
        // return no value for `result` to denote). The sema path rejects
        // any such use (ExprTypecheck_Exprs.cpp's `old` arm gates on
        // `!inConstructor_`), so `allocateOldCaptureSlots` finds no
        // `old(E)` operands in the constructor's ensures and
        // `captureOldOperands` is a no-op.
        //
        // fix #5686 (§22.16 / §6.1, v0.330): the captures must run BEFORE
        // `emitRequiresPrologue`, matching the method-body site. The prose
        // above used to claim this ordering and then call it afterwards,
        // which was the method path's #5187 defect repeated: the prologue's
        // `CreateCondBr` terminates the block, and a capture emitted after
        // it lands past a terminator. The ordering is now the same at both
        // sites, so the twin cannot drift.
        allocateOldCaptureSlots(fn, cd->contractClauses);
        captureOldOperands(fn, cd->contractClauses);
        std::vector<const ast::ContractClause*> localPtrs;
        localPtrs.reserve(cd->contractClauses.size());
        for (const auto& c : cd->contractClauses) localPtrs.push_back(&c);
        emitRequiresPrologue(localPtrs,
                             cs->parent ? cs->parent->name
                                        : std::string_view{},
                             "constructor");
        // §22.16 (v0.203, #2053) Slice 4b: arm the ensures single-exit
        // epilogue for the ctor (return type is null — ctor's return is
        // void, so no result temp). Finalized at body-end (below). The
        // §22.16 (v0.240, #2941) invariant check at construction exit is
        // wired at the `new` site, NOT in the ctor body — a base ctor
        // completing mid-chain is not an instrumentation point, so the
        // epilogue-level invariantClass here is null (every ctor is
        // potentially mid-chain from the calling ctor's perspective).
        armEnsuresEpilogue(fn, cd->contractClauses,
                           /*returnTypeNode=*/nullptr,
                           cs->parent ? cs->parent->name
                                      : std::string_view{},
                           "constructor",
                           /*invariantClass=*/nullptr);
    }

    // CG16 (§12.8): a leading `base(...)`/`this(...)` chain call runs
    // before the body. `this(...)` delegates to a sibling ctor (which
    // runs the base chain); `base(...)` runs the base ctor. With
    // neither written, an implicit `base()` runs the base class's
    // parameterless ctor.
    bool isThis = false;
    std::size_t startIdx = 0;
    if (!cd->body.empty()) {
        if (const ast::CallExpr* chain =
                chainCallOf(*cd->body[0], isThis)) {
            emitChainCall(chain, isThis, cs);
            startIdx = 1;
        } else {
            emitImplicitBase(cs->parent, currentThis_);
        }
    } else {
        emitImplicitBase(cs->parent, currentThis_);
    }
    // CG20: a base/this constructor (the chain) may throw — unwind
    // before running the rest of this constructor's body. §22.9 step-1: an
    // exception during the base/chained ctor "leaves no derived state to clean
    // up — the base ctor's own exception-safety logic disposes ... the base
    // subobject." This emitPendingCheck routes such a throw to the BARE
    // propagate block (no derived field/base disposal); the instance block is
    // reclaimed by the `new` site (emitNewPendingCheck). It is intentionally
    // emitted BEFORE installing the body's cleanup propagate (below), so the
    // base-call throw does not run the derived cleanup.
    emitPendingCheck();

    // §22.9 step-3 (FINDING [4]): install a constructor-cleanup block as the
    // propagate target for the BODY. An exception in the ctor body (step 3) must
    // dispose "every owned field assigned during initialization (step 2) and the
    // base subobject" — and owned fields assigned imperatively in the body —
    // before the exception leaves the ctor. emitOwnedFieldDisposals disposes
    // exactly the assigned subset: each owned field is null-guarded, and an
    // unassigned field is calloc-zeroed (null) so its disposal is a no-op; an
    // assigned field is non-null and is disposed (reverse declaration order) and
    // its slot nulled, so it cannot be disposed twice. emitBaseDisposeChain then
    // disposes the (fully-constructed, since the base ctor completed) base
    // subobject. `this` is NOT freed here — only the `new` site frees the block
    // (emitNewPendingCheck), exactly once, avoiding any double-free with an
    // enclosing base-ctor frame in an inheritance chain. This cleanup fires only
    // on the throw edge; normal completion falls through to the RetVoid below and
    // the instance is disposed later by its owning slot (no double-free).
    //
    // Pre-seeding propagateBB_ makes every body exception edge (a direct throw, a
    // call that throws, or a try with no matching catch re-propagating) route
    // here: lowerTry's outerUnwind and emitThrow/emitPendingCheck all fall back
    // to propagateBB() when no enclosing handler is set.
    bool hasOwnedToClean = false;
    for (const sema::Symbol* m : cs->parent->members) {
        // FieldSymbol-based owned fields (class references, collections, etc.)
        auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
        if (fs && (isOwnedReferenceField(fs) ||
                   isOwnedBuiltinExceptionField(fs) ||
                   ownedCollectionFieldType(fs) ||
                   // §28.13 (#620): owned Shared<T>/Weak<T> field also needs
                   // cleanup if the constructor body throws.
                   isOwnedSharedWeakField(fs) ||
                   // §28.5/§24 (#879): owned Subscription field also needs
                   // cleanup if the constructor body throws.
                   isOwnedSubscriptionField(fs) ||
                   // #1643 / §29.7: owned IEnumerable<T>/IOwningEnumerable<T>
                   // field's iterator frame needs cleanup (slot-1 dispose) if
                   // the constructor body throws after it was assigned.
                   isOwnedIteratorInterfaceField(fs) ||
                   // §6.5 / §24 (#1646): owned EventSource<T>/AsyncEventSource<T>
                   // field (user-constructed) also needs freeing if the ctor body
                   // throws after it was assigned.
                   isOwnedEventSourceField(fs) ||
                   // fix #6170 step 3 (§22.9 / §28.9 / §35.4, v0.338): a
                   // value-like choice field that owns its strings
                   // (collectValueLikeChoiceFieldOwners) holds references a
                   // body store took; emitOwnedFieldDisposals releases them.
                   valueLikeChoiceFieldOwnerType(fs))) {
            hasOwnedToClean = true;
            break;
        }
        // #480 / §24 / §28: EventSymbol backing fields are also owned — each
        // instance event's EventSource is allocated by emitInstanceInit BEFORE the
        // ctor body runs.  If the ctor body throws the source must be freed by the
        // cleanup block.  Including EventSymbol here ensures the cleanup block is
        // emitted even when the class has only events and no other owned fields.
        if (auto* es = dynamic_cast<const sema::EventSymbol*>(m)) {
            // fix #2421 (§24/§2.8.2): eventIsStatic (decl-null fallback) —
            // an event inherited from an IMPORTED base was silently omitted
            // from the ctor-throw cleanup set before, leaking its backing
            // EventSource if the ctor body threw after it was allocated.
            if (!eventIsStatic(es) &&
                fieldIndex_.find(es) != fieldIndex_.end()) {
                hasOwnedToClean = true;
                break;
            }
        }
    }
    // fix #10257 (§22.9 / §28.4 / §28.9, v0.361): a RUNTIME-MANAGED field
    // (`string` / a closure / a box — §28.9's tier) holds a reference of its
    // OWN: the field store takes it (the §28.9 refcount discipline, the #429
    // field-store category) and the generated `Dispose()` releases it in
    // §28.4's field-disposal pass. §22.9's construction unwind runs THAT
    // PASS ("the owned-field disposals of §28.4's generated Dispose()"), so
    // the construction-unwind edge must release the runtime-managed field's
    // reference too — the instance is discarded there, so nothing else ever
    // would.
    //
    // THE GAP (MEASURED — issue #10257, on r30-c1). The gate above
    // (`hasOwnedToClean`) is keyed on the OWNED-bearing families only, so a
    // class whose only reference-holding field is runtime-managed never got a
    // `ctor.cleanup` block AT ALL: its constructor body's throw edge went
    // straight to the bare `propagate` block and the field's +1 was never
    // released. Measured: a class with one `string` field leaked 7290 bytes /
    // 400 allocations over 200 constructions (the string pair per
    // construction); the non-throwing twin is clean, because the instance's
    // generated `Dispose()` releases the field's reference on the normal
    // path. The instance block itself is reclaimed raw by the `new` site
    // (`Emitter::emitNewPendingCheck`), so the string survived with rc=1.
    //
    // The families below are exactly the ones `emitOwnedFieldDisposals`'s
    // runtime-managed walks release — its #429 string / closure / box walks,
    // its #4253 record-with-strings walk — so installing the cleanup block
    // lets the SAME pass the normal `Dispose()` runs decide what to release.
    // Each walk keeps its own admission rules (a box-only field, a fresh
    // record construction, ...), so this gate only answers the conservative
    // "could this class hold a reference that pass releases?" — over-approximating
    // is safe, because the pass itself is null-guarded and per-family gated.
    // (The value-like-choice family is already in the gate above.)
    //
    // ⚠ CLASSES ONLY. §28.4's disposal pass is a CLASS pass: a record has no
    // `Dispose()` at all (§8.7 — `Dispose()` is class-only), so it has no
    // field-disposal pass to run and no core disposer to call (the `isThis`
    // arm below). A record's own components are borrows (§9.7) and their
    // references are discharged by the HOLDER's pass (the record-local
    // scope-end release, or the §28.4 record-typed-field walk for a class
    // field) — never by the record's own constructor.
    bool hasManagedToClean = false;
    if (cs->parent->kind == ast::TypeDeclKind::Class) {
        for (const sema::Symbol* m : cs->parent->members) {
            // A member with no instance slot cannot hold anything: the release
            // walks skip it the same way (their `fieldIndex_` lookup).
            if (fieldIndex_.find(m) == fieldIndex_.end()) continue;
            const bool isField =
                dynamic_cast<const sema::FieldSymbol*>(m) != nullptr;
            // An auto-property's storage is a MemberSymbol, not a FieldSymbol
            // (fix #2778) — the release walks take it too.
            if (!isField && !sema::isAutoPropertyStorageSymbol(m, ctx_))
                continue;
            if (isStringStorageMember(m) ||          // #429 string field
                isTypeParamStringStorageMember(m) || // fix #4965 (§14.1)
                isClosureStorageMember(m) ||         // #429 closure field
                isTypeParamFunctionStorageMember(m) || // fix #5389 (§14.1)
                isBoxStorageMember(m) ||             // #429 box field
                isDynBoxStorageMember(m) ||          // fix #8215 (§8.1)
                isDynFnvalStorageMember(m) ||        // fix #9061 (§8.1 / §27.5)
                isRecordWithStringFieldsTypeRef(     // fix #4253 (§9.7)
                    recordMemberType(m))) {
                hasManagedToClean = true;
                break;
            }
        }
    }
    // §22.9 (v0.181): a `this(...)`-chaining constructor's BODY throw is a
    // different case from the ordinary base-anchored one this block otherwise
    // handles. By the time control can reach here for a this(...)-chaining
    // ctor, the chained-to constructor (this class's own base(...)-anchored
    // steps 0-2, including field initializers) has already run to completion
    // — "the instance is at that point fully initialized" — so the spec calls
    // for disposing it through the normal generated-Dispose() path (destructor
    // body + owned fields + base chain), not the narrower assigned-fields-only
    // cleanup an ordinary constructor body throw uses (the `else` branch
    // below, unchanged, per bullet 3, which does not run the destructor). We
    // call this class's own CORE disposer (disposerCoreFns_, NOT the public,
    // vtable-dispatched Dispose): a dynamic dispatch would resolve through the
    // actual most-derived vtable, which — when this constructor is itself
    // reached as a `base(...)` target from a more-derived class's constructor
    // (step 1 above) — would incorrectly run the more-derived class's
    // not-yet-initialized destructor over still-zeroed fields. The
    // statically-resolved core, scoped to exactly this class and its own real
    // base chain, is safe at every chain depth (mirrors emitBaseDisposeChain's
    // own use of the base's core for the identical reason).
    if (hasOwnedToClean || hasManagedToClean || symbol_queries::baseClassOf(cs->parent) ||
        (isThis && findDestructor(cs->parent))) {
        auto* savedInsert = builder_.GetInsertBlock();
        auto* cleanupBB =
            llvm::BasicBlock::Create(llvm_, "ctor.cleanup", currentFn_);
        builder_.SetInsertPoint(cleanupBB);
        if (isThis) {
            // fix #10257: look the core disposer up instead of indexing the
            // map. `disposerCoreFns_` has an entry for every CLASS (the
            // `Dispose()`/core pair is created in declareFunctions) but NOT
            // for a RECORD — §8.7: `Dispose()` is class-only, so a record has
            // no core disposer, and `operator[]` would silently insert a null
            // that `CreateCall` then dereferences (the emitter crashed).
            //
            // A GENERIC class's INSTANTIATION needs the SPECIALIZED core:
            // the shared, type-erased template's field layout is not the
            // instantiation's (the same reason inlineCtorBody uses
            // `specializedDisposerCoreFor` here, and emitBaseDisposeChain
            // does for a base).
            llvm::Function* core = nullptr;
            if (!cs->parent->genericParams.empty()) {
                core = specializedDisposerCoreFor(cs->parent);
            } else {
                auto it = disposerCoreFns_.find(cs->parent);
                if (it != disposerCoreFns_.end()) core = it->second;
            }
            if (core) builder_.CreateCall(core, {currentThis_});
        } else {
            emitOwnedFieldDisposals(cs->parent);   // assigned owned fields (reverse)
            emitBaseDisposeChain(cs->parent);      // the base subobject
        }
        builder_.CreateRetVoid();              // exc stays set; `new` site frees
        if (savedInsert) builder_.SetInsertPoint(savedInsert);
        // Route the body's exception edges to the cleanup block. The bare
        // propagate (used by the base-call check above) keeps its own block.
        propagateBB_ = cleanupBB;
    }

    // §22.8 step 2 (#929/#930): run this class's OWN field initializers AFTER the
    // base chain (step 1) and BEFORE the body (step 3). Emitted after the
    // cleanup-block install so a throwing field initializer routes to it and the
    // already-assigned owned fields + the constructed base subobject are disposed
    // (§22.9). emitInstanceInit at the `new` site now installs only the vtable.
    // SKIP for a `this(...)` delegation: §22.8 step 1 says the chained sibling
    // constructor runs its own steps 0-3 (including field initializers) to
    // completion, so re-running them here would double-initialize.
    if (!isThis)
        emitOwnFieldInit(cs->parent, currentThis_, classStruct(cs->parent));

    bool terminated = lowerScopedBlock(cd->body, startIdx);
    // §22.16 (v0.203, #2053) Slice 4b: a ctor body that falls off its end is
    // a normal-completion path — route it through the armed ensures epilogue
    // (if any) so the postconditions evaluate before the implicit ret-void.
    // finalizeEnsuresEpilogue (below) populates the epilogue and emits the
    // final CreateRetVoid. If the epilogue is not armed, the original
    // CreateRetVoid fires unchanged.
    if (!terminated) {
        if (ensuresFn_ && fn == ensuresFn_) {
            builder_.CreateBr(ensuresExitBB_);
        } else {
            builder_.CreateRetVoid();
        }
    }
    finalizeEnsuresEpilogue();
    // fix #3611 (§22.16, v0.286): restore `currentMethod_` (set to nullptr
    // at function entry; restoring even the always-nullptr case keeps the
    // save/restore shape uniform and matches `emitFunctionBody`'s RAII — every
    // entry/exit pair updates the slot identically).
    currentMethod_ = savedCurrentMethod;
    // fix #4056: restore `currentCtorParentRecord_` so a nested body emission
    // (e.g. a local function inside the ctor) sees the OUTER ctor's parent
    // rather than this one's, and a sibling ctor emitted after this one
    // starts from null as it should.
    currentCtorParentRecord_ = savedCtorParentRecord;
}


// §22.8 (issue #328 item 2+3; #929/#930): install the most-derived vtable into
// instance slot 0. Factored out of lowerNew so it runs identically at the
// in-module `new` site and inside the cross-module `bz$<Type>$init` function.
//
// Field initializers are NO LONGER run here. Per §22.8 (the v0.73 order
// base-ctor → field-inits → ctor body) each class's OWN field initializers run
// in its constructor body AFTER the base chain (emitConstructorBody /
// inlineCtorBody, via emitOwnFieldInit), or — for a no-explicit-ctor class — in
// the construction sequence after the base sequence (the `new` site's no-ctor
// branch, emitChainCall's primary-base branch, and emitInstanceInitFunction for
// a no-ctor public class). Running them here, at the `new` site before any base
// ctor, was the pre-v0.73 ordering bug (#930). The vtable install stays here so
// virtual dispatch during construction resolves to the most-derived class.
void Emitter::emitInstanceInit(const sema::TypeSymbol* t, llvm::Value* obj,
                               llvm::StructType* st, bool objectIsOfThisClass) {
    // fix s22_7_0011 (§22.7, v0.334): a `static constructor` runs before the
    // type's first USE — and a `new T()` is a use of T. Without this call,
    // the vtable store below runs without triggering lazy static init, so a type
    // with a static constructor would never init on instance creation. Static init
    // runs first, then the vtable install, then the constructor body.
    emitEnsureStaticInit(t);

    // CG17: install the vtable pointer (instance slot 0) before field
    // initializers / the constructor, so virtual dispatch on the new object
    // resolves to its own class.
    //
    // §28.5: for a generic instantiation whose class has an `owned` type-
    // parameter field, install the PER-INSTANTIATION vtable instead of the
    // shared `vt$<T>` (its slot-1 Dispose disposes that field by the concrete
    // substituted type, §28.4 step 2 / §28.5). specializedVtableFor falls back
    // to the shared vtable when no specialization is needed. subst_ is
    // active here when called from lowerNew for a generic instantiation.
    //
    // §14.1 / §2.5 (#662 foundation A): for an IMPORTED generic class the
    // exporter emits no shared vt$<T>, so specializedVtableFor returns null
    // (vtableOf finds nothing). Call buildImportedGenericVtable instead, which
    // builds the per-instantiation vtable from scratch (descriptor + itmap +
    // specialized disposer + virtual slots). The result is cached in
    // specializedVtables_ so repeated `new Box<int>()` sites share one vtable.
    if (ctx_.isImported(t) && !t->genericParams.empty()) {
        // fix #10507 (§14.1 / §2.8.2 clause 2 / §22.8 / §28.4, v0.361): the
        // `!subst_.llvmTypes().empty()` clause this arm used to carry SKIPPED
        // the whole imported-generic arm when the constructed type was
        // instantiated at an OPEN type parameter (the `#732` all-unbound rule
        // in `lowerNew` installs no substitution for `new Other.Box<T>(v)`
        // inside a generic class's own body). The object was then allocated
        // with NO vtable word at all, and the scope-end disposal of the
        // `using var` local called through the calloc-zero:
        // `mov (%rbx),%rax; call *0x10(%rax)` → SIGSEGV on address 0x10 — the
        // #10507 crash, measured on a four-module build (an imported generic
        // class's method body in another module, called at T = int).
        //
        // §2.8.2 clause 2: "An external instantiation behaves identically to a
        // same-module instantiation of the same generic at the same
        // arguments." The same-module twin of that body installs the class's
        // own shared vtable (`vt$<T>`) at the same point, so the imported arm
        // must install one too — `buildImportedGenericVtable` mints it from
        // the exporter's metadata (§2.8.2 clause 1/3).
        if (llvm::GlobalVariable* vt =
                buildImportedGenericVtable(t, objectIsOfThisClass))
            builder_.CreateStore(vt, builder_.CreateStructGEP(st, obj, 0));
        // Imported generic fields have no AST initializers — calloc already
        // zeroed them.  No field-init loop is needed.
        return;
    }
    if (llvm::GlobalVariable* vt = specializedVtableFor(t)) {
        builder_.CreateStore(vt, builder_.CreateStructGEP(st, obj, 0));
    }
}


// fix #9448 (§22.8, v0.360): the RE-ENTRANCY GUARD around §22.8 step 2.
//
// THE DEFECT (issue #9448): a class whose OWN field initializer constructs an
// instance of its OWN class makes the COMPILER recurse forever and die with a
// SIGSEGV. The cycle is
//
//   lowerNew(K) → emitOwnFieldInit(K) → lowerExpr(the initializer)
//               → lowerNew(K) → emitOwnFieldInit(K) → …
//
// because the no-explicit-ctor construction path INLINES the class's own
// field-initializer sequence at the construction site, and the initializer
// itself contains a `new K()`. §22.8 (v0.360) ADMITS that initializer —
// "Field initializers may reference: … `new` expressions" — and forbids only
// the expressions that would observe `this`; `(new K()).ToString()` observes a
// DIFFERENT object, so the program is legal and the compiler must COMPILE it.
// A compiler crash is the worst possible answer: the diagnostic is lost and
// the exit status carries no information about the program.
//
// THE FIX: a RE-ENTRANT request — one for a class whose own field-initializer
// sequence is ALREADY being lowered — must not inline that sequence a second
// time. It CALLS the compiled per-class function that runs it
// (`ownFieldInitFnFor`), which runs the SAME sequence, so the nested
// construction still runs the class's own field initializers (§22.8: they run
// exactly once per instance construction, on every instance). The recursion
// becomes a CALL — the generated program's OWN runtime recursion, which is a
// question about the program, not about the compiler.
//
// The guard is reachable ONLY for a program that today CRASHES the compiler
// (a field initializer that constructs its own class, directly or through a
// cycle of classes), so no admitted program changes shape.
void Emitter::emitOwnFieldInit(const sema::TypeSymbol* t, llvm::Value* obj,
                               llvm::StructType* st) {
    // The key of this class's own-field-initializer sequence: the class and
    // its active type-argument signature (empty for a non-generic class). A
    // generic class's two instantiations are different layouts, so each is
    // its own sequence with its own compiled function.
    const std::string sig = ownFieldInitSubstSig(t);
    const auto key = std::make_pair(t, sig);
    if (ownFieldInitInProgress_.count(key)) {
        // The re-entrant request — see the comment above. The compiled
        // function reports a throwing field initializer the way every compiled
        // callee does: it leaves the exception in `bz_exc` and returns. The
        // pending check below routes THAT exception to the enclosing unwind
        // (the construction site's own cleanup block, §22.9), and only an
        // exception the call itself raised — a pre-existing in-flight one
        // (the #792 / #1468 "is-new" gate) — takes that edge.
        llvm::Function* fn = ownFieldInitFnFor(t, sig);
        llvm::Value* preExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "ofi.preexc");
        builder_.CreateCall(fn, {obj});
        llvm::Value* postExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "ofi.postexc");
        emitPendingCheckIf(builder_.CreateICmpNE(preExc, postExc, "ofi.raised"));
        return;
    }
    ownFieldInitInProgress_.insert(key);
    emitOwnFieldInitSeq(t, obj, st);
    ownFieldInitInProgress_.erase(key);
}


// §22.8 step 2 (#929/#930): run class `t`'s OWN field initializers and own
// EventSource allocations — NOT inherited ones. Per §22.8 the v0.73 order is
// base/chained ctor (step 1) → field initializers (step 2) → ctor body (step 3).
// This runs INSIDE the constructor AFTER the base chain (emitConstructorBody /
// inlineCtorBody), and at the no-explicit-ctor construction site after the base
// sequence, so a derived field initializer observes the fully-constructed base
// subobject (fixing the pre-v0.73 ordering where emitInstanceInit ran the whole
// hierarchy's field initializers at the `new` site, before any base ctor). Only
// `t`'s own storage is initialized here; each base level's own fields are
// initialized by that base's own constructor (or no-ctor construction sequence)
// reached through the base chain — so there is no double-init. `st` is
// classStruct(t) and `obj` points at the instance (base subobject at offset 0).
//
// fix #9448 (§22.8, v0.360): this is the sequence WITHOUT the re-entrancy
// guard — `emitOwnFieldInit` is the guarded entry point, and the compiled
// per-class function's body calls this one directly (calling the guard there
// would emit a call to the very function being built).
void Emitter::emitOwnFieldInitSeq(const sema::TypeSymbol* t, llvm::Value* obj,
                                  llvm::StructType* st) {
                                      LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    // fix-forward #8127 (§8.5 / §18.5, v0.355): a field initializer is lowered
    // with `currentThis_` = the new object, in whatever function the
    // construction site is in (`lowerNew`, `emitChainCall`,
    // `emitClassDeserialize`, a constructor body); record `t` as `this`'s type
    // for the initializers' duration, in this one place every construction
    // path reaches, so a `this` in an initializer is never typed from the
    // caller's state.
    ThisReceiverScope thisRecvScope(*this, t);
    // Own (non-inherited) instance storage only: `t`'s own non-static fields,
    // auto-properties, and instance event backing fields (sync + async per
    // §24 / #1176) — in declaration order (the same per-member shape
    // collectInstanceStorage records, minus the base-first recursion).
    std::vector<const sema::Symbol*> storage;
    for (const sema::Symbol* m : t->members) {
        auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
        if (fs && !isStaticField(fs)) { storage.push_back(m); continue; }
        // fix #3152 (§9.2/§22.8 step 2/§2.8.2 clause 1): the STORAGE predicate,
        // not the AST-only `hasAstAutoPropertyDecl`. `t` IS an imported
        // TypeSymbol here — measured: an imported GENERIC class monomorphized
        // by `lowerNew` reaches this function with `t->decl == nullptr` (an
        // imported NON-generic one does not; it replays its initializers
        // through the exporter's own `bz$<Type>$init`, #2452). With the
        // AST-only predicate the imported auto-property never entered
        // `storage`, so the two `m->decl == nullptr` replay branches below —
        // written FOR imported members (#2874's parsed-expr side table, #2524's
        // constant fold) — were dead for auto-properties while working for
        // fields. MEASURED: an imported `class Box<T>` with
        // `property W: int := 42;` and `private _f: int := 7;` returned 7 where
        // its character-identical single-module twin returned 49 — silent wrong
        // DATA, the field replayed and the auto-property read its §7.9 default.
        if (sema::isAutoPropertyStorageSymbol(m, ctx_)) {
            storage.push_back(m);
            continue;
        }
        if (auto* es = dynamic_cast<const sema::EventSymbol*>(m)) {
            // fix #2421 (§24/§2.8.2): eventIsStatic (decl-null fallback) —
            // an event on an IMPORTED base class was silently omitted from
            // own-field init before, so its backing EventSource slot was never
            // initialized by the importer's emitInstanceInit walk.
            if (!eventIsStatic(es)) storage.push_back(m);
        }
    }
    for (const sema::Symbol* m : storage) {
        const ast::Expr* init = nullptr;
        // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
        // fallback (ctx_.importedMemberType) runs right after this local
        // path when m->decl == nullptr. #3152
        if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl))
            init = fd->initializer.get();
        // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
        // fallback (ctx_.importedMemberType) runs right after this local
        // path when m->decl == nullptr. #3152
        else if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl))
            init = pd->autoInitializer.get();  // CG33: `property X := v;`
        // fix #2874 (§2.8.2 / §22.8 step 2, v0.240): an IMPORTED generic
        // class's instance field initializer whose `fieldInitText` (#2860)
        // re-parsed and sema-typed successfully at LOAD time — ModuleLoader
        // published the parsed ast::Expr* into `importedInstanceFieldInitExpr`
        // (a side table keyed by the imported FieldSymbol; the Expr* rides in
        // the loader's imported-AST arena so the pointer is valid for the
        // lifetime of this compilation). Use it as the field's `init` so the
        // standard lowering path below handles §5.1 widening, §23.1 nullable
        // wrap, §8.6 box, and §4.6 string/closure retention identically to a
        // locally-declared field's initializer. The decl stays null per
        // ModuleLoader.cpp's parse-and-attach contract — the imported-member
        // layout fallbacks (storageType / recordFieldType) still consult
        // `importedMemberType`. Set BEFORE the constant-fold replay so a
        // literal initializer that ALSO folds (e.g. `:= 5`) gets the same
        // single lowering path either way; the constant-fold replay below is
        // the legacy fast path for the historical carriage (#2351 only
        // carried `valueText` for static fields).
        if (!init && m->decl == nullptr) {
            if (const ast::Expr* parsedInit =
                    ctx_.importedInstanceFieldInitExpr(m)) {
                init = parsedInit;
            }
        }
        auto idxIt = fieldIndex_.find(m);
        if (!init && m->decl == nullptr) {
            // fix #2524: imported generic no-ctor bases are monomorphized here,
            // so replay their constant-foldable wire initializer locally.
            bool replayed = false;
            const std::string* text = ctx_.importedConstValue(m);
            if (text && !text->empty() && idxIt != fieldIndex_.end()) {
                const sema::TypeRef* rt = ctx_.importedMemberType(
                    dynamic_cast<const sema::MemberSymbol*>(m));
                llvm::Type* slotTy = st->getElementType(idxIt->second);
                if (llvm::Value* v = foldImportedConstText(*text, rt)) {
                    if (v->getType() == slotTy) {
                        builder_.CreateStore(
                            v, builder_.CreateStructGEP(st, obj,
                                                        idxIt->second));
                        replayed = true;
                    }
                }
            }
            // fix #2860 (§2.8.2 "No restrictions beyond visibility" / §7.9 /
            // §22.13, v0.240): the field HAS an initializer in the exporting
            // module (that is exactly what `importedInstanceFieldInitText` says,
            // ModuleMetadataBuilder) and nothing above put a value in its slot.
            // An imported GENERIC class exports no `bz$<Type>$init` to run it,
            // and only a constant-foldable initializer crosses as `valueText` —
            // so the field would be left at its §7.9 default with no diagnostic
            // at any severity. For an `owned` / non-nullable reference field
            // that default is the null watermark, which §22.13 itself calls out
            // as raising NullReferenceException in checked-disposal mode and
            // being undefined behaviour to use unchecked. §2.8.2 governs the
            // outcome: "An implementation unable to carry some body shape in its
            // interface format must reject the export, or the import, with a
            // diagnostic naming the shape; it must not alter the instantiation's
            // semantics." Name the shape here, at the construction site that
            // would have observed the wrong value — so a module that imports
            // such a generic without ever constructing it still builds. The
            // guard is category-BLIND: it asks whether a value actually reached
            // the slot, not which initializer shapes are foldable.
            // `idxIt != end()` is required as well: a member with no slot in
            // THIS struct is not one this walk is responsible for, and
            // complaining about it would be a false reject.
            //
            // fix #2874 (§2.8.2 / §22.8 step 2, v0.240): the diagnostic also
            // gates on `!init`, so a successful load-time reconstruction
            // (which sets `init` from `importedInstanceFieldInitExpr` above)
            // FALLS THROUGH to the standard init lowering below — running the
            // initializer importer-side, which is the strictly better outcome
            // §2.8.2 wants over the construction-site reject. A failed
            // reconstruction (or one that lowered to null) leaves `init`
            // null and the diagnostic still fires — strictly smaller failure
            // surface than pre-#2874, when EVERY non-constant instance
            // initializer was rejected.
            if (!replayed && !init && idxIt != fieldIndex_.end()) {
                if (const std::string* initText =
                        ctx_.importedInstanceFieldInitText(m)) {
                    const sema::TypeSymbol* owner =
                        dynamic_cast<const sema::MemberSymbol*>(m)
                            ? dynamic_cast<const sema::MemberSymbol*>(m)->parent
                            : nullptr;
                    // fix #2874 (§17.14 / §2.8.2, v0.240): the message used to
                    // assert "only a compile-time-constant initializer crosses
                    // ... and this one does not", which is NOT TRUE of every
                    // initializer that reaches here. §17.14 admits
                    // floating-point literals, `if` expressions with constant
                    // branches, and constant `string` concatenation, and none of
                    // those fold on the carriage path (#2898's fold is
                    // integer-only by `sema::foldIntConst`'s domain) — so
                    // `:= 1.5 + 0.5`, a §17.14 constant expression by the
                    // section's own list, was told it is not one. Say what is
                    // actually true: it did not fold. Whether that is because it
                    // is not a constant expression or because this
                    // implementation cannot yet fold that constant expression is
                    // the distinction #2874 tracks, and naming the issue is more
                    // useful than a claim the reader can falsify.
                    ctx_.diagnostics().report(
                        Severity::Error, importedFieldInitDiagLoc_,
                        "constructing imported generic `" +
                            std::string(owner ? owner->name : t->name) +
                            "<...>` cannot run the initializer of its field `" +
                            std::string(m->name) + "` (`:= " + *initText +
                            "`): a generic exports no per-type initializer "
                            "function, so an initializer crosses the module "
                            "boundary only as a constant VALUE folded into the "
                            "interface, and this one did not fold — it is "
                            "either not a \xC2\xA7""17.14 compile-time-constant "
                            "expression, or one this implementation cannot yet "
                            "fold (#2874). Per \xC2\xA7""2.8.2 this construction "
                            "is rejected rather than silently leaving the field "
                            "at its \xC2\xA7""7.9 default (#2860)");
                }
            }
            // fix #2874 (§2.8.2 / §22.8 step 2, v0.240): a successful
            // load-time reconstruction set `init` above, so this loop
            // iteration falls through to the standard init lowering path —
            // the initializer RUNS, exactly as it does for a locally-
            // declared field. Only the no-init case (no source initializer,
            // or one the reconstruction path could not parse) takes the
            // `continue` and leaves the field at its §7.9 default.
            if (!init) continue;
        }
        if (!init) continue;  // no initializer → calloc-zeroed
        if (idxIt == fieldIndex_.end()) continue;
        // §15.1 / §16: collection literal `[e1, e2, …]` initializer.
        // Build the array in-place via GEP into the field slot.
        if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(init);
            cl && !cl->isDict) {
            // #465 / §15.4: a HEAP-collection field (`Array<T>` etc.) lowers to a
            // bare `ptr` slot, not an inline `[N x elem]` ArrayType — the flat GEP
            // below would be malformed (or, when the dyn_cast misses, the field is
            // silently left null → crash on first use). Materialize a real heap
            // collection (same bz_array_alloc + bz_array_add as `new`/`.Add`) and
            // store the pointer into the field slot.
            const sema::TypeRef* fieldRt = nullptr;
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl))
                if (fd->type) fieldRt = ctx_.resolvedType(*fd->type);
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl))
                if (pd->type) fieldRt = ctx_.resolvedType(*pd->type);
            // fix #2874 (§2.8.2 / §22.8, v0.240): for an IMPORTED field
            // (m->decl == nullptr) the field's declared TypeRef rides
            // ctx_.importedMemberType(m). Without this fallback the §23.1
            // nullable-value wrap, the §8.6 Object/interface box, the §15.4
            // collection-literal materialization, and the §5.1 widening all
            // see a null `fieldRt` — and the lowering either stores a bare
            // scalar over a {i8,T} slot (clobbering hasValue, the (c)
            // symptom of #2860), omits the box (storing bits as a pointer),
            // or treats a heap-collection slot as an inline array (malformed
            // IR / null). Same fallback every site below uses; see also
            // recordFieldType (LlvmBackend_String.cpp) which lights up the
            // §4.6 / §8.6 store-side retain and dispose-side release for the
            // same predicate.
            if (!fieldRt) {
                if (auto* ms = dynamic_cast<const sema::MemberSymbol*>(m))
                    if (ms->decl == nullptr)
                        fieldRt = ctx_.importedMemberType(ms);
            }
            if (fieldRt) {
                if (llvm::Value* arr =
                        materializeHeapCollectionLiteral(cl, fieldRt)) {
                    builder_.CreateStore(
                        arr, builder_.CreateStructGEP(st, obj, idxIt->second));
                    continue;
                }
                // #559: if the field is a hash-backed Set/OwningSet and
                // materializeHeapSetLiteral returned null (unrecognised element
                // type), do NOT fall through to the inline-array GEP path below —
                // that path treats the Set `ptr` field as a struct → malformed IR.
                if (isCollectionTypeName(fieldRt)) {
                    std::string_view cn =
                        fieldRt->astNode && fieldRt->astNode->name &&
                        !fieldRt->astNode->name->parts.empty()
                            ? fieldRt->headName()
                            : std::string_view{};
                    if (cn == "Set" || cn == "OwningSet")
                        continue;  // safe no-op; sema already diagnosed the type
                }
            }
            if (cl->elements.empty()) continue;
            llvm::Value* fieldGep =
                builder_.CreateStructGEP(st, obj, idxIt->second);
            llvm::Type* fieldTy = st->getElementType(idxIt->second);
            if (auto* aty = llvm::dyn_cast<llvm::ArrayType>(fieldTy)) {
                llvm::Type* elemTy = aty->getElementType();
                for (std::size_t i = 0; i < cl->elements.size(); ++i) {
                    if (!cl->elements[i]) continue;
                    llvm::Value* ev = lowerCollectionElementAtTargetType(
                        *cl->elements[i],
                        fieldRt ? fieldRt->arrayElement : nullptr);
                    ManagedValue evMv = followManaged(ManagedValue{}, ev);  // #9543 step F1
                    if (!ev) {
                        // fix #3712 (§3.2 / §15.1 / §17.11, v0.286): a
                        // UNIT-typed element is not a lowering failure — see
                        // lowerCollectionLiteralElementOrUnitNull (hoisted
                        // from fix #3528's local-decl guard).
                        ev = lowerCollectionLiteralElementOrUnitNull(
                            *cl->elements[i], elemTy);
                        if (!ev) {
                            // #1386: ICE — lowerExpr returned null for an
                            // instance field inline-array initializer element.
                            ctx_.diagnostics().report(
                                Severity::Error, cl->elements[i]->span.begin,
                                "internal: lowerExpr returned null for "
                                "instance field inline-array initializer "
                                "element — #1386");
                            continue;
                        }
                    }
                    // fix #10761 (§5.1 / §15.4 / §15.1, v0.361): the ONE element conversion
                    // (see lowerLocalDecl's inline-array literal arm, #10620).
                    ev = inlineArraySlotValue(ev, (fieldRt && fieldRt->kind == sema::TypeRef::Kind::InlineArray) ? fieldRt->arrayElement : nullptr,
                                                         cl->elements[i].get());
                    if (ev->getType() != elemTy &&
                        ev->getType()->isIntegerTy() &&
                        elemTy->isIntegerTy()) {
                        unsigned eb = ev->getType()->getIntegerBitWidth();
                        unsigned db = elemTy->getIntegerBitWidth();
                        ev = db > eb ? builder_.CreateSExt(ev, elemTy)
                                     : builder_.CreateTrunc(ev, elemTy);
                    }
                    // fix #4427 / #4335 / #4317 (§15.1 / §8.6, v0.298): the
                    // sibling of #4335's local-decl-init inline-array
                    // store fix — the field-init / property-init branch of
                    // this `emitOwnFieldInit` walk. The issue's literal
                    // repro `public Items: [1]IHolder := [new
                    // RecHolder("x")];` SIGSEGVs because this per-element
                    // store loop never calls `boxForTarget`: the record's
                    // raw (unboxed) bytes (an 8-byte string fat-pointer
                    // word for `RecHolder(V: string)`) are stored directly
                    // into the box-pointer-shaped slot, and a later
                    // `.GetV()` dispatch reads those bytes as
                    // `{vtable*, rc, payload}` and walks off the tiny
                    // string global. Mirror the lowerLocalDecl call
                    // (`boxForTarget(ev, elemSemaTy, cl->elements[i].get())`)
                    // exactly: `fieldRt` is the field's DECLARED sema
                    // TypeRef (from `fd->type` / `pd->type`, with the
                    // #2874 imported fallback applied above), so its
                    // `arrayElement` is the interface element TypeRef that
                    // `boxForTarget`'s `isObjectOrInterfaceTarget` predicate
                    // needs to recognise this as a boxing site. `fieldRt`
                    // itself cannot be null here: this whole branch is
                    // gated on `if (fieldRt) { … }` (line ~11565), and the
                    // `arrayElement` read is gated on the
                    // `fieldRt->kind == InlineArray` predicate (defense in
                    // depth against an unexpected semantic kind). The same
                    // `boxForTarget` is a no-op for a CLASS element
                    // (already a bare pointer, `isBoxableValueType` false)
                    // and for any non-Object/interface element type, so
                    // every already-working shape is unaffected — see the
                    // `*_class_element_unaffected_control` rows in #4335's
                    // test file for the analogous controls.
                    {
                        const sema::TypeRef* elemSemaTy =
                            (fieldRt &&
                             fieldRt->kind ==
                                 sema::TypeRef::Kind::InlineArray)
                                ? fieldRt->arrayElement
                                : nullptr;
                        ev = boxForTarget(ev, elemSemaTy,
                                          cl->elements[i].get());
                    }
                    // fix #10776 (§15.1 / §28.9, v0.362): an inline `[N]F` field
                    // element adopts the statement temp that minted it: the
                    // field outlives the temp's end-of-statement release. A
                    // borrowed read keeps the pre-fix bare alias.
                    if (protoUniformFn() && elemTy == ptrTy() &&
                        cl->elements[i] && isFnValuedExpr(*cl->elements[i]))
                        forwardIfParked(followManaged(evMv, ev));
                    // fix #10766 (§5.1 / §15.1 / §7.2, v0.361): a `[N]T?` field
                    // element is the carrier `{i8 hasValue, T}` — the static
                    // arm above and the local-decl arm wrap through
                    // `coerceToNullableSlot`; this arm stored the bare payload
                    // (or a null pointer) over it, so `[5, null, 7]` read 0.
                    builder_.CreateStore(
                        coerceToNullableSlot(elemTy, ev),
                        builder_.CreateGEP(fieldTy, fieldGep,
                            {builder_.getInt32(0), builder_.getInt32(i)}));
                }
            }
            continue;
        }
        // #538 / stdlib §4.8: dictionary literal `["k1":v1, "k2":v2, …]` as a
        // field initializer.  Same root cause as #534 (local-decl context): the
        // old `!cl->isDict` guard caused dict literals to fall through to
        // lowerExpr, which returns null for CollectionLiteralExpr → field left
        // null → crash on first dict access.  Route through the same
        // materializeHeapDictLiteral helper that #534 wired for local-decls.
        if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(init);
            cl && cl->isDict && !cl->keys.empty()) {
            const sema::TypeRef* fieldRt = nullptr;
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl))
                if (fd->type) fieldRt = ctx_.resolvedType(*fd->type);
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl))
                if (pd->type) fieldRt = ctx_.resolvedType(*pd->type);
            // fix #2874 (§2.8.2 / §22.8, v0.240): for an IMPORTED field
            // (m->decl == nullptr) the field's declared TypeRef rides
            // ctx_.importedMemberType(m). Without this fallback the §23.1
            // nullable-value wrap, the §8.6 Object/interface box, the §15.4
            // collection-literal materialization, and the §5.1 widening all
            // see a null `fieldRt` — and the lowering either stores a bare
            // scalar over a {i8,T} slot (clobbering hasValue, the (c)
            // symptom of #2860), omits the box (storing bits as a pointer),
            // or treats a heap-collection slot as an inline array (malformed
            // IR / null). Same fallback every site below uses; see also
            // recordFieldType (LlvmBackend_String.cpp) which lights up the
            // §4.6 / §8.6 store-side retain and dispose-side release for the
            // same predicate.
            if (!fieldRt) {
                if (auto* ms = dynamic_cast<const sema::MemberSymbol*>(m))
                    if (ms->decl == nullptr)
                        fieldRt = ctx_.importedMemberType(ms);
            }
            if (fieldRt) {
                if (llvm::Value* tbl = materializeHeapDictLiteral(cl, fieldRt)) {
                    builder_.CreateStore(
                        tbl, builder_.CreateStructGEP(st, obj, idxIt->second));
                    continue;
                }
            }
        }
        llvm::Value* v = lowerExpr(*init);
        // #9543 step F1: the initializer's value with its cleanup's handle.
        const ManagedValue initMv = followManaged(ManagedValue{}, v);
        if (!v) {
            // #1386: ICE — lowerExpr returned null for an instance
            // field/property initializer; the expression kind is unhandled.
            ctx_.diagnostics().report(
                Severity::Error, init->span.begin,
                "internal: lowerExpr returned null for instance "
                "field/property initializer — #1386");
            continue;
        }
        // §5.1: an int initializer for a wider numeric field is implicitly
        // widened — convert before the store so the field holds the value, not
        // the int's raw bits (issue #408 / #410).
        //
        // fix #2903 (§5.1 "Constant narrowing" / §7.2 / §23.1, v0.240): and for
        // a NARROWER field, narrowed — this was `coerceNumericToType`, which is
        // the widening direction only, so `public _q: byte := 200;` stored the
        // literal's i32 over the 1-byte slot and `public _q: byte? := 200;`
        // stored it over the 2-byte `{i8,i8}` slot. `store i32` into a
        // narrower slot is VALID IR under opaque pointers, so nothing caught
        // it. See coerceInitializerToSlot's declaration comment.
        v = coerceInitializerToSlot(v, st->getElementType(idxIt->second),
                                    isUnsignedTargetExpr(*init));
        // per §23.1 (#1169) / §7: a field or auto-property of nullable VALUE type
        // (`int? := 42`, `bool? := true`, a nullable record `Pt? := new Pt(3,4)`)
        // lowers to a tagged {i8 hasValue; T value} slot, but the initializer is
        // the bare inner T (or already T?). Without wrapping, the bare scalar is
        // stored over the {i8,T} slot — clobbering the hasValue byte and leaving
        // the value half stale (present-but-zero reads). Wrap/widen to the tagged
        // struct exactly as a constructor-body assignment and the method-return
        // path (coerceReturnToNullableValue) do. A reference-typed nullable
        // (`string? := "hi"`) is NOT a value type, so isNullableValueTy is false
        // and this is skipped; an initializer already of type T? round-trips
        // unchanged (coerceReturnToNullableValue returns it as-is).
        {
            const sema::TypeRef* fieldRt = nullptr;
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl))
                if (fd->type) fieldRt = ctx_.resolvedType(*fd->type);
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl))
                if (pd->type) fieldRt = ctx_.resolvedType(*pd->type);
            // fix #2874 (§2.8.2 / §22.8, v0.240): for an IMPORTED field
            // (m->decl == nullptr) the field's declared TypeRef rides
            // ctx_.importedMemberType(m). Without this fallback the §23.1
            // nullable-value wrap, the §8.6 Object/interface box, the §15.4
            // collection-literal materialization, and the §5.1 widening all
            // see a null `fieldRt` — and the lowering either stores a bare
            // scalar over a {i8,T} slot (clobbering hasValue, the (c)
            // symptom of #2860), omits the box (storing bits as a pointer),
            // or treats a heap-collection slot as an inline array (malformed
            // IR / null). Same fallback every site below uses; see also
            // recordFieldType (LlvmBackend_String.cpp) which lights up the
            // §4.6 / §8.6 store-side retain and dispose-side release for the
            // same predicate.
            if (!fieldRt) {
                if (auto* ms = dynamic_cast<const sema::MemberSymbol*>(m))
                    if (ms->decl == nullptr)
                        fieldRt = ctx_.importedMemberType(ms);
            }
            if (fieldRt && isNullableValueTy(fieldRt))
                v = coerceReturnToNullableValue(v, fieldRt,
                                                isUnsignedTargetExpr(*init));
        }
        // fix #2500 (§8.6 / §28.9, v0.236): a CLASS Object/interface field or
        // auto-property with a value-typed initializer (`f: Object := 1`,
        // `property V: Object := Pt(...)`) must BOX the initializer before
        // storing — the field's slot is `ptr` (a box pointer once the disposer's
        // bz_box_release touches it via isBoxStorageMember), but lowerExpr
        // returns the bare scalar/struct. Pre-fix the raw value was stored
        // verbatim (e.g. the integer 1 as bits), so emitDisposerCore's later
        // bz_box_release on that raw non-pointer crashed (SEGV calling
        // bz_box_release(0x1)), and any later field read saw garbage. This is
        // the field-initializer twin of the §8.6 boxing the direct-assignment
        // path already does (LlvmBackend_Stmts.cpp `boxForTarget` at the `:=`
        // store site) and the constructor-body field-store path
        // (lowerBoxFieldStore). boxForTarget is a no-op for a reference-typed
        // initializer (a class instance assigned to Object stays a bare ptr) and
        // for an already-pointer source, so only boxable VALUE initializers are
        // wrapped. Gated to CLASS — a RECORD's Object field is a borrow the
        // record does not own (§9: "the record does not own what [reference
        // fields] point to"; §9.7 — no disposer), matching the class-only gate
        // on every retain/release helper below.
        if (t->kind == ast::TypeDeclKind::Class) {
            const sema::TypeRef* fieldRt = nullptr;
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl))
                if (fd->type) fieldRt = ctx_.resolvedType(*fd->type);
            // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
            // fallback (ctx_.importedMemberType) runs right after this local
            // path when m->decl == nullptr. #3152
            if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl))
                if (pd->type) fieldRt = ctx_.resolvedType(*pd->type);
            // fix #2874 (§2.8.2 / §22.8, v0.240): for an IMPORTED field
            // (m->decl == nullptr) the field's declared TypeRef rides
            // ctx_.importedMemberType(m). Without this fallback the §23.1
            // nullable-value wrap, the §8.6 Object/interface box, the §15.4
            // collection-literal materialization, and the §5.1 widening all
            // see a null `fieldRt` — and the lowering either stores a bare
            // scalar over a {i8,T} slot (clobbering hasValue, the (c)
            // symptom of #2860), omits the box (storing bits as a pointer),
            // or treats a heap-collection slot as an inline array (malformed
            // IR / null). Same fallback every site below uses; see also
            // recordFieldType (LlvmBackend_String.cpp) which lights up the
            // §4.6 / §8.6 store-side retain and dispose-side release for the
            // same predicate.
            if (!fieldRt) {
                if (auto* ms = dynamic_cast<const sema::MemberSymbol*>(m))
                    if (ms->decl == nullptr)
                        fieldRt = ctx_.importedMemberType(ms);
            }
            v = boxForTarget(v, fieldRt, init);
        }
        // #429 / §4.6 / §28.9: a CLASS string field / auto-property initializer
        // gives the field its own reference, like a later assignment. The field
        // is calloc-zeroed (null) before this, so there is no old value to
        // release. A fresh +1 producer is TRANSFERRED (no retain); anything else
        // (a literal sentinel — a no-op retain; a borrow / call) is RETAINED so
        // the field's count is independent. The disposal release
        // (emitOwnedFieldDisposals) balances it either way (no UAF, no leak).
        // emitInstanceInit runs only for CLASS construction (records use the
        // by-value path in lowerNew, whose string fields are borrows, §9).
        if (v->getType()->isPointerTy() && isStringStorageMember(m) &&
            !isPlusOneStringProducer(init))
            refs_->emitStringRetain(v);
        // fix #4965 (§4.6 / §28.9 / §14.1, v0.307): a bare-`T` field
        // initializer at `T = string` — the initializer is `T`-typed, so it is
        // never a recognised producer: always retain (a spurious retain only
        // leaks). The specialized disposer releases it.
        else if (v->getType()->isPointerTy() &&
                 isTypeParamStringStorageMember(m))
            refs_->emitStringRetain(v);
        // #429 (closure FIELD-STORE category) / §27.5 / §28.9: a CLASS closure
        // field / auto-property initializer gives the field its own reference,
        // like a later assignment. The field is calloc-zeroed (null) before
        // this, so there is no old value to release. A fresh +1 producer
        // (lambda / method-ref / user closure-returning call) is TRANSFERRED
        // (no retain); anything else is RETAINED so the field's count is
        // independent of the source's. The disposal release
        // (emitOwnedFieldDisposals) balances it either way (no UAF, no leak).
        // emitInstanceInit runs only for CLASS construction (records use the
        // by-value path in lowerNew, whose function fields are borrows, §9).
        if (v->getType()->isPointerTy() && isClosureStorageMember(m))
            retainFnValue(followManaged(initMv, v));
        // fix #5389 (§23.1 / §28.9, v0.314): a bare-`T` auto-property
        // initializer at `T = function type` — the initializer is `T`-typed,
        // so it is never a recognised producer: always retain (a spurious retain
        // only leaks). The specialized disposer releases it.
        else if (v->getType()->isPointerTy() &&
                 isTypeParamFunctionStorageMember(m)) {
            retainFnValue(followManaged(initMv, v));
        }
        // #429 (box FIELD-STORE category) / §8.6 / §28.9: a CLASS Object/
        // interface field / auto-property initializer that stores a boxable
        // value gives the field its own reference, like a later assignment.
        // The field is calloc-zeroed (null) before this, so there is no old
        // value to release (no bz_box_release needed here). A fresh +1 producer
        // (a boxable value source: boxForTarget creates a fresh rc=1 box, or a
        // box-return method call whose callee's boxForTarget produced the box)
        // is TRANSFERRED (no extra retain — its single reference flows into the
        // field). Anything else (a borrow — a local / param / field that holds
        // a box but whose +1 belongs to its own slot) is RETAINED via
        // bz_box_retain so the field's count is independent. The disposal
        // release (emitDisposerCore box field loop) balances it. Gated on
        // isBoxStorageMember (populated by collectBoxStorageFields) so ONLY
        // fields confirmed to always hold boxes are touched — a class-reference
        // initializer for a field that sometimes holds class refs is excluded.
        // emitInstanceInit runs only for CLASS construction (records use the
        // by-value path in lowerNew, whose Object fields are borrows, §9).
        if (v->getType()->isPointerTy() && isBoxStorageMember(m)) {
            const sema::TypeRef* srcTy = ctx_.exprType(*init);
            bool isProducer =
                (srcTy && (isBoxableValueType(srcTy) || isNullableValueTy(srcTy))) ||
                isUserMethodBoxReturnCall(init);
            if (!isProducer)
                refs_->emitBoxRetain(v);
            // Record in boxStorageFields_ so disposal is armed. The field is
            // already in boxStorageFields_ from collectBoxStorageFields; this
            // re-insert is a no-op but makes it explicit.
            boxStorageFields_.insert(static_cast<const void*>(m));
        }
        // fix #2778 / §28.6 / §29.7 (v0.NNN): a CLASS field or auto-property
        // typed as the pure (declaration-less) `IEnumerable<T>` interface
        // (built-in iterator format — §29.11 vtable dispatch) must store a
        // vtable-backed enumerator, NOT the raw collection pointer. The
        // local-decl path (lowerLocalDecl ~12860) wraps an `Array<T>`/
        // `Stack<T>`/`Queue<T>`/`Set<T>`/`LinkedList<T>`/user-class source as a
        // vtable-backed wrapper before the slot init, and the return-coercion
        // path (wrapAsIEnumerableForTarget ~7555) wraps on the RETURN edge;
        // the field-init path was missing the same primitive. Pre-fix the
        // slot held a raw `bz_array_t*` / `bz_llist_t*` / etc. whose first
        // word is the backing's count field, not a vtable pointer, and the
        // §29.7 iterator-vtable slot-1 Dispose at owner disposal read the
        // count bits as a function pointer → SIGSEGV. Mirror the local-decl /
        // return-coercion wrap at the field-init site: declared target type
        // is the wrap-creator's gate (headName=="IEnumerable"), source type
        // is the initializer's exprType. A null initializer source passes
        // through unchanged (the wrap-creator returns null for a null input);
        // an already-`IEnumerable<T>` source passes through unchanged
        // (wrap-creator keys on the headName mismatch). Gated on the field's
        // enclosing TypeDecl being a Class — a record's reference fields are
        // borrows with no disposer (§9/§9.7), and a static field's slot is
        // program-lifetime storage (no slot-1 Dispose), so neither can reach
        // the §29.7 broken shape.
        if (v && t->kind == ast::TypeDeclKind::Class) {
            // Static fields are program-lifetime storage with no slot-1
            // Dispose (§22.13), so they never reach the §29.7 broken shape;
            // exclude them from the wrap so a static `IEnumerable<T>` field
            // initializer still stores the raw value (the canonical pattern).
            bool isStatic = false;
            if (auto* fs = dynamic_cast<const sema::FieldSymbol*>(m))
                isStatic = isStaticField(fs);
            if (!isStatic) {
                const sema::TypeRef* fieldTy = nullptr;
                // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
                // fallback (ctx_.importedMemberType) runs right after this local
                // path when m->decl == nullptr. #3152
                if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl))
                    if (fd->type) fieldTy = ctx_.resolvedType(*fd->type);
                // SEAM-ACCESSOR: emitOwnFieldInit's documented #2874 imported
                // fallback (ctx_.importedMemberType) runs right after this local
                // path when m->decl == nullptr. #3152
                if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl))
                    if (pd->type) fieldTy = ctx_.resolvedType(*pd->type);
                if (!fieldTy && m->decl == nullptr) {
                    if (auto* ms = dynamic_cast<const sema::MemberSymbol*>(m))
                        fieldTy = ctx_.importedMemberType(ms);
                }
                if (fieldTy && isVtableBackedIEnumerableType(fieldTy))
                    v = wrapAsIEnumerableForTarget(
                        v, fieldTy, init,
                        /*ownLazyPipeline=*/true,
                        /*outWrapMade=*/nullptr,
                        /*srcOwnedByCallee=*/
                        returnSourceIsCalleeOwnedCollection(init));
            }
        }
        // fix #6170 step 3 (§28.9 / §35.4, v0.338): a value-like choice field
        // that owns its strings takes its own references to the initializer's
        // value. The slot is calloc-zeroed, so there is nothing to release.
        if (v && t->kind == ast::TypeDeclKind::Class)
            if (const sema::TypeRef* vrt = valueLikeChoiceFieldOwnerType(m)) {
                TypeSubstitution::Scope subst(subst_, recordBindings(vrt));
                if (v->getType() == choiceStruct(vrt->declaration))
                    retainValueLikeChoiceValue(init, v, vrt);
                else
                    ctx_.diagnostics().report(
                        Severity::Error, init->span.begin,
                        "internal: value-like choice field initializer has an "
                        "unexpected value type (#6170)");
            }
        builder_.CreateStore(
            v, builder_.CreateStructGEP(st, obj, idxIt->second));
    }

    // per §24: initialize each instance event's backing EventSource<T> slot
    // to a fresh, empty source during construction.
    for (const sema::Symbol* m : storage) {
        if (!dynamic_cast<const sema::EventSymbol*>(m)) continue;
        auto idxIt = fieldIndex_.find(m);
        if (idxIt == fieldIndex_.end()) continue;
        auto* newFn = runtime_.declare("bz_event_source_new", ptrTy(), {});
        llvm::Value* esrc = builder_.CreateCall(newFn, {});
        builder_.CreateStore(
            esrc, builder_.CreateStructGEP(st, obj, idxIt->second));
    }
}


// fix #9448 (§22.8, v0.360): the compiled per-class "own field initializers"
// function — the escape from the §22.8 step-2 re-entrancy (see
// `emitOwnFieldInit`). `void(ptr this)`: the instance whose own field
// initializers the function runs.
//
// Created on demand — the FIRST re-entrant request for the class — and cached
// per class and per instantiation (a generic class's instantiations have
// different layouts, so each needs its own function; the signature is the
// active type-argument substitution, `ownFieldInitSubstSig`).
//
// The body is emitted HERE, at the first re-entrant request, rather than at
// the end of the module: the sequence must be lowered under the ACTIVE
// type-argument substitution (a generic instantiation's field initializer
// lowers against its own concrete types), and the substitution is active at
// the construction site that asked for it.
llvm::Function* Emitter::ownFieldInitFnFor(const sema::TypeSymbol* t,
                                          const std::string& sig) {
    const auto key = std::make_pair(t, sig);
    auto it = ownFieldInitFns_.find(key);
    if (it != ownFieldInitFns_.end()) return it->second;

    auto* fnType = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                           {ptrTy()}, /*isVarArg=*/false);
    // The name mirrors the `bz$<Type>$…` convention of the other per-type
    // entry points (`bz$<Type>$init`, `bz$<Type>$ctor`, …); the instantiation
    // signature disambiguates a generic class's instantiations.
    std::string name = "bz$" + type_identity::mangledTypeName(t) + "$ownfields";
    if (!sig.empty()) name += "$" + sig;
    auto* fn = llvm::Function::Create(fnType, llvm::GlobalValue::InternalLinkage,
                                      name, module_.get());
    // REGISTER BEFORE the body is emitted: the body lowers the very
    // initializer that asks for this class again, and that nested request
    // must find this function (and emit a CALL to it — the recursion becomes
    // a runtime call, not another inline).
    ownFieldInitFns_[key] = fn;
    emitOwnFieldInitFnBody(t, fn, sig);
    return fn;
}


// fix #9448 (§22.8, v0.360): the body of the compiled per-class function —
// the class's OWN field-initializer sequence (§22.8 step 2) in its own LLVM
// function, so a construction that re-enters the sequence CALLS it instead of
// inlining it a second time.
//
// The frame is a fresh one, exactly like the compiled static-field
// initializer's (`genericInstSfinitFn`): the per-function emitter state is
// saved and restored around the body, so the enclosing frame's locals,
// parameters, disposal stack, unwind target and exception state are untouched.
//
// The class is marked "in progress" for the body's duration: the nested
// `new K()` inside the initializer asks for K's own field initializers again,
// and that request must become a CALL to THIS function (a direct recursive
// call — the function is already declared), not another inline.
void Emitter::emitOwnFieldInitFnBody(const sema::TypeSymbol* t,
                                     llvm::Function* fn,
                                     const std::string& sig) {
    // Save/restore the per-function emitter state — the same list (and the
    // same reasons) as `genericInstSfinitFn`'s lazy build: this body lowers
    // USER code (the field initializers) in a frame of its own.
    llvm::Function* savedFn = currentFn_;
    llvm::BasicBlock* savedInsert = builder_.GetInsertBlock();
    llvm::Value* savedThis = currentThis_;
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRef = refParams_;
    auto savedOutOwned = outOwnedRecipients_;
    auto savedDispose = disposeStack_;
    PendingLambdaCellsScope pendingLambdaCells(*this);
    auto savedLoop = loopStack_;
    auto savedFinally = finallyStack_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::string_view savedCaughtName = currentCaughtName_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;
    const ast::Type* savedRetNode = currentReturnTypeNode_;

    // Fresh per-function state.
    currentFn_ = fn;
    currentReturnTypeNode_ = nullptr;
    currentThis_ = &*fn->args().begin();
    locals_.clear();
    paramSlots_.clear();
    refParams_.clear();
    outOwnedRecipients_.clear();
    disposeStack_.clear();
    loopStack_.clear();
    finallyStack_.clear();
    propagateBB_ = nullptr;
    unwindTarget_ = nullptr;
    currentCaughtExc_ = nullptr;
    currentCaughtName_ = {};
    unwindScopeDepth_ = 0;
    diverged_ = false;

    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", fn));

    // §22.8 step 2: the class's own field initializers (and own event
    // allocations) — the SAME sequence the construction site runs inline.
    // The class is marked in progress so a nested construction of the same
    // class inside an initializer CALLS this function instead of inlining the
    // sequence again (the §22.8 cycle of issue #9448).
    ownFieldInitInProgress_.insert(std::make_pair(t, sig));
    emitOwnFieldInitSeq(t, currentThis_, classStruct(t));
    ownFieldInitInProgress_.erase(std::make_pair(t, sig));

    builder_.CreateRetVoid();

    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals);
    paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRef);
    outOwnedRecipients_ = std::move(savedOutOwned);
    disposeStack_ = std::move(savedDispose);
    loopStack_ = std::move(savedLoop);
    finallyStack_ = std::move(savedFinally);
    propagateBB_ = savedProp;
    unwindTarget_ = savedUnwind;
    currentCaughtExc_ = savedCaught;
    currentCaughtName_ = savedCaughtName;
    unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    currentReturnTypeNode_ = savedRetNode;
    if (savedInsert) builder_.SetInsertPoint(savedInsert);
}


// fix #9448 (§22.8, v0.360): the signature of the ACTIVE type-argument
// substitution for `t` — empty for a non-generic class, and the mangled type
// arguments (in the class's own parameter order) for a generic one. It is the
// per-instantiation half of the compiled function's cache key: two
// instantiations of one generic class have different layouts, so each needs
// its own compiled "own field initializers" function.
std::string Emitter::ownFieldInitSubstSig(const sema::TypeSymbol* t) {
    if (!t || t->genericParams.empty()) return {};
    std::string sig;
    for (const sema::Symbol* p : t->genericParams) {
        if (!p) continue;
        sig += "_" + type_identity::mangleTypeRefForSymbol(
                            subst_.semaTypes().count(p->name)
                                ? subst_.semaTypes().at(p->name)
                                : nullptr);
    }
    return sig;
}


// §2.5 / §2.6 / §22.8 (issue #328 item 2+3): emit the exported
// `bz$<Type>$init(ptr this)` for a public, non-generic class. Its body just runs
// emitInstanceInit on the incoming `this`, so a cross-module `new` of this type
// performs §22.8 step-1+2 (vtable install + field initializers, foldable or not)
// by linking to this function. Only public non-generic classes are emitted: a
// generic template's initialization is per-instantiation (not a stable linkable
// symbol) and a non-public type is not part of the importable construction
// surface, so neither needs (or gets) an exported init. The in-module `new` site
// keeps inlining emitInstanceInit directly, so this function is dead code within
// a single-module build (no double-init) — it exists only for cross-module
// callers.
void Emitter::emitInstanceInitFunction(const sema::TypeSymbol* ts) {
    auto it = initFns_.find(ts);
    if (it == initFns_.end()) return;  // not an exported init
    llvm::Function* fn = it->second;
    if (fn->empty()) {
        // §22.8 (#929/#930): `bz$<T>$init` installs the vtable (step pre-1). For
        // a class WITH a constructor the importer calls `bz$<T>$ctor` after
        // this, which runs the base chain + field initializers + body — so init
        // stays vtable-only to avoid double-init. For a NO-explicit-ctor class
        // there is no `bz$<T>$ctor` for the importer to call, so init must
        // itself run the construction sequence (base sequence then this class's
        // own field initializers, §22.8 step 1+2).
        emitInitEntryBody(ts, fn, /*installVtable=*/true,
                          /*runStepsOneTwo=*/!hasAnyConstructor(ts));
    }

    // fix #3713 (§22.8 step 2 / §22.10 / §2.8.3 rule 4, v0.286): the SECOND
    // exported entry point, `bz$<Type>$initprimary` — steps 1+2 with no vtable
    // store. The gate above is exactly why it is needed: for a class that
    // declares an explicit constructor, `bz$<T>$init` runs NEITHER step 1 NOR
    // step 2, on the assumption that the importer also calls `bz$<T>$ctor`,
    // whose compiled body runs them. #3625's sema fix admitted a construction
    // shape for which that assumption is FALSE — `new WithConv(7, "direct")`
    // against `class WithConv(a: int, b: string)` + `constructor(x: int)
    // this(x, "conv")` binds to the §22.10 PRIMARY constructor, which has no
    // `ConstructorSymbol` and therefore no `bz$<T>$ctor` for the importer to
    // call. So nothing ran step 2 and every non-primary-parameter field kept
    // its §7.9 default, with no diagnostic (measured: `WithCounter.Bumps()`
    // stayed 0, proving the initializer EXPRESSION never evaluated).
    //
    // Emitted for every public non-generic CLASS that has both a primary
    // constructor (`hasPositionalFields` — the both-sources flag `ModuleMetadata
    // Builder` carries across the wire) and an explicit one, which is a strict
    // SUPERSET of the shapes the importer's `lowerNew` gate can call: the
    // importer additionally requires `ctorForArgs(t, ne.args) == nullptr` (no
    // explicit constructor matched the call). A no-explicit-ctor class gets no
    // `$initprimary`, because for it `bz$<T>$init` ALREADY runs steps 1+2 and a
    // second entry point could only double-run them.
    if (ts->kind == ast::TypeDeclKind::Class && ts->hasPositionalFields &&
        hasAnyConstructor(ts)) {
        llvm::Function* pfn = primaryInitFn(ts);
        if (pfn->empty())
            emitInitEntryBody(ts, pfn, /*installVtable=*/false,
                              /*runStepsOneTwo=*/true);
    }
}


// fix #3713 (§22.8 step 1+2, v0.286): the shared body of both exported
// construction entry points — see the declaration comment. Everything below
// (the #2754 disposeStack_ audit, the per-function emitter-state save/restore)
// was `emitInstanceInitFunction`'s body verbatim; only the two flags and the
// `fn` parameter are new, so the second entry point cannot drift from the
// first.
void Emitter::emitInitEntryBody(const sema::TypeSymbol* ts, llvm::Function* fn,
                                bool installVtable, bool runStepsOneTwo) {
    // fix #2754 (§28 "Resource Management", v0.282) — save/restore
    // `disposeStack_` like every other emitter that lowers user code under a
    // swapped `currentFn_` (lambda body, the six property/indexer accessor
    // emitters, buildSpecializedMethodFn, the three Layout.cpp thunks,
    // genericInstSfinitFn, the specialized disposers — see the audit at
    // `Emitter::declareImportedPropertySetters` and
    // `Emitter::emitOwnedFieldDisposals` / `Emitter::emitVtablelessBuiltinRelease`).
    // Pre-fix, the clear in `Emitter::emitFunctionBody` dropped any Disposals
    // the caller had pushed before
    // emitInstanceInitFunction was invoked, leaving a temporary produced in
    // a field initializer without a `disposeStack_` backstop and letting a
    // later iteration over `initFns_` see stale entries from this class.
    // Save the full vector and restore it after the body — the body's own
    // scope is pushed and popped by lowerScopedBlock below, so the swap is
    // clean on every iteration. // per §28.3
    auto savedDisposeStack = disposeStack_;

    // Save/restore the per-function emitter state (mirrors emitDisposerBody).
    llvm::Function* savedFn = currentFn_;
    llvm::Value* savedThis = currentThis_;
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto* savedInsert = builder_.GetInsertBlock();

    currentFn_ = fn;
    currentThis_ = &*fn->args().begin();
    locals_.clear();
    paramSlots_.clear();
    refParams_.clear();
    disposeStack_.clear();
    loopStack_.clear();
    finallyStack_.clear();
    propagateBB_ = nullptr;
    unwindTarget_ = nullptr;
    currentCaughtExc_ = nullptr;
    currentCaughtName_ = {};
    unwindScopeDepth_ = 0;
    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", fn));

    // The vtable store (§22.8 pre-step-1) belongs to `bz$<T>$init` only —
    // `bz$<T>$initprimary` runs after it on the same object, so re-storing the
    // pointer there would be a redundant write, not a second initialization.
    if (installVtable) emitInstanceInit(ts, currentThis_, classStruct(ts));
    if (runStepsOneTwo) {
        // fix #3162 (§22.10 / §22.8 step 1, v0.254): run the base clause's
        // ARGUMENT pre-population here too, not only at the `new` site.
        //
        // `class Derived(A: int, B: int): Base(A)` stores `A` into `Base`'s
        // own positional-parameter slot so that `Base`'s field initializers
        // (`Ax2 := A * 2`, run by emitImplicitBase below) read the passed value
        // rather than the calloc zero. In a single-module build the `new` site
        // does that (`prePopulateBasePositionalFields`, LlvmBackend_Exprs2.cpp)
        // — it reads `TypeDecl::primaryBaseCtorArgs`, which is AST-only and
        // does not cross a module boundary, so an IMPORTER cannot do it. The
        // dependency can: here `ts->decl` IS the real `ast::TypeDecl`, and
        // `currentThis_` is the object whose own primary parameters the caller
        // stored a moment ago (§22.8 step 0). Measured before this line, with
        // `Base2(A: int) { Ax2 := A * 2 }` and `Derived2(A, B): Base2(A)`:
        // `new Derived2(5, 6)` printed `total=16 ax2=10` in ONE module and
        // `total=6 ax2=0` across two — a SILENT wrong value.
        //
        // It cannot double-store against the `new`-site call. That call walks
        // the same chain, but its two argument sources are `TypeDecl::
        // primaryBaseCtorArgs` and an `ast::ConstructorDecl`'s leading
        // `base(...)`; both are null for an IMPORTED link, so for every level
        // this function is responsible for, the `new` site contributed no
        // values and recursed with an empty list. (And in a single-module build
        // this whole function is dead code — the in-module `new` inlines
        // emitInstanceInit directly.)
        prePopulateBasePositionalFields(ts, currentThis_, {}, nullptr);
        emitImplicitBase(ts, currentThis_);
        emitOwnFieldInit(ts, currentThis_, classStruct(ts));
    }
    builder_.CreateRetVoid();

    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals);
    paramSlots_ = std::move(savedParams);
    // fix #2754 (§28, v0.282) — restore the caller's `disposeStack_`; see the
    // declaration comment at the head of this function for the audit.
    // // per §28.3
    disposeStack_ = std::move(savedDisposeStack);
    if (savedInsert) builder_.SetInsertPoint(savedInsert);
}


// §2.5 (issue #328 item 2+3): declare the external `bz$<Type>$init(ptr)` for an
// IMPORTED type so the importer's `new` calls the linked initializer. The
// signature is `void(ptr this)`, matching emitInstanceInitFunction's emitter.
// Cached in initFns_ so repeated `new`s of the same imported type share one
// declaration.
llvm::Function* Emitter::declareImportedInit(const sema::TypeSymbol* ts) {
    auto it = initFns_.find(ts);
    if (it != initFns_.end()) return it->second;
    auto* fnType = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                           {ptrTy()}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(fnType, llvm::Function::ExternalLinkage,
                                      "bz$" + type_identity::mangledTypeName(ts) + "$init",
                                      module_.get());
    initFns_[ts] = fn;
    return fn;
}


// fix #3713 (§22.8 step 1+2 / §22.10 / §2.8.3 rule 4, v0.286): the ONE home of
// the `bz$<Type>$initprimary` symbol name — see the declaration comment. The
// EXPORTER calls this to obtain the function it defines; the IMPORTER calls it
// at a direct-primary `new` site to obtain the external declaration it calls.
// Both go through here so the mangled name has a single spelling (the same
// discipline `declareImportedInit` follows for `bz$<Type>$init`). Cached by
// name on the module rather than in a second side table: `module_->getFunction`
// is already the identity this symbol has, and an eleventh loader-adjacent side
// table is exactly what this codebase's dedup rules forbid.
llvm::Function* Emitter::primaryInitFn(const sema::TypeSymbol* ts) {
    const std::string name = "bz$" + type_identity::mangledTypeName(ts) + "$initprimary";
    if (llvm::Function* existing = module_->getFunction(name)) return existing;
    auto* fnType = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                           {ptrTy()}, /*isVarArg=*/false);
    return llvm::Function::Create(fnType, llvm::Function::ExternalLinkage, name,
                                  module_.get());
}


const ast::CallExpr* Emitter::chainCallOf(const ast::Stmt& s, bool& isThis) {
    // fix #3583 (§12.8, v0.286): forwards to `ast::chainCallOfStmt`, the ONE
    // chain-call recognizer. This body was one of three byte-identical copies.
    return ast::chainCallOfStmt(s, isThis);
}

bool Emitter::hasAnyConstructor(const sema::TypeSymbol* t) {
    for (sema::Symbol* m : t->members) {
        auto* cs = dynamic_cast<sema::ConstructorSymbol*>(m);
        if (cs && !cs->isStatic) return true;
    }
    return false;
}


int Emitter::ctorArityCount(const sema::TypeSymbol* cls, std::size_t n,
                   const sema::ConstructorSymbol* exclude) {
    int cnt = 0;
    for (sema::Symbol* m : cls->members) {
        auto* cs = dynamic_cast<sema::ConstructorSymbol*>(m);
        if (!cs || cs->isStatic || cs == exclude) continue;
        if (cs->params.size() == n) cnt++;
    }
    return cnt;
}

namespace {

// fix #3777 (§22.5 "Optional parameters and named arguments" / §22.8 step 1 /
// §12.8 / §22.10, v0.286) — see LlvmBackend_impl.hpp for the contract.
//
// The ONE omitted-§22.5-tail fill for a CONSTRUCTOR call in this file, and the
// ONE place the LOCAL/IMPORTED split for such a call is decided. Two callers,
// both §22.8 step 1: the explicit `this(...)` / `base(...)` chain
// (`emitChainCall`) and the §22.10 inheritance-clause base call
// (`emitImplicitBase`). Both used to select their target by EXACT arity and so
// never had a tail to fill; both now select it the way a `new` site does
// (`ctorForArgs`, which has admitted an omitted defaulted tail since fix
// #3082), and "what value does an omitted parameter take" must have exactly one
// answer in the emitter (CLAUDE.md §6) — which is why the LOCAL arm delegates
// to `fillOmittedParamDefaults`, `buildOrderedArgs`' own body, rather than
// restating it.
//
// `args[0]` is the receiver and `args[1..]` the arguments already lowered, in
// parameter order; the filled slots are appended. Returns false when an omitted
// slot declares no default, or its default failed to lower (the imported arm
// has already reported in that case) — the caller then abandons the call, which
// is exactly what it did before #3777 for these shapes.
// fix #4550 (§22.5 / §22.8 step 1 / §2.5, v0.306; #3152 seam): the ONE place
// the constructor-default fill asks whether a constructor is LOCAL or
// IMPORTED.
//
// A LOCAL constructor carries its source-written `ast::Param` list, whose
// `defaultValue` is the real `ast::Expr` — strictly better than any rendered
// text (it can read an earlier parameter, `default(T)`, …). An IMPORTED one
// ships no `ast::ConstructorDecl` at all (the #2374 shape), so its defaults
// ride `ParameterSymbol::defaultText` and fold through
// `importedCtorDefaultArgValue` — the same helper the imported `new`-site fill
// uses (LlvmBackend_Exprs2.cpp, fix #3082).
//
// Stated once because BOTH halves of the fill need it — the trailing-run
// wrapper, to answer `outIsLocal`, and the per-slot body, to pick its arm —
// and the #2374 seam must be crossed in one place, not per caller (#3152).
const ast::ConstructorDecl* localCtorDeclOf(
        const sema::ConstructorSymbol& target) {
    return dynamic_cast<const ast::ConstructorDecl*>(target.decl);
}

}  // namespace

bool Emitter::fillOmittedCtorArgs(const sema::ConstructorSymbol& target,
                                  llvm::FunctionType* fnTy,
                                  bool coerceNumericDefaults,
                                  std::vector<llvm::Value*>& args,
                                  bool* outIsLocal) {
    const ast::ConstructorDecl* cd = localCtorDeclOf(target);
    if (outIsLocal) *outIsLocal = cd != nullptr;
    const std::size_t nFormals = target.params.size();
    if (args.empty() || args.size() >= nFormals + 1) return true;  // nothing omitted
    const std::size_t nSupplied = args.size() - 1;
    // fix #4550 (§22.5 / §22.8 step 1 / §22.10, v0.306): the body moved to
    // `fillOmittedCtorSlots`, which fills BY SLOT. This wrapper is the
    // trailing-run case — the supplied arguments occupy `0 .. nSupplied-1`
    // and the omitted ones are exactly the tail — so the two are the same
    // computation on the same inputs and nothing here changes value.
    std::vector<llvm::Value*> ordered(nFormals, nullptr);
    for (std::size_t k = 0; k < nSupplied; ++k) ordered[k] = args[k + 1];
    if (!fillOmittedCtorSlots(target, fnTy, coerceNumericDefaults, ordered))
        return false;
    for (std::size_t k = nSupplied; k < nFormals; ++k) args.push_back(ordered[k]);
    return true;
}

// fix #4550 (§22.5 "Optional parameters and named arguments" / §22.8 step 1 /
// §22.10, v0.306) — see LlvmBackend_impl.hpp for the contract.
//
// The PER-SLOT fill, and the body `fillOmittedCtorArgs` above now delegates
// to. A NAMED §22.10 inheritance clause that omits a §22.5-defaulted parameter
// does not leave a trailing RUN of omitted slots — `: B(k := 3)` against
// `constructor(a: int := 1, k: int := 7)` leaves a HOLE at slot 0 — and the
// trailing wrapper, which appends from `nSupplied`, cannot express that. The
// LOCAL arm already worked per-slot (`fillOmittedParamDefaults`,
// `buildOrderedArgs`' own body, walks `ordered` and fills every null it
// finds); only the IMPORTED arm and the coercion loop were keyed on the tail,
// and both are keyed on the slot here.
bool Emitter::fillOmittedCtorSlots(const sema::ConstructorSymbol& target,
                                   llvm::FunctionType* fnTy,
                                   bool coerceNumericDefaults,
                                   std::vector<llvm::Value*>& ordered) {
    const ast::ConstructorDecl* cd = localCtorDeclOf(target);
    const std::size_t nFormals = target.params.size();
    if (ordered.size() != nFormals) return false;
    // Which slots this call OMITS, captured before anything fills them: the
    // §5.1 coercion below applies to the materialized defaults only, exactly
    // as it did when they were identified by being past `nSupplied`.
    std::vector<bool> omitted(nFormals, false);
    bool anyOmitted = false;
    for (std::size_t k = 0; k < nFormals; ++k)
        if (!ordered[k]) { omitted[k] = true; anyOmitted = true; }
    if (!anyOmitted) return true;
    if (cd) {
        if (cd->params.size() != nFormals) return false;
        if (!fillOmittedParamDefaults(cd->params, ordered,
                                      /*orderedExprs=*/nullptr, &target))
            return false;
    } else {
        for (std::size_t k = 0; k < nFormals; ++k) {
            if (!omitted[k]) continue;
            ordered[k] = importedCtorDefaultArgValue(target, k);
            if (!ordered[k]) return false;
        }
    }
    for (std::size_t k = 0; k < nFormals; ++k) {
        if (!omitted[k]) continue;
        // §5.1: widen an int default landing in a wider numeric formal, as the
        // imported `new`-site fill does. A no-op for a non-numeric pair.
        if (coerceNumericDefaults && fnTy && k + 1 < fnTy->getNumParams())
            ordered[k] = coerceNumericToType(ordered[k],
                                             fnTy->getParamType(k + 1),
                                             /*srcUnsigned=*/false);
    }
    return true;
}


// fix #6704 (§22.10 / §22.8 step 1 / §31.4, v0.339): the built-in-exception
// base call, shared by the explicit `base(...)` chain (emitChainCall) and the
// primary-constructor inheritance clause `class C(m): Exception(m)`
// (emitImplicitBase). A built-in exception has no TypeSymbol, so `baseClassOf`
// is null for both; only the chain had an arm for it, and the clause form
// returned early and dropped its arguments (empty `e.Message`).
void Emitter::emitBuiltinExceptionBaseArgs(
    const std::vector<ast::CallArgument>& args, llvm::Value* obj,
    const std::vector<int>* binding) {
        LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
        auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
    // fix #7233 (§22.5 "Evaluation order", v0.377): the TEXTUAL-order
    // pre-pass — the ONE body the `new` site, this chain site and the §22.10
    // inheritance-clause site now run (`pinCtorArgsInTextualOrder`).
    //
    // §22.5: "A call's supplied argument expressions are evaluated in
    // call-site textual order — left to right as written, for positional and
    // named arguments alike; naming an argument changes which parameter it
    // binds to, never when it runs." This arm reads its slots in PARAMETER
    // order (the `message` slot first, the second slot second), so without
    // the pins it ran the arguments in the order the PARAMETERS are declared
    // — the wrong one for a reordered named call. MEASURED on the base of
    // this fix (r49-m72-7233-r2 @ ac9ad0e16): `base(cause := s.NewCause(),
    // message := s.Msg)` printed the trace `13` (the message ran first) where
    // §22.5 requires `31`; the `new` site of the SAME constructor printed
    // `31`.
    //
    // The pins are dropped when this function returns, so the next lowering
    // of the same node sees no stale value.
    //
    // fix #7233 (§37.6 *Unbound owned temporaries* / §36.1 *A callee that
    // stores a plain argument* / §37.8 / §12.8, v0.377): the channel the
    // FRESH OWNED CLASS ARGUMENT TEMPORARIES are registered on.
    //
    // THE CHANNEL. The leading chain call — and the §22.10 inheritance clause
    // — run BEFORE the constructor body's own root scope exists, so the
    // disposal is registered on a ROOT CLEANUP SCOPE opened here (the same
    // scope the USER-base chain site opens for its arguments,
    // `Emitter::RootCleanupScope`): it closes at the end of this function, so
    // the value is released as soon as the construction is done — the same
    // moment the `new` site releases it (`emitDisposeAndReclaim` right after
    // the cause snapshot) — and, when a LATER argument throws, the scope's
    // UNWIND pass releases it: §36.1's exception-path paragraph ("an argument
    // that throws after an earlier one was evaluated must release the earlier
    // one") holds at this site.
    //
    // When a scope DOES enclose the chain (a chain call written inside a
    // constructor's body scope), the enclosing scope's own disposal channel
    // is the right one — it fires at that scope's end, on the normal edge and
    // on the unwind edge alike.
    RootCleanupScope chainRoot(*this);
    // Asked at each registration, never held: lowering an argument can emit a
    // generic body, whose own scope reallocates `disposeStack_`.
    auto ownedTempSink = [this]() -> std::vector<Disposal>& {
        return disposeStack_.empty() ? pendingChainOutDisposals_
                                     : disposeStack_.back();
    };
    CtorArgPins ctorArgPins(*this);
    const bool prePassed = pinCtorArgsInTextualOrder(args, binding,
                                                       ctorArgPins,
                                                       ownedTempSink);
    // fix #6824 (§22.5, v0.376): the §22.5 BINDING of the call, when the
    // call carried NAMED arguments that bind a parameter other than their own
    // position. `binding[p]` is the ARGUMENT INDEX the parameter `p` is bound
    // to — the same vector the `new` site's own built-in-exception arm reads
    // (`LlvmBackend_Exprs2.cpp`, #3423). Without it a reordered named chain
    // call would store the wrong argument in the message slot.
    //
    // The chain site published it (sema's `checkBuiltinCtorNamedArgs`, the
    // `new` site's OWN body); the §22.10 inheritance-clause site publishes it
    // through the clause channel (`SemaContext::inheritanceClauseBinding`,
    // the same channel the USER-base clause site uses) — before this fix the
    // clause site bound its arguments POSITIONALLY, so `class MyEx(m, c):
    // Exception(cause := c, message := m)` stored the CAUSE in the message
    // slot and the program died with a SIGSEGV.
    std::size_t msgIdx = 0;
    std::size_t pnIdx = 1;
    if (binding && binding->size() == args.size()) {
        const int m = (*binding)[0];
        if (m >= 0 && static_cast<std::size_t>(m) < args.size())
            msgIdx = static_cast<std::size_t>(m);
        if (args.size() >= 2) {
            const int p = (*binding)[1];
            if (p >= 0 && static_cast<std::size_t>(p) < args.size())
                pnIdx = static_cast<std::size_t>(p);
        }
    }
    if (msgIdx >= args.size() || !args[msgIdx].value) return;
    llvm::Value* msgVal = lowerExpr(*args[msgIdx].value);
        if (msgVal) {
            // fix #2902 (§31.1 / §28.9 / §22.8 / §28.1, v0.240): the
            // exception OWNS its Message, exactly as the direct-`new`
            // built-in path does (the #1033 contract, LlvmBackend_Exprs2.cpp
            // — a `+1` producer TRANSFERS its single reference into the
            // slot; a BORROW is RETAINED so the slot owns an independent
            // `+1`). This site stored BARE — no retain, no transfer decision
            // at all — and the two sites disagreeing is why it survived.
            //
            // The argument of a `base(m)` chain is normally the user
            // constructor's own `string` PARAMETER, a borrow whose single
            // reference belongs to the caller (§28.1). Read off the emitted
            // `main` for the repro: `new SubEx("m" + i.ToString())` builds a
            // `+1` temp, calls `bz$App.SubEx$ctor`, and then at `new.cont` —
            // the very next block — does `call void @bz_string_release(ptr
            // %str.obj)`. That was the only reference; the Message slot was
            // left dangling and the next `e.Message` read was a
            // heap-use-after-free. A literal message hides the whole shape,
            // because a literal is an immortal sentinel on which both
            // retain and release are no-ops.
            //
            // WHAT THIS DELIBERATELY DOES NOT DO, and why. Owning a
            // reference does not by itself make the slot exactly-once:
            // NOTHING releases a user exception subclass's inherited
            // Message. `vt$<C>` slot 2 is the class's own `bz$<C>$Dispose`,
            // whose core never touches the §31.4 header, and
            // `emitBaseDisposeChain` (§28.4 step 3) walks only USER-class
            // ancestors — a built-in exception base has no `TypeSymbol`, so
            // the shared `bz$exDisposeMsg` that a directly-constructed
            // `new Exception(msg)` disposes through is never reached from a
            // subclass. So this fix converts a use-after-free into a BOUNDED
            // LEAK (one message string per subclass instance; measured 711
            // bytes / 40 allocations over the repro's 20 iterations) — the
            // strictly safer direction, per the recorded #2874 / #2823
            // reasoning. The residual is tracked as #2951.
            //
            // The obvious completion — calling `builtinExceptionDisposeFn_`
            // from `emitDisposerCore` — was written and MEASURED, and is
            // BLOCKED by a distinct, pre-existing cross-module defect
            // (filed as #2950): an IMPORTED class deriving from a built-in
            // exception is laid out WITHOUT the §31.4 header by the
            // importer, because `directBuiltinExceptionBase` reads the
            // `ast::TypeDecl` base list and an imported symbol has no AST —
            // and sema never puts a built-in base into `baseTypeRefs`
            // either (TypeResolution_Names.cpp gates that push on
            // `ref->declaration`, which a built-in lacks), so the module
            // metadata carries no channel for it at all. Measured for one
            // `public class MyEx: Exception` with a single `int` field:
            // exporter `%class.MyEx = type { ptr, ptr, ptr, ptr, ptr, i8,
            // i32 }` (48 B) vs importer `{ ptr, i8, i32 }` (16 B). Adding
            // the release made the exporter-compiled disposer hand the
            // importer's FIELD VALUE to `bz_string_release`: `SEGV on
            // unknown address 0x2b`, `rdi = 0x13` (the field's value, 19),
            // in `bz$TsLib2867T1.MyEx2867$DisposeCore` — the existing
            // xmod_object_tostring_producer_residual_2867 test. Releasing is
            // only sound once the two modules agree on the layout.
            if (!isPlusOneStringProducer(args[msgIdx].value.get()))
                refs_->emitStringRetain(msgVal);
            // message_ptr is at byte offset 8 — store directly via byte GEP.
            llvm::Value* msgSlot = builder_.CreateGEP(
                i8Ty, obj, builder_.getInt64(kExcMsgOffset));
            builder_.CreateStore(msgVal, msgSlot);
        }
        // §31.4 / #811: the two-argument base overloads, discriminated by
        // the second argument's static type exactly like the built-in
        // `new` path (LlvmBackend_Exprs.cpp): a `string` second argument
        // is ArgumentException's paramName (→ ParamName@32); an exception
        // second argument is the (message, cause) overload — snapshot the
        // borrowed cause into CauseChain@24. The user-subclass object
        // mirrors the full built-in header (classStruct), so these byte
        // offsets are in-bounds. The cause here is normally the user
        // ctor's own borrowed parameter — never disposed by this path.
        if (args.size() >= 2 && pnIdx < args.size() && args[pnIdx].value) {
            const sema::TypeRef* a1ty = ctx_.exprType(*args[pnIdx].value);
            bool argIsString = a1ty &&
                a1ty->kind == sema::TypeRef::Kind::Primitive &&
                a1ty->primitive == sema::PrimitiveType::String;
            if (argIsString) {
                llvm::Value* pn = lowerExpr(*args[pnIdx].value);
                if (pn) {
                    // fix #2902 (§31.4 / §28.9, v0.240): ParamName is the
                    // same owned string slot under the same retain/transfer
                    // model as the Message above — and the direct-`new`
                    // built-in path retains here too.
                    if (!isPlusOneStringProducer(args[pnIdx].value.get()))
                        refs_->emitStringRetain(pn);
                    llvm::Value* pnSlot = builder_.CreateGEP(
                        i8Ty, obj,
                        builder_.getInt64(kExcParamOffset));
                    builder_.CreateStore(pn, pnSlot);
                }
            } else {
                llvm::Value* cause = lowerExpr(*args[pnIdx].value);
                if (cause) {
                    // fix #7233 (§37.6 *Unbound owned temporaries* / §36.1
                    // *A callee that stores a plain argument* / §37.8 / §31.4,
                    // v0.377): a FRESH OWNED cause argument — a `new` expression
                    // or an `owned`-returning call — is owned by NOBODY after
                    // the snapshot (§31.4: "The cause instance is never
                    // retained"), so this site must release it. It is
                    // registered on the scope's disposal channel, the SAME
                    // pair (`isFreshOwnedClassArgProducer` /
                    // `registerFreshOwnedClassArgTemp`) the `new` site's
                    // `buildOrderedArgs` and the USER-base chain site read
                    // (#1019 / #10616): the disposal fires at the scope end on
                    // the normal edge AND on the unwind edge, so the value is
                    // released exactly once — and a LATER argument that throws
                    // after this one was evaluated releases it too.
                    //
                    // MEASURED on the base of this fix (r49-m72-7233-r2 @
                    // ac9ad0e16): `base(cause := s.FreshCause(), message := "m")`
                    // over 200 iterations leaked "14400 byte(s) in 200
                    // object(s)" — the fresh cause, owned by nobody. The
                    // pre-pass registered it already when it ran (the
                    // reordered spelling); this arm registers it when the
                    // pre-pass did NOT run (the positional spelling, whose
                    // arguments the arm lowers itself, in textual order).
                    if (!prePassed &&
                        isFreshOwnedClassArgProducer(args[pnIdx].value.get(),
                                                     /*transferredOwnedSlotNulled=*/false,
                                                     /*argWrapperMinted=*/false))
                        registerFreshOwnedClassArgTemp(args[pnIdx].value.get(),
                                                       cause,
                                                       /*formalModifier=*/"",
                                                       ownedTempSink());
                    bool hasHdr = isBuiltinExceptionType(a1ty) ||
                        (a1ty && a1ty->declaration &&
                         hasBuiltinExceptionBase(a1ty->declaration));
                    llvm::Value* chain = emitExcCauseSnapshot(
                        cause,
                        /*causeIsBuiltin=*/hasHdr);
                    llvm::Value* ccSlot = builder_.CreateGEP(
                        i8Ty, obj,
                        builder_.getInt64(kExcCauseOffset));
                    builder_.CreateStore(chain, ccSlot);
                }
            }
        }
}

// fix #11458 (§12.8, §22.10, §29.11, v0.377): see the declaration.
llvm::Value* Emitter::wrapChainEnumerableArg(
        llvm::Value* v, const sema::ConstructorSymbol& target, std::size_t pi,
        const std::unordered_map<std::string_view, const sema::TypeRef*>& subst,
        const ast::Expr* argExpr,
        std::vector<llvm::AllocaInst*>& ownedWrapSlots, bool& minted,
        std::vector<Disposal>& scope) {
    auto* ps = dynamic_cast<sema::ParameterSymbol*>(target.params[pi]);
    if (!ps) return v;
    const ast::ConstructorDecl* cd = localCtorDeclOf(target);
    const bool keptByObject =
        ps->modifier != "owned" && !(cd && isCalleeParamNonEscaping(cd, pi)) &&
        !isFreshOwnedClassArgProducer(argExpr,
                                      /*transferredOwnedSlotNulled=*/false,
                                      /*argWrapperMinted=*/false);
    std::vector<Disposal> kept;  // no disposal
    return wrapEnumerableArg(v, types_->substitute(paramTypeOf(ps), subst),
                             ps->modifier, argExpr, ownedWrapSlots, &minted,
                             keptByObject ? &kept : &scope);
}

void Emitter::emitChainCall(const ast::CallExpr* call, bool isThis,
                   sema::ConstructorSymbol* cs) {
    // The chain call is no full expression of the body.
    llvm::SaveAndRestore site(fullExprLoc_, call->span.begin);
    const sema::TypeSymbol* targetCls =
        isThis ? cs->parent : symbol_queries::baseClassOf(cs->parent);
    if (!targetCls) {
        // #595 / §12 / §31: base() at the root — OR — the AST-declared base is a
        // built-in exception type (which has no TypeSymbol in baseTypes, so
        // baseClassOf returns null).  For a built-in exception base, store the
        // first constructor argument (the message string) to the inherited message-
        // ptr slot at struct slot 1 / byte offset 8 so `e.Message` returns it.
        // Only applies to a `base(...)` chain (isThis==false) on a class whose
        // direct AST base is a built-in exception.
        //
        // fix #6824 (§22.5, v0.376): the §22.5 BINDING of a chain call whose
        // NAMED arguments bind a parameter other than their own position. The
        // binding was published by sema (`checkBuiltinCtorNamedArgs` — the
        // `new` site's OWN body, now asked of the chain site too), and the
        // built-in-exception arm reads it, so `base(cause := c, message := m)`
        // stores `m` in the message slot and `c` in the cause slot instead of
        // the positional reading the arm used to do.
        const std::vector<int>* chainBinding =
            isThis ? nullptr : ctx_.builtinCallBinding(*call);
        if (!isThis && !call->args.empty() &&
            hasBuiltinExceptionBase(cs->parent) && currentThis_) {
            emitBuiltinExceptionBaseArgs(call->args, currentThis_,
                                         chainBinding);
        }
        return;
    }
    std::size_t n = call->args.size();
    // fix #3777 (§22.8 step 1 / §12.8 / §22.5 / §22.6, v0.286): select the chain
    // target the way a `new` site selects it — `ctorForArgs`, which since fix
    // #3082 admits an omitted §22.5-DEFAULTED tail — instead of the raw
    // `ctorByArity`, which matches EXACT arity and nothing else. `ctorByArity`
    // found no target for `this(x)` against a sibling `constructor(a: int,
    // b: int := 3)`, so control fell through to the `!target` arms below and,
    // for a class with no §22.10 positional fields, emitted NOTHING AT ALL: the
    // object stayed calloc-zero and printed `0/0` with no diagnostic at any
    // severity (issue 3777 arm (a); `base()` into an explicit base constructor
    // whose only parameter is defaulted was the same silent no-op).
    //
    // §22.6's own order is preserved because it is `ctorForArgs`'s order: the
    // exact-arity pass runs first ("Defaulted-arity tie-break": a candidate
    // applicable *without filling any default* is preferred over one that
    // fills some), then the fill pass, and only then — `ctorForArgs` having
    // returned null — the §22.10 primary arm below, which is #3583's and is
    // untouched. Measured: `class B` with `constructor(a: int, b: int := 3)`
    // beside `constructor(a: int)` still resolves `this(x)` to the arity-1
    // constructor.
    //
    // `exclude` (§22.10 "no self-chain") is threaded through EVERY arm of
    // `ctorForArgs` for this call site — see its declaration comment. Without
    // it the fill pass reaches the enclosing constructor itself whenever that
    // constructor's own trailing parameters are defaulted, and `this(...)`
    // becomes infinite recursion.
    //
    // fix #3791 (§22.5 "Optional parameters and named arguments" / §22.8 step
    // 1 / §12.8, v0.286): NAMED arguments no longer keep the exact-arity
    // defect. The argument loop below was rewritten to lower the call's
    // arguments in §22.5's source-textual order (the rule, unchanged) and then
    // PLACE them at the §22.5-bound parameter index — so `this(b := 9, a :=
    // x)` against `constructor(a: int, b: int)` stores `x` into `a` and `9`
    // into `b`, where the pre-fix positional pairing stored `9` into `a` and
    // `x` into `b` (the silent-wrong-object case the #3777 commit's "STILL
    // EXCLUDED, deliberately" paragraph #f flagged on its own).
    //
    // narrow #4791 (§22.5 / §22.6 stage 1, v0.307): the exact-arity SELECTOR
    // #3791 kept — `ctorByArity(targetCls, n, ...)` for any chain call with a
    // named argument — is REMOVED. `ctorByArity` matches on parameter COUNT
    // alone; it has no notion of names or defaults, so `base(y := n)` against
    // `constructor(x: int := 1, y: int)` (arity 2) with a one-argument call
    // (n == 1) matched NOTHING, `target` came back null, and the chain fell
    // through to the §22.10 primary-ctor arm below with the named argument
    // simply dropped — `y` silently zero-filled. `ctorForArgs` — the general
    // resolver every other call in this file already uses (`new`, sibling
    // `this(...)`/`base(...)` chains with all-positional args) — performs
    // exactly the §22.5 binding-with-defaults `ctorByArity` cannot: it binds
    // `y := n` by name, admits the omitted `x` because it has a default, and
    // returns the arity-2 constructor. Always calling it here removes the
    // special case #3791 deferred ("left for the next change") rather than
    // widening `ctorByArity` to duplicate `ctorForArgs`'s own binding logic.
    // This also makes the chain-call TARGET this code lowers agree with
    // `ctorChainsViaThis(ctorForArgs(...))`'s lookahead at the call sites in
    // LlvmBackend_Exprs2.cpp, which already assumed `ctorForArgs` alone
    // decides — a named-arg chain call was the one shape where the actual
    // selector used here disagreed with that lookahead.
    sema::ConstructorSymbol* target =
        ctorForArgs(targetCls, call->args, isThis ? cs : nullptr,
                    /*chainCall=*/true);  // fix #4924: §22.3 modifiers
    if (!target) {
        // Explicit `base(...)` with no matching base CONSTRUCTOR symbol. This is
        // the primary-ctor / no-explicit-ctor base case (e.g. `class ED: Base`
        // with `base(v)` where `Base(v: int)` is a primary-ctor class — it has no
        // ConstructorSymbol). §22.8 (#929/#930): run the base's construction
        // sequence — its own base chain (step 1) then its OWN field initializers
        // (step 2) — so a base field initializer like `_field := v` runs. The
        // base's positional-param fields were already stored by
        // prePopulateBasePositionalFields at the `new` site, so the initializer
        // reads them. currentThis_ is the constructing object (base subobject at
        // offset 0), which emitOwnFieldInit's implicitFieldAddr resolves against.
        if (!isThis && !hasAnyConstructor(targetCls)) {
            // fix #2452 (§22.8 step 1-2 / §2.5, v0.235): an explicit
            // `base(...)`/`base()` chain reaching a no-explicit-ctor
            // `targetCls` hits the identical gap as the implicit-base case
            // (emitImplicitBase) when `targetCls` is IMPORTED —
            // emitOwnFieldInit's AST-walk silently no-ops for every field of
            // an imported class. Try the imported no-ctor path first; it
            // returns false (no-op) for a LOCAL targetCls, falling through
            // to the original sequence unchanged.
            // fix #2873 half (b) (§22.8 step 2 / §14.1, v0.240): the LOCAL
            // fall-through is the second call site of the same defect the
            // implicit-base path had — an explicit `base()` from a derived
            // class that HAS its own constructor reaches a no-explicit-ctor
            // generic base here, and ran its initializers at the T→i32
            // placeholder layout. Same helper, same reasoning; #2452 needed
            // both sites for the imported side for exactly this reason.
            if (!emitImportedBaseFieldInit(targetCls, currentThis_,
                                           cs ? cs->parent : nullptr)) {
                emitImplicitBase(targetCls, currentThis_);
                emitLocalBaseFieldInit(targetCls, currentThis_,
                                       cs ? cs->parent : nullptr);
            }
        } else if (!isThis && n == 0) {
            // base() into a class whose own base still needs an implicit chain.
            emitImplicitBase(targetCls, currentThis_);
        } else if (isThis && currentThis_) {
            // #1087: `this(args)` chaining to the PRIMARY constructor of THIS
            // class. A primary-ctor class (`class C(x: int)`) has no explicit
            // ConstructorSymbol for its primary ctor, so ctorByArity returned
            // null and the `base(...)` branches above don't apply. Reproduce the
            // primary ctor's construction sequence: store each chained positional
            // arg into its param-field (mirroring `new C(args)`,
            // LlvmBackend_Exprs.cpp), run the base chain, then run the field
            // initializers. The additional ctor body SKIPS emitOwnFieldInit for a
            // `this(...)` delegation (expecting the chained ctor to run it), so
            // without this nothing initialized the primary-ctor class — its
            // positional params and field initializers all stayed calloc-zero.
            // fix #4722 (a) (§9.1 / §9.3 / §12.8, v0.307): a combined-form
            // RECORD's body constructor chaining to its §9.1 primary lands
            // here too — the primary has no ConstructorSymbol, exactly as a
            // class's does. A record is laid out by `recordStruct`, never
            // `classStruct` (`currentThis_` is `buildRecordValue`'s by-value
            // slot); the store below and `emitOwnFieldInit` must index that
            // layout.
            llvm::StructType* st =
                targetCls->kind == ast::TypeDeclKind::Record
                    ? recordStruct(targetCls)
                    : classStruct(targetCls);
            // fix #3583 (§22.8 step 0 / §22.10 / §22.5, v0.286): §22.8 step 0
            // has ONE implementation now. This arm used to carry a second,
            // weaker copy of `storePrimaryCtorPositionalArgs`'s loop, gated on
            // `allPositional && n == posFields.size()`, so it paid none of the
            // machinery the `new`-site copy had accumulated:
            //   - the §22.5 BINDING sema publishes (#3196) — a chain call
            //     written with named arguments (`this(s := w, n := v)`) failed
            //     the `allPositional` gate and stored NOTHING, leaving the whole
            //     object calloc-zero;
            //   - the §22.5 DEFAULT of a primary parameter (#3202 local /
            //     #3213 imported) — a chain call omitting a trailing defaulted
            //     parameter (`this(v)` against `B(n: int, s: string := "d")`)
            //     failed the exact-arity gate and likewise stored NOTHING;
            //   - the §4.7 unit rescue (#3502) and the #597 / #2367 evaluation
            //     brackets.
            // Those two holes were invisible while the `new` site was ALSO
            // running step 0 for a convenience-bound call and covering for
            // them — with a blind argument-i/field-i pairing against a
            // parameter list it does not describe, which is issue 3562's wild
            // pointer. Closing the hole at the `new` site (LlvmBackend_Exprs2.cpp)
            // and completing this one are the same fix; neither lands alone.
            //
            // `currentThis_` is both the object and the enclosing `this`, and
            // the active `subst_` is already this class's own, so the
            // helper's #597 / #2367 save-install-restore brackets are no-ops
            // here — the chain arguments are expressions of the convenience
            // constructor's own body, evaluated in the frame they were written
            // in.
            storePrimaryCtorPositionalArgs(
                targetCls, currentThis_, st, call->args,
                ctx_.positionalBinding(*call), subst_.llvmTypes(),
                subst_.semaTypes(), currentThis_);
            // fix #3583 (§22.10 "When a class with a primary constructor has a
            // base class, the base call appears in the inheritance clause"):
            // the §22.10 inheritance-clause base call is evaluated against the
            // object's own positional slots, so it must run AFTER the step 0
            // above and BEFORE the base's own construction sequence. The `new`
            // site runs it for a primary-bound call and now skips it for a
            // convenience-bound one, which is this arm.
            //
            // Gated on the SAME symbol-side flag the store above gates itself
            // on, and for the same reason: only a class with a primary
            // constructor can HAVE a §22.10 inheritance-clause base call. Left
            // ungated it would also fire on the error-recovery shape that
            // reaches this branch — a `this(...)` naming no constructor arity in
            // a class with no primary constructor — where the recursion would
            // reach a grandparent's positional slots the old code never touched.
            if (targetCls->kind == ast::TypeDeclKind::Class &&
                targetCls->hasPositionalFields)
                prePopulateBasePositionalFields(targetCls, currentThis_, {},
                                                nullptr);
            emitImplicitBase(targetCls, currentThis_);
            emitOwnFieldInit(targetCls, currentThis_, st);
        }
        return;
    }
    // §2.5 / §2.6 / §12 (issue #328 / #103): a LOCAL class's `base(...)` chain to
    // an IMPORTED base runs the dependency's `bz$<Base>$ctor`. The imported ctor
    // has no local ctorFns_ entry until declared, so declare it on demand (as
    // lowerNew does for `new ImportedT(...)`); otherwise the chain call is
    // silently dropped and the base subobject's fields stay calloc-zeroed.
    auto it = ctorFns_.find(target);
    if (it == ctorFns_.end()) {
        if (ctx_.isImported(targetCls)) {
            declareImportedCtor(target);
            it = ctorFns_.find(target);
        }
        if (it == ctorFns_.end()) return;
    }
    std::vector<llvm::Value*> args;
    args.push_back(currentThis_);
    // fix #2579 / §22.3: a `ref`/`out` argument to a `base(...)`/`this(...)`
    // chain call must pass the argument's ADDRESS — the compiled chain-target
    // ctor's signature uses `ptr` for ref/out params (CG50, isByRefMod) — not
    // its loaded value. The bare `lowerExpr` here passed the loaded value,
    // producing malformed IR (`call @ctor(ptr, i32)` against a `(ptr, ptr)`
    // signature) that `verifyModule` rejects. Mirror lowerCall's imported-
    // method arg path (LlvmBackend_Calls2.cpp) and the #2319 ctor sites:
    // `lvalueAddr` for the alias path (local/field/static/§15.1 inline-array
    // element), the §22.3 copy-in/copy-out bracket (emitAccessorRefArgCopyIn)
    // for an accessor-mediated location (indexer slot / property), with the
    // copy-OUT flushed after the chain target runs (see both consuming paths
    // below). §22.3 puts no restriction on ref/out params in a chain call.
    std::vector<AccessorRefArg> accessorRefArgs;
    // fix #3501 (§4.7 "The unit type" / §7.10 / §14.1 / §22.7, v0.283): make the
    // CHAIN TARGET's unit bindings visible to `unitValueForCtorParam` below.
    // For `class D: B<()>` with `base(C.Nothing())` the target's formal is a
    // bare `Named T`, and the substitution that binds it (`T -> ()`) is built
    // only AFTER this loop, by the #617 block further down — so the §4.7 rescue
    // saw an unresolvable formal and the #1386 ICE fired on a program §7.10
    // makes well-formed ("`where T: value` restricts T to ... the unit type").
    // `computeAncestorGenericSubst` is the shared #2840 authority for "the
    // substitution a base instantiation is reached under" (the same helper the
    // #2889 arm below, `emitImplicitBase` and `emitSpecializedImplicitBaseCtor`
    // ask); it returns false rather than installing one it cannot resolve.
    // Only the UNIT bindings are carried, and only onto names the active
    // substitution does not already bind — see `carryCalleeUnitSubst`. Restored
    // immediately after the loop so the #617 block below still sees exactly the
    // `subst_` it did before.
    auto savedSemaForChainArgs = subst_.semaTypes();
    // fix #11436 (§14.1): the target's type parameters at this chain call.
    TypeSubstitution::SemaTypes chainFormalSema;
    if (!isThis && targetCls != cs->parent && !targetCls->genericParams.empty()) {
        sema::TypeRef synthDerived;
        synthDerived.kind = sema::TypeRef::Kind::Named;
        synthDerived.declaration = const_cast<sema::TypeSymbol*>(cs->parent);
        std::unordered_map<std::string_view, llvm::Type*> chainSubst;
        std::unordered_map<std::string_view, const sema::TypeRef*> chainSema;
        if (computeAncestorGenericSubst(&synthDerived, targetCls, chainSubst,
                                        chainSema)) {
            carryCalleeUnitSubst(chainSema);
            chainFormalSema = chainSema;
        }
    }
    // fix #3791 (§22.5 / §22.8 step 1 / §12.8, v0.286): §22.5 NAMED-argument
    // BINDING at the chain-call site. §22.5: "naming an argument changes which
    // parameter it binds to, never when it runs" — evaluation order remains
    // source-textual, but the positional pairing `call->args[ai]` ↔
    // `target->params[ai]` is the §22.5 defect (issue 3791): `this(b := 9, a :=
    // x)` against `constructor(a: int, b: int)` stored `9` into `a` and `x`
    // into `b`, where §22.5 requires the reverse. Build the
    // parameter-index→source-argument-index map first, then lower each
    // `call->args[ai]` in source order (preserving the §22.5 evaluation
    // discipline and the side-effect order the spec §22.5 paragraph makes
    // observable) but look up the formal modifier and the unit-rescue's
    // parameter index on the BOUND `target->params[pi]`, not the source `ai`.
    // Omitted parameters (`paramToArg[pi] == -1`) leave the corresponding
    // `args` slot to be filled by `fillOmittedCtorArgs` below.
    //
    // The map is built from the same rule `buildOrderedArgs` and
    // `sema::bindArgsToParams` already use (§22.5 "positional-in-order,
    // named-after-positional" — a positional argument consumes the next
    // unbound parameter position; a named argument resolves by exact name to
    // a parameter position; the same argument may not bind twice). Sema has
    // already accepted this call's arguments by the time codegen runs, so
    // duplicate-name and unknown-name failures here are unreachable for any
    // semantically-accepted call; the defensive fallbacks (skip / last-write-
    // wins) preserve the pre-fix posture exactly for those shapes, which is
    // what an unreachable-path guard should do (CLAUDE.md §3 — trace, then
    // write the path the language accepts).
    std::vector<int> paramToArg(target->params.size(), -1);
    {
        std::size_t pos = 0;
        for (std::size_t ai = 0; ai < call->args.size(); ++ai) {
            const auto& a = call->args[ai];
            std::size_t pi;
            if (a.name.empty()) {
                pi = pos++;
            } else {
                pi = target->params.size();  // "not found"
                for (std::size_t j = 0; j < target->params.size(); ++j) {
                    if (target->params[j]->name == a.name) { pi = j; break; }
                }
                // Sema already rejected an unknown name; reach this branch on
                // nothing semantically-accepted. Leave `paramToArg` unchanged
                // for this `ai` rather than binding to an out-of-range slot.
                if (pi >= target->params.size()) continue;
            }
            paramToArg[pi] = static_cast<int>(ai);  // last write wins on a
                                                    // duplicate-name call (sema
                                                    // rejected; defensive)
        }
    }
    // Lower each `call->args[ai]` in source order, keyed by the BOUND parameter
    // for the formal modifier / unit rescue. Source-indexed values are held in
    // a parallel vector and re-placed in parameter order below.
    std::vector<llvm::Value*> sourceVals(call->args.size(), nullptr);
    // narrow #4834: argument-position §8.6 boxes to release after the call.
    std::vector<llvm::Value*> chainArgBoxReleases;
    // fix #10616 (§28.3.11 *Unbound owned temporaries* / §28.8 / §12.8,
    // v0.361): the chain arguments that are FRESH OWNED CLASS PRODUCERS at an
    // `owned` chain-target formal. The callee TAKES those values (§28.8), so
    // only the unwind-only transient was registered for them — and, exactly as
    // `buildOrderedArgs` does for the `new` site, that transient is ERASED
    // just before the call, so the callee's own disposal is the single one
    // (dispose-exactly-once).
    std::vector<llvm::AllocaInst*> chainOwnedArgSlots;
    // Which channel the chain arguments' discharges were registered on: the
    // root-scope queue when the constructor body's root scope does not exist
    // yet (the leading chain call), the enclosing scope otherwise.
    bool chainOwnedArgSlotsOnPending = false;
    // #9543 step P0.2 (design note 5 rule 6): the leading chain call, which
    // no scope encloses, opens a root cleanup scope for its arguments; it
    // ends after the call (the K8.1 boundary named at its `close` below). The constructor
    // body's root-scope queue (`pendingChainOutDisposals_`) is still the
    // channel for what outlives the call, so the arguments' channel is chosen
    // by whether a scope enclosed the chain, not by the root cleanup scope.
    RootCleanupScope chainRoot(*this);
    const bool chainOutsideScopes = chainRoot.open;
    for (std::size_t ai = 0; ai < call->args.size(); ++ai) {
        const auto& a = call->args[ai];
        // The bound parameter index for this source argument. A `continue`
        // below (unknown-name defensive branch) leaves `paramToArg` with no
        // entry for this `ai`, so skip — no formal to consult, no slot to
        // fill, and a duplicate-name call's first write is silently dropped
        // in favour of the last (sema-rejected; the failure mode is the same
        // as the pre-fix positional pairing on those unreachable shapes).
        //
        // fix #4956 (§17.13 "the discard `_`" / §22.6 "out _" / §12.8,
        // v0.307): computed BEFORE the `!a.value` branch further down,
        // because an admitted `out _` argument has a null `a.value` BY
        // DESIGN (Node.hpp `CallArgument::value`: "null when isDiscard")
        // and still needs its BOUND formal to size the discard's scratch
        // slot below.
        int pi = -1;
        for (std::size_t j = 0; j < paramToArg.size(); ++j) {
            if (paramToArg[j] == static_cast<int>(ai)) {
                pi = static_cast<int>(j);
                break;
            }
        }
        if (pi < 0) continue;
        // The formal modifier lives on the chain TARGET ctor's parameter — at
        // the BOUND position, not the source position.
        std::string_view formalMod;
        if (auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                target->params[pi]))
            formalMod = ps->modifier;
        llvm::Value* v = nullptr;
        if (a.isDiscard) {
            // fix #4956: `this(out _, n)` / `base(out _, n)` against a sole
            // `(out y: int, x: int)` chain target used to fall into the
            // `!a.value` branch below (fix #2579, predating this discard
            // form's admission into chain-call argument position) and
            // RETURN WITHOUT EMITTING THE CALL AT ALL — so the target ctor's
            // entire body (`y := 9; Tag := $"O{x}"`) never ran and `Tag`
            // observed empty where §12.8's "the chained-to constructor runs
            // to completion" promises `O3`.
            //
            // §17.13: "`out _` does not introduce a variable; the receiving
            // slot is internal to the compiler and is not observable" — the
            // same rescue `buildOrderedArgs` performs for an ordinary call's
            // `out _` (LlvmBackend_Assign.cpp, fix #1301) and `lowerNew`'s
            // own `out _` admission (fix #2658/#3081), sized here from the
            // CHAIN TARGET's own formal (`target->params[pi]`) since a chain
            // call has no ordinary imported/local parameter list to read.
            //
            // Every OTHER discard shape (`ref _`, `out var _`, an
            // unmodified `_`, ...) is already a parse-time Severity::Error
            // (Parser_Decls.cpp) and never reaches codegen at all
            // (Driver.cpp gates `emitModule` on `!diagnostics.hasErrors()`),
            // so `formalMod == "out"` is the only shape reachable here; the
            // `else` chain below preserves the pre-fix silent-return for any
            // other (unreachable, defensive) modifier rather than risk a new
            // path through unverified territory.
            if (formalMod == "out") {
                llvm::Type* slotTy = i32();
                if (const sema::TypeRef* fty = paramTypeOf(target->params[pi]))
                    slotTy = lowerTypeRef(fty);
                v = entryAlloca(slotTy);
            }
        } else if ((a.modifier == "out owned var" ||
                    // fix #3842 (§A.4 / §22.4, v0.289 L2): `out owned var` is
                    // RETIRED and `out var x` is its replacement, adopting the
                    // resolved parameter's classification (§22.4). Gated on
                    // the CHAIN TARGET's formal — read a few lines above at the
                    // bound position `pi` — so an ordinary `out var` against a
                    // BORROWING `out` formal still adopts a borrow and registers
                    // nothing, exactly as `ensureCtorOutVarSlots`' landed
                    // `out owned`-formal-gated arm (LlvmBackend_Calls2.cpp,
                    // #3842-adjacent) does for `new T(out var x)`.
                    //
                    // MEASURED on the #4975 imported-base shape
                    // (`base(out var recipient)` × 50): without this the
                    // ownership pass still marked the recipient Owned (the
                    // §28.3 must-use warning fired) but codegen registered no
                    // reclamation and no scope-end disposal — the destructor
                    // ran, the block was never freed, and `Counted.Live()`
                    // settled at 50 instead of 0.
                    (a.modifier == "out var" && formalMod == "out owned")) &&
                   a.value) {
            // fix #4975 (§22.4/§28.3/§28.11, v0.307): `this(out owned var x,
            // ...)` / `base(out owned var x, ...)` — a chain-call recipient
            // declared fresh via `out owned var`. Exactly the #4994 `out var`
            // gap (isByRefMod already lists "out owned var", so `lvalueAddr`
            // below has no address for a fresh identifier and the call would
            // fall into the #1386 ICE), plus the ownership bookkeeping
            // `ensureCtorOutVarSlots`' identical `out owned var` arm
            // (LlvmBackend_Calls2.cpp) already performs for a `new
            // T(out owned var x)` call — mirrored verbatim here for the
            // structurally-identical chain-call site (`out owned` is only
            // ever admitted on a class/interface parameter, §28.1, so a bare
            // pointer alloca suffices, no per-parameter slotTy lookup).
            if (auto* idoo = dynamic_cast<const ast::IdentifierExpr*>(
                    a.value.get())) {
                sema::Symbol* symoo = ctx_.exprSymbol(*idoo);
                auto* locoo = dynamic_cast<sema::LocalSymbol*>(symoo);
                bool alreadyMapped = (locoo && locoo->decl &&
                                      locals_.count(locoo->decl)) ||
                                     locals_.count(idoo);
                if (!alreadyMapped) {
                    llvm::AllocaInst* outSlot = entryAlloca(ptrTy());
                    builder_.CreateStore(
                        llvm::ConstantPointerNull::get(ptrTy()), outSlot);
                    locals_[idoo] = outSlot;
                    if (locoo && locoo->decl) locals_[locoo->decl] = outSlot;
                    const void* declKey =
                        locoo && locoo->decl
                            ? static_cast<const void*>(locoo->decl)
                            : static_cast<const void*>(idoo);
                    outOwnedRecipients_.insert(declKey);
                    const sema::TypeRef* recipTy =
                        (locoo && locoo->declType) ? locoo->declType
                                                   : ctx_.exprType(*idoo);
                    if (currentFn_ == unwindIneligibleFn_ &&
                        !emittingDisposerBody_ &&
                        outOwnedRecipientDisposes(recipTy) &&
                        !unwindIneligible_.count(declKey)) {
                        // fix #4975: `emitChainCall` runs before the ctor
                        // body's root dispose scope exists (no
                        // `disposeStack_` entry yet — the leading `base(...)`
                        // / `this(...)` chain call precedes the first
                        // `lowerScopedBlock`), so queue via the same
                        // root-scope registration channel `pendingOwnedParams_`
                        // uses instead of pushing into `disposeStack_.back()`
                        // directly; drained by the first `lowerScopedBlock`.
                        Disposal d{outSlot, nullptr};
                        if (locoo && locoo->autoDropAtScopeEnd)
                            d.dynamicDispose = true;
                        else
                            d.unwindOnly = true;
                        pendingChainOutDisposals_.push_back(d);
                    }
                    v = outSlot;
                }
            }
        } else if (a.modifier == "out using var" && a.value) {
            // fix #4975 (§22.4/§28.9/§28.11, v0.307): `this(out using var x,
            // ...)` / `base(out using var x, ...)` — same gap as the
            // `out owned var` arm above, mirroring `ensureCtorOutVarSlots`'
            // `out using var` arm. A chain call is never `Weak<T>.
            // TryUpgrade` (that path exists only for a member-access callee
            // on the builtin `Weak<T>` receiver), so this always takes the
            // dynamicDispose (owned class-element) branch, never
            // sharedHandle, and the scope-bound disposal is unconditional
            // (the `using` obligation, always discharged at scope end).
            if (auto* iduv = dynamic_cast<const ast::IdentifierExpr*>(
                    a.value.get())) {
                sema::Symbol* symuv = ctx_.exprSymbol(*iduv);
                auto* locuv = dynamic_cast<sema::LocalSymbol*>(symuv);
                bool alreadyMapped = (locuv && locuv->decl &&
                                      locals_.count(locuv->decl)) ||
                                     locals_.count(iduv);
                if (!alreadyMapped) {
                    llvm::AllocaInst* outSlot = entryAlloca(ptrTy());
                    builder_.CreateStore(
                        llvm::ConstantPointerNull::get(ptrTy()), outSlot);
                    locals_[iduv] = outSlot;
                    if (locuv && locuv->decl) locals_[locuv->decl] = outSlot;
                    mapSuspendLocalSlot(iduv, outSlot);
                    const sema::TypeRef* recipTy =
                        (locuv && locuv->declType) ? locuv->declType
                                                   : ctx_.exprType(*iduv);
                    if (outOwnedRecipientDisposes(recipTy)) {
                        // fix #4975: same root-scope registration channel as
                        // the `out owned var` arm above (no disposeStack_
                        // scope exists yet at chain-call time).
                        Disposal disp{outSlot, nullptr};
                        disp.dynamicDispose = true;
                        pendingChainOutDisposals_.push_back(disp);
                    }
                    v = outSlot;
                }
            }
        } else if (a.modifier == "out var" && a.value) {
            // fix #4994 (§22.4 / §12.8, v0.307): `this(out var z, n)` /
            // `base(out var z, n)` — a chain-call with a NAMED `out var`
            // recipient. The formal's `out` modifier goes through the alias
            // path below (`isByRefMod` is true for "out var"), but
            // `lvalueAddr` has no address for a fresh local declared inline
            // at the call site (the IdentifierExpr has no address until the
            // slot is pre-created here), so that path would return null and
            // the code would hit the #1386 ICE below. Pre-create the
            // recipient's slot BEFORE the alias path sees it, exactly as
            // `ensureOutVarSlots` does for an ordinary call and
            // `ensureCtorOutVarSlots` does for a `new T(out var x)` call.
            // The slot is sized from the CHAIN TARGET's formal parameter
            // (`target->params[pi]`), not the source argument, which has no
            // parameter of its own. §22.3 copy-out on normal return: the
            // aliased slot is the recipient; the callee writes through the
            // address directly (the same way a bare `out` param works on
            // this path), so no separate copy-out step is needed — the
            // recipient is written at its own storage address.
            if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(a.value.get())) {
                sema::Symbol* sym = ctx_.exprSymbol(*id);
                auto* loc = dynamic_cast<sema::LocalSymbol*>(sym);
                bool alreadyMapped = (loc && loc->decl && locals_.count(loc->decl)) ||
                                    locals_.count(id);
                if (!alreadyMapped) {
                    llvm::Type* slotTy = i32();
                    if (const sema::TypeRef* fty = paramTypeOf(target->params[pi]))
                        slotTy = lowerTypeRef(fty);
                    llvm::AllocaInst* slot = entryAlloca(slotTy);
                    // §7.9 default init: store zero/null so a skipped-call path
                    // (e.g. short-circuit `and`/`or`) reads a defined value.
                    builder_.CreateStore(llvm::Constant::getNullValue(slotTy), slot);
                    locals_[id] = slot;
                    if (loc && loc->decl) locals_[loc->decl] = slot;
                    v = slot;
                }
            }
        } else if (!a.value) {
            // fix #2579: the call never runs — release any bracket pins
            // recorded by earlier args so their refcount isn't stranded.
            emitAccessorRefArgWriteBacks(accessorRefArgs, /*emit=*/false);
            subst_.unscopedWrite().semaTypes = std::move(savedSemaForChainArgs);  // #3501
            return;
        } else if (isByRefMod(a.modifier) || isByRefMod(formalMod)) {
            // §22.3 alias path: a true-alias location has an address the
            // callee writes through directly.
            llvm::Type* et = nullptr;
            v = lvalueAddr(*a.value, et);
            // §22.3 bracket path: an indexer slot / property has no address
            // to alias; emit the copy-IN and record the copy-OUT, restricted
            // to plain ref/out (out owned etc. are not bracket-admitted,
            // §22.3) — exactly the imported-method fallback in lowerCall.
            if (!v && (formalMod == "ref" || formalMod == "out")) {
                // fix #9606 (§22.3 / §28.9, v0.360): a `string` formal — the
                // chain target's store through it is
                // `lowerStringRefParamStore` (always owning), `ref` and `out`
                // alike. See buildOrderedArgs.
                const bool strFormal = isStringTypeRef(
                    paramTypeOf(target->params[pi]));
                v = emitAccessorRefArgCopyIn(
                    *a.value, /*paramTy=*/nullptr,
                    /*isOut=*/formalMod == "out", accessorRefArgs,
                    /*calleeStoreOwnsSlot=*/strFormal);
            }
        } else {
            v = lowerExpr(*a.value);
            // fix #3433 (§4.7 / §22.7, v0.283): a unit-typed argument has NO
            // lowered value — `()` lowers to LLVM `void`, so `lowerExpr`
            // returns null for it — and the chain target's signature still has
            // a slot for it (`lowerParamType` substitutes the §4.7 placeholder
            // byte for the `void` a unit parameter would otherwise lower to).
            // Routed through the SAME predicate the ordinary call-argument
            // position uses, so `base(C.Nothing())` and `new B(C.Nothing())`
            // agree by construction instead of the chain spelling alone
            // reporting the #1386 ICE below. Deliberately NOT applied on the
            // §22.3 ref/out branch above: there a null `v` means no ADDRESS was
            // obtained, and the callee's formal is a `ptr` — a placeholder byte
            // would be malformed IR, not a rescue.
            //
            // fix #3791: pass the BOUND parameter index `pi`, not the source
            // `ai`, so a `this(C.Nothing(), b := ...)` form resolves the
            // unit-rescue against the parameter the named arg ACTUALLY binds
            // to (which is the only position whose formal type can be `()`).
            if (!v) v = unitValueForCtorParam(v, target,
                                              static_cast<std::size_t>(pi),
                                              a.value.get());
            // narrow #4834 (§8.6 / §5.1 / §14.2 clause 5 / §22.8 step 1,
            // v0.307): a value-typed argument bound to an Object/interface
            // formal is BOXED, exactly as `buildOrderedArgs` boxes it at a
            // `new`/method call site. This lowering never did, so `base(n)`
            // / `base(v := n)` / `this(v := 1)` against a `v:
            // IComparable<int>` formal passed the raw `i32` into the `ptr`
            // slot — `bezelc: codegen error: IR verification failed`.
            // `boxForTarget` is the sole decision-maker (a no-op for a
            // reference source or a non-Object/interface formal). The fresh
            // box is a §28.3 unbound owned temporary: released after the
            // direct call below when the target's body provably does not
            // retain the parameter (#2952's discipline), else leaked — the
            // safe direction.
            if (v) {
                llvm::Value* savedBoxMint = lastBoxMint_;
                lastBoxMint_ = nullptr;
                // §28.9 (v0.361): as buildOrderedArgs, a borrow when the
                // target's body provably keeps nothing.
                keepFnValueAtObjectFormal(followManaged(ManagedValue{}, v),
                                          paramTypeOf(target->params[pi]),
                                          a.value.get(), localCtorDeclOf(*target),
                                          static_cast<std::size_t>(pi));
                v = boxForTarget(v, paramTypeOf(target->params[pi]),
                                 a.value.get());
                if (v && lastBoxMint_ && v == lastBoxMint_) {
                    const ast::ConstructorDecl* tcd = localCtorDeclOf(*target);
                    if (tcd && isCalleeParamNonEscaping(
                                   tcd, static_cast<std::size_t>(pi)))
                        chainArgBoxReleases.push_back(v);
                }
                lastBoxMint_ = savedBoxMint;
            }
            // fix #4904 (§5.1 "Implicit conversions" / §22.6 stage 3 / §12.8,
            // v0.307): sema admits a chain argument by §5.1 applicability, so
            // an `int` argument bound to a `long`/`double`/... formal is
            // legal, and the widening it implies is this site's to emit —
            // exactly what `buildOrderedArgs` does at a `new`/method call and
            // `fillOmittedCtorSlots` below already does for the omitted
            // slots' DEFAULTS. This loop never did it for a SUPPLIED
            // argument, so `this(y := 3)` into `y: double` passed `i32 3` to
            // a `double` parameter: MEASURED `bezelc: codegen error: IR
            // verification failed` ("Call parameter type does not match
            // function signature"), positional and named alike. Keyed on the
            // BOUND slot `pi` (the #3791 binding). Only for a NON-generic
            // target, for the reason the default fill gives: for a generic
            // one `it->second` is the T→i32 template, not the authority.
            // A no-op for any non-numeric pair (a boxed `ptr`, a string).
            //
            // §5.1 "Nullable conversions" is the same obligation one `?`
            // further: `S` converts to `T?` via `S → T → T?`, so an `int`
            // bound to a `long?` / `int?` formal is widened and then wrapped
            // in the tagged `{i8, T}` payload — MEASURED pre-fix as the same
            // IR verification failure. `coerceReturnToNullableValue` is the
            // existing widen-then-wrap for exactly that composition (and a
            // no-op for a non-nullable formal or an already-tagged value).
            if (v && targetCls->genericParams.empty()) {
                const sema::TypeRef* fty = paramTypeOf(target->params[pi]);
                const bool srcUns = isUnsignedTargetExpr(*a.value);
                llvm::FunctionType* fnTy = it->second->getFunctionType();
                if (fty && isNullableValueTy(fty))
                    v = coerceReturnToNullableValue(
                        v, fty, srcUns, /*sourceIsNullableRef=*/false,
                        a.value.get());
                else if (static_cast<std::size_t>(pi) + 1 <
                         fnTy->getNumParams())
                    v = coerceNumericToType(
                        v, fnTy->getParamType(static_cast<unsigned>(pi) + 1),
                        srcUns);
            }
        }
        if (!v) {
            // #1386: ICE — the expression kind is not yet handled by codegen.
            // fix #4956 defensive note: `a.value` is null for a discard
            // argument (Node.hpp: "value: null when isDiscard"), and the
            // `a.isDiscard` branch above only ever leaves `v` null for a
            // discard shape that parsing already rejects before codegen runs
            // (see that branch's comment) — but should that invariant ever
            // be wrong, fall back to the call's own span rather than
            // dereference a null `a.value`.
            emitAccessorRefArgWriteBacks(accessorRefArgs, /*emit=*/false);
            ctx_.diagnostics().report(
                Severity::Error,
                a.value ? a.value->span.begin : call->span.begin,
                "internal: lowerExpr returned null for base-constructor "
                "argument — #1386");
            subst_.unscopedWrite().semaTypes = std::move(savedSemaForChainArgs);  // #3501
            return;
        }
        // fix #10616 (§28.3.11 *Unbound owned temporaries* / §28.3 *A callee
        // that stores a plain argument* / §28.9 / §28.11 / §12.8, v0.361): a
        // FRESH OWNED CLASS PRODUCER in chain-argument position is an
        // unbound owned temporary (§28.3.11) at a BORROW (plain) formal — the
        // SAME position, and the SAME obligation, as a `new` site's argument,
        // which `buildOrderedArgs`'s class-instance arm discharges at the
        // scope end through the object's own vtable (#1019). This site lowers
        // the chain arguments with its own loop, so before this fix the arm
        // never ran here: the value was owned by NOBODY and leaked. MEASURED
        // on r30-c1, issue #10616's repro verbatim (`base(new Res())`, 200
        // iterations, `bezelc --sanitize=address`): "Direct leak of 3200
        // byte(s) in 200 object(s)"; the DIRECT twin (`new Box(new Res())`)
        // is clean.
        //
        // THE CLASSIFIER AND THE REGISTRATOR ARE THE SHARED ONES (the same
        // pair `buildOrderedArgs` reads), so the two spellings cannot drift.
        // The registration channel is the chain site's own: the leading
        // `base(...)` / `this(...)` chain call runs BEFORE the constructor
        // body's root dispose scope exists (the chain call precedes the
        // first `lowerScopedBlock`), so the discharge is queued on
        // `pendingChainOutDisposals_` — the SAME root-scope channel the
        // `out owned var` / `out using var` chain arms use (fix #4975) — and
        // drained into the ROOT scope by that first `lowerScopedBlock`.
        //
        // THE `owned` FORMAL. An `owned` chain-target formal TAKES the value
        // (§28.8): the CALLEE disposes it, so only the unwind-only transient
        // is registered — and, exactly as `buildOrderedArgs` does, that
        // transient is ERASED just before the call, so the callee's own
        // disposal is the single one (dispose-exactly-once).
        // fix #11458 (§29.11, v0.377): as at a direct construction.
        bool argWrapperMinted = false;
        if (a.value && !isByRefMod(a.modifier))
            v = wrapChainEnumerableArg(
                v, *target, static_cast<std::size_t>(pi), chainFormalSema,
                a.value.get(), chainOwnedArgSlots, argWrapperMinted,
                chainOutsideScopes ? pendingChainOutDisposals_
                                   : disposeStack_.back());
        if (argWrapperMinted) chainOwnedArgSlotsOnPending = chainOutsideScopes;
        if (isFreshOwnedClassArgProducer(a.value.get(),
                                         /*transferredOwnedSlotNulled=*/false,
                                         argWrapperMinted)) {
            // The chain target's formal modifier, at the BOUND position (§22.5).
            std::string_view boundMod;
            if (auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                    target->params[pi]))
                boundMod = ps->modifier;
            std::vector<Disposal>& sink = chainOutsideScopes
                ? pendingChainOutDisposals_ : disposeStack_.back();
            chainOwnedArgSlotsOnPending = chainOutsideScopes;
            if (llvm::AllocaInst* tslot = registerFreshOwnedClassArgTemp(
                    a.value.get(), v, boundMod, sink)) {
                if (boundMod == "owned") chainOwnedArgSlots.push_back(tslot);
            }
        }
        sourceVals[ai] = v;
    }
    // Build the per-slot argument vector. `byFormal[pi]` holds the target's
    // parameter `pi`'s lowered value, or null while it is still omitted —
    // filled from `sourceVals[paramToArg[pi]]` for a bound slot, and left for
    // `fillOmittedCtorSlots` below otherwise.
    //
    // narrow #4791 (§22.5 "Optional parameters and named arguments" /
    // §22.6 stage 1 binding / §22.8 step 1, v0.307): a NAMED chain argument
    // that skips a leading/interior default (`base(y := n)` against
    // `constructor(x: int := 1, y: int := 0)`) leaves a HOLE, not a trailing
    // run — parameter 0 (`x`) is omitted while parameter 1 (`y`) is supplied.
    // The pre-fix code here `push_back`ed only the BOUND slots' values in
    // parameter order, so the omitted slot simply vanished from `args`
    // instead of being represented as a hole: the one supplied value (`n`)
    // landed at `args[1]` — the position `x` would have occupied — and the
    // OLD `fillOmittedCtorArgs` trailing-run wrapper then appended `y`'s
    // default right after it. The named argument was silently rebound to the
    // WRONG formal (`x = n, y = 0` instead of the correct `x = 1, y = n`).
    // Addressing `byFormal` by the BOUND slot index `pi` (never by push
    // order) and filling holes with `fillOmittedCtorSlots` — the #4550
    // per-slot fill the §22.10 inheritance-clause call below already uses for
    // exactly this "hole, not tail" shape — keeps every value at its own
    // parameter index regardless of which slots are supplied vs. defaulted.
    std::vector<llvm::Value*> byFormal(target->params.size(), nullptr);
    for (std::size_t pi = 0; pi < target->params.size(); ++pi) {
        int ai = paramToArg[pi];
        if (ai >= 0) byFormal[pi] = sourceVals[ai];
        // else: leave null for fillOmittedCtorSlots.
    }
    // fix #3777 (§22.5 "Optional parameters and named arguments" / §22.8 step 1
    // / §12.8, v0.286): the target was selected with an omitted §22.5-defaulted
    // slot ADMITTED, so this site now owes those slots their defaults — exactly
    // what a `new` site owes them. `fillOmittedCtorSlots` is the per-slot fill
    // for a constructor call in this file (fix #4550), shared with the §22.10
    // inheritance-clause call below; it also answers the LOCAL/IMPORTED
    // question, which the generic-inline gate below then reads instead of
    // asking the AST a second time.
    //
    // Evaluation order is §22.5's: the supplied arguments were lowered above in
    // source order, and each default is lowered after them, in parameter order,
    // with every earlier slot bound — so a default that reads an earlier
    // parameter (§22.5 "Permitted default-value expressions") sees the value
    // this call bound, and a default with side effects runs exactly once.
    //
    // The carried #3501 unit bindings are still active here on purpose: a
    // default is an expression of the TARGET's parameter list, so it is owed the
    // same substitution the arguments filling that list were lowered under.
    //
    // Numeric coercion of a default is applied only for a NON-generic target:
    // for a generic one `it->second` is the T→i32 TEMPLATE and the inline path
    // below binds each value at the formal's own SPECIALIZED lowered type, so
    // the template signature is not the authority.
    bool chainTargetIsLocal = localCtorDeclOf(*target) != nullptr;
    if (!fillOmittedCtorSlots(*target, it->second->getFunctionType(),
                              /*coerceNumericDefaults=*/
                              targetCls->genericParams.empty(), byFormal)) {
        // No default for some omitted slot (or it failed to lower, which
        // already reported). The call cannot be made — release the §22.3
        // bracket pins and leave, exactly as the `!a.value` edge above does.
        emitAccessorRefArgWriteBacks(accessorRefArgs, /*emit=*/false);
        subst_.unscopedWrite().semaTypes = std::move(savedSemaForChainArgs);  // #3501
        return;
    }
    // Every slot must now hold a value — checked here so a partial binding
    // can never push a null into `args` (LLVM would take that as a malformed
    // call), mirroring the same guard on the §22.10 inheritance-clause fill
    // below. `fillOmittedCtorSlots` returning true promises every slot is
    // filled, so reaching a null here is a codegen defect, and returning
    // quietly would skip the chained constructor body — the fields it assigns
    // keep their defaults. Report it (`internal:`, the #2434 / #2658
    // degradation convention) rather than miscompile silently.
    //
    // fix #4989 (#2924's disposition, §22.5 / §22.6, v0.307): Error, not
    // Warning. Skipping the chained constructor body leaves every field it
    // assigns at its calloc-zero default, so a string / class / collection
    // field is a null pointer the program then reads as an object — the
    // #2658 shape (UnsafePointer), and the #2922-measured SIGSEGV at 0x8.
    // Shipping a binary here would be a memory-safety hazard inside a
    // successful compile; the #4790 lowerNew twin made the same call.
    for (llvm::Value* v : byFormal) {
        if (v) continue;
        if (!ctx_.diagnostics().hasErrors())
            ctx_.diagnostics().report(
                Severity::Error, call->span.begin,
                "internal: a constructor-chain argument slot is still unfilled "
                "after default filling, so the chained constructor body does "
                "not run — #4791");
        emitAccessorRefArgWriteBacks(accessorRefArgs, /*emit=*/false);
        subst_.unscopedWrite().semaTypes = std::move(savedSemaForChainArgs);  // #3501
        return;
    }
    for (llvm::Value* v : byFormal) args.push_back(v);
    // fix #3501: the carried unit bindings cover the ARGUMENT loop ONLY. The
    // #617 block immediately below captures `subst_.semaTypes()` into
    // `savedSemaTyForBase` and rebuilds the base substitution from scratch, so
    // it must see exactly the map it saw before. Every early `return` inside the
    // loop restores it too: an emitter member left mutated on one exit edge is
    // the asymmetry #3505 catalogues, and this one would leak a `T -> ()`
    // binding into whatever the caller emits next.
    subst_.unscopedWrite().semaTypes = std::move(savedSemaForChainArgs);
    // §12 / §14 (issue #617): when the DERIVED class is non-generic but its
    // base is a CONCRETE generic instantiation (e.g. `class StringBox: Box<string>`
    // calling `base(s)`), subst_ is empty and the template ctor
    // `bz$Box$ctor(ptr, i32)` would be called with a `ptr` argument — an ABI
    // mismatch that LLVM rejects.  Build the concrete substitution from the
    // base type's recorded TypeRef (TypeSymbol::baseTypeRefs, parallel to
    // baseTypes, which carries the generic args for each base) and activate it
    // so the inline-ctor path below uses the right field layout and param types.
    auto savedSubstForBase = subst_.llvmTypes();
    auto savedSemaTyForBase = subst_.semaTypes();
    bool restoredSubstForBase = false;
    if (subst_.llvmTypes().empty() && targetCls && !targetCls->genericParams.empty()) {
        const sema::TypeRef* baseRef = nullptr;
        for (std::size_t bi = 0; bi < cs->parent->baseTypes.size(); ++bi) {
            if (bi < cs->parent->baseTypeRefs.size() &&
                cs->parent->baseTypes[bi] == targetCls) {
                baseRef = cs->parent->baseTypeRefs[bi];
                break;
            }
        }
        if (baseRef && !baseRef->genericArgs.empty()) {
            // fix #3143 (§14.1 / §2.5, v0.254): the base's parameter names
            // through the one both-sources walk. Read off `targetCls->decl`
            // alone, an IMPORTED generic base installed no substitution, so the
            // inlined base ctor kept its erased signature: measured on a real
            // two-module build, `class Child : GBase<Cell>` over an imported
            // `class GBase<T> ... constructor(owned f: T)` emitted
            // `call void @bz$…GBase$ctor(ptr, ptr)` against
            // `bz$…GBase$ctor(ptr, i32)` — "Call parameter type does not match
            // function signature", the exact ABI mismatch this block exists for.
            const std::vector<std::string_view> gpNames =
                sema::genericParamNames(targetCls);
            if (!gpNames.empty() &&
                gpNames.size() == baseRef->genericArgs.size()) {
                std::unordered_map<std::string_view, llvm::Type*> newSubst;
                std::unordered_map<std::string_view, const sema::TypeRef*> newSema;
                for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
                    std::string_view pname = gpNames[gi];
                    newSubst[pname] = lowerTypeRef(baseRef->genericArgs[gi]);
                    newSema[pname] = baseRef->genericArgs[gi];
                }
                subst_.unscopedWrite().llvmTypes = std::move(newSubst);
                subst_.unscopedWrite().semaTypes = std::move(newSema);
                restoredSubstForBase = true;
            }
        }
    } else if (!subst_.llvmTypes().empty() && targetCls && cs &&
               cs->parent != targetCls && !targetCls->genericParams.empty()) {
        // fix #2889 (§14.1 "Generic declarations" / §12 "Inheritance and
        // Dispatch" / §22.8 "Field initializers", v0.240): the inline path
        // below assumes "the param `T` of the base/sibling generic class shares
        // the name bound in subst_" (see the #585 comment right after
        // this block). That holds for `Wrapper<T> : Container<T>` and is what the
        // block above establishes for a NON-generic derived class, but it is
        // false for a GENERIC derived class that renames or concretises the
        // base's argument — `class D<U> : B<U>` and `class D<U> : B<string>`.
        // There the active substitution binds only `U`, so the inlined base
        // ctor's stores used the T→i32 PLACEHOLDER offsets while the object
        // (correct since #2889's classStruct half) is the specialized one:
        // measured on `GCtor<T> { v: T; owned cell: Cell; a: int }` at
        // T = string, `cell := new Cell()` landed 8 bytes early over `v` and
        // `d.cell.tag` then dereferenced the still-zero slot — SEGV.
        //
        // Same helper, same discipline as #2860/#2873/#2882: derive the base
        // instantiation's own substitution from the derived class's chain and
        // install it only when it resolves; an unresolvable chain leaves the
        // active substitution untouched and keeps today's behaviour.
        sema::TypeRef synth;
        synth.kind = sema::TypeRef::Kind::Named;
        synth.declaration = const_cast<sema::TypeSymbol*>(cs->parent);
        std::unordered_map<std::string_view, llvm::Type*> ancSubst;
        std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
        if (computeAncestorGenericSubst(&synth, targetCls, ancSubst, ancSema)) {
            subst_.unscopedWrite().llvmTypes = std::move(ancSubst);
            subst_.unscopedWrite().semaTypes = std::move(ancSema);
            restoredSubstForBase = true;
        }
    }
    // §12 / §14 (issue #585): when a generic substitution is active, the target
    // ctor function in ctorFns_ is the T→i32 TEMPLATE — calling it would store
    // the chained ctor's fields against the unspecialized layout and would
    // mismatch a non-int `T` argument (a `ptr` string passed to an `i32`
    // param). Inline the target ctor body instead, with the current
    // substitution active, so its field stores use the concrete specialized
    // layout. The param `T` of the base/sibling generic class shares the name
    // bound in subst_ (both `Container<T>` and `Wrapper<T>` name it `T`),
    // so the active substitution applies directly. The target's own
    // `base(...)`/implicit-base chain runs recursively inside inlineCtorBody.
    if (!subst_.llvmTypes().empty() && targetCls && !targetCls->genericParams.empty()) {
        // fix #3777: `chainTargetIsLocal` is `fillOmittedCtorArgs`'s answer to
        // the same question this line used to re-ask ("does the target carry a
        // source-written `ast::ConstructorDecl`?"). Asked once, so the fill and
        // the inline path cannot drift — and one fewer AST-gated read of a
        // symbol that may be imported (#3152).
        if (chainTargetIsLocal && args.size() == target->params.size() + 1) {
            // Save/restore the inlining frame state, then bind the chained
            // ctor's params to the lowered argument values and inline its body
            // onto the SAME object subobject (currentThis_).
            llvm::Value* subObj = currentThis_;
            auto savedLocals = locals_;
            auto savedParams = paramSlots_;
            auto savedRefParams = refParams_;  // fix #2579
            llvm::BasicBlock* savedUnwindTarget = unwindTarget_;
            std::size_t savedUnwindDepth = unwindScopeDepth_;
            locals_.clear();
            paramSlots_.clear();
            // fix #2579 / §22.3: bind the chained ctor's params. A ref/out
            // param's arg is now the caller's storage ADDRESS (alias path) or
            // the §22.3 copy-in slot (bracket path) — register it in
            // refParams_ so the inlined body's reads/writes dereference
            // through it, exactly as bindParameters does for a compiled ctor's
            // ref param. Without this the body loaded the pointer itself
            // (the #2283 shape, on the chain-call inline path). A plain param
            // keeps the paramSlots_ binding the inline path always used.
            for (std::size_t pi = 0; pi < target->params.size(); ++pi) {
                auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                    target->params[pi]);
                if (ps && isByRefMod(ps->modifier)) {
                    llvm::Type* elemTy =
                        ps->declType ? lowerType(ps->declType) : i32();
                    refParams_[target->params[pi]] = {args[pi + 1], elemTy};
                } else {
                    // fix #9659: record the inlined body's binding.
                    bindInlinedParam(target->params[pi], args[pi + 1]);
                }
            }
            inlineCtorBody(target, subObj);
            unwindTarget_ = savedUnwindTarget;
            unwindScopeDepth_ = savedUnwindDepth;
            currentThis_ = subObj;
            locals_ = std::move(savedLocals);
            paramSlots_ = std::move(savedParams);
            refParams_ = std::move(savedRefParams);
            // fix #2579 / §22.3: flush the copy-OUT of every accessor-mediated
            // ref/out argument now that the inlined chain-target body has
            // returned normally (!diverged_) — skipped on the throw edge per
            // §22.3's "on an exception exit no write-back occurs". Mirrors
            // lowerCall's post-call discipline.
            emitAccessorRefArgWriteBacks(accessorRefArgs, /*emit=*/!diverged_);
            if (restoredSubstForBase) {
                subst_.unscopedWrite().llvmTypes = std::move(savedSubstForBase);
                subst_.unscopedWrite().semaTypes =
                    std::move(savedSemaTyForBase);
            }
            return;
        }
    }
    if (restoredSubstForBase) {
        subst_.unscopedWrite().llvmTypes = std::move(savedSubstForBase);
        subst_.unscopedWrite().semaTypes = std::move(savedSemaTyForBase);
    }
    // fix #4077 (§22.10 "Constructor chaining" / §28.14 / §28.9, v0.295): the
    // chain-target ctor's call-bounded closure ARGUMENT-PASS release. A lambda
    // literal (or other +1 closure producer) passed as a chain argument is a
    // TRANSIENT — its closure cell (40 B) + env (env-sized) + capture cells
    // leak per call (LSan Direct in `bz$M.Derived$ctor`, measured 20000+8000
    // +2000 B / 500 iters) because the chain-call lowering path never
    // released the producer's +1 on return. The non-chain `new T(args)` site
    // already does this (LlvmBackend_Exprs2.cpp's `Emitter::lowerNew`, fix
    // #2305), as does the
    // generic-method-call site (LlvmBackend_Calls2.cpp's
    // `Emitter::lowerCallDispatch`, fix #1073): this
    // site was the missing twin. Collect the closures BEFORE the call, install
    // the unwind edge that drops them on a throw, then release on normal
    // return — exactly the #1073/#2305 discipline the `lowerNew`/`lowerCall`
    // sites already enforce, transplanted to the chain-call lowering. The
    // detection gate is the same triple the existing sites use: a formal
    // whose declared type is a function type, a source argument that is
    // recognized as a +1 closure producer, and a value bound into the call's
    // `args` vector — narrowed to the chain target's parameter index via the
    // same `paramToArg` map the §22.5 binding loop above already maintains.
    std::vector<llvm::Value*> chainClosureArgs;
    if (!diverged_) {
        for (std::size_t pi = 0; pi < target->params.size(); ++pi) {
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                target->params[pi]);
            // Match the §22.3 widening: only a plain (un-modified) function-
            // typed parameter can be the chain target's +1 closure slot. A
            // `ref`/`out`/`scoped` parameter is NOT call-bounded — the callee
            // may store it (§28.14), so we cannot drop the producer's +1 here.
            if (!ps || !ps->modifier.empty()) continue;
            sema::TypeRef* pt = paramTypeOf(ps);
            if (!pt || pt->kind != sema::TypeRef::Kind::Function) continue;
            const int ai = paramToArg[pi];
            if (ai < 0 || static_cast<std::size_t>(ai) >= call->args.size() ||
                !call->args[ai].value) continue;
            if (!isPlusOneClosureProducer(call->args[ai].value.get())) continue;
            const std::size_t argSlot = pi + 1;
            if (argSlot >= args.size() || !args[argSlot]) continue;
            chainClosureArgs.push_back(args[argSlot]);
        }
    }
    if (args.size() == it->second->arg_size()) {
        // fix #4575 (§22.8 step 1 "The base or chained constructor call" /
        // §12.8 "Constructor chaining" / §22.10 "Primary constructors",
        // v0.306): pre-populate the base's §22.10 primary positional fields
        // for `target` — the constructor a `this(...)` hop is ABOUT TO CALL
        // FOR REAL, right below — before making that call.
        //
        // §22.8 step 1: "For a `this(...)` chain, the chained-to constructor
        // runs to completion (its own steps of this sequence) before control
        // returns here" — so when `target`'s OWN step 1 is an explicit
        // `base(...)` into a base with NO ConstructorSymbol (a bare §22.10
        // primary parameter list and no explicit constructor —
        // `hasAnyConstructor(base) == false`), that step must actually WRITE
        // the base's positional fields. It does not: the `!target` arm of
        // THIS function (above, "base() with no matching base CONSTRUCTOR
        // symbol") declines to evaluate `call->args` for that shape, on the
        // documented assumption that "the base's positional-param fields
        // were already stored by prePopulateBasePositionalFields at the
        // `new` site" — true only when `target` IS the construction entry
        // point. Fix #3583 already added the parallel call for a
        // `this(...)` chain that resolves DIRECTLY to the enclosing class's
        // own PRIMARY constructor (`isThis && currentThis_` below, the
        // #1087 shape); this is its twin for a `this(...)` hop that instead
        // resolves to an EXPLICIT sibling constructor (`target`, non-null
        // here) whose own leading statement is the `base(...)` that needs
        // the values — a shape #3583 never reached.
        //
        // MEASURED on cafdfc52 (origin/main, this commit's parent), issue
        // #4575's own repro: `class B(n: int, s: string)` (no explicit
        // constructor) with `class D : B` declaring `constructor() this(1);
        // end` and `constructor(k: int) base(k, "x"); end`. `new D()`
        // selects `constructor()`; the `new` site itself skips
        // `prePopulateBasePositionalFields` entirely for an entry whose own
        // body chains via `this(...)` (`boundCtorChainsThis`,
        // LlvmBackend_Exprs2.cpp) — correct, since "the chain arm now runs
        // it" (per that call's own comment) — but the only chain arm that
        // ever did was the primary-landing one; this `target`-found arm
        // never did. Result: `bezelc` exits 0 with no diagnostic and the
        // program prints `0` and a blank line where `1` / `x` is correct.
        // The single-hop spelling — `new D(1)`, selecting `constructor(k:
        // int)` directly — was already correct, because THAT entry point's
        // own `base(...)` is what `prePopulateBasePositionalFields`
        // inspects.
        //
        // `args[0]` is the receiver; `args[1..]` are `target`'s own
        // parameters, in declaration order, ALREADY fully lowered and
        // defaulted (the `fillOmittedCtorArgs` call above, and this `if`'s
        // own arity guard). Reusing them here — rather than re-lowering
        // `call->args` a second time — is what keeps this exactly ONE
        // evaluation of each argument expression, per §22.5 "Evaluation
        // timing": `target`'s formal `k` is bound to the VALUE `this(1)`'s
        // own (single, real) evaluation of `1` already produced, not to a
        // second lowering of that expression. `ctorArgsByRefAbi=false`:
        // these are VALUES, matching every other non-top-level caller of
        // this function (the declaration comment, LlvmBackend_impl.hpp).
        //
        // fix #4584 (§22.8 step 0-2 / §22.10 / §12.8 / §22.5 "Evaluation
        // timing", v0.306): the `!isThis` half, which #4575 named above and
        // deliberately left alone ("a cross-class hop, not a same-class
        // sibling ... left as today's behavior"). It has the identical gap,
        // one class over. An explicit `base(...)` that resolves to an
        // EXPLICIT base constructor calls `target`'s compiled body — and if
        // `target`'s OWN leading statement is a `base(...)` binding ITS base's
        // §22.10 PRIMARY parameter list, nothing writes those slots: the
        // `!target` cascade above declines to lower the call's arguments for
        // that shape, on the documented assumption that
        // `prePopulateBasePositionalFields` already ran at the `new` site,
        // and for a THREE-level chain it did not.
        //
        // MEASURED on 97718f8a, issue #4584's own repro:
        //
        //   class B(n: int := 3, s: string := "dflt")
        //     public constructor(a: int) this(a, "ctor"); end constructor;
        //   end B;
        //   class D : B    public constructor(a: int) base(a, "d"); end; end D;
        //   class E : D    public constructor(a: int) base(a);      end; end E;
        //   new E(9)   // printed `0` and a blank line; `9` / `d` is correct
        //
        // `prePopulateBasePositionalFields(E, ...)` at the `new` site returns
        // at its top gate (`baseClassOf(E)` is `D`, which declares no primary
        // list of its own) and so never examines `B`; `E`'s `base(a)` then
        // lands HERE with `target` = `D`'s explicit constructor; and inside
        // `D`'s compiled body, `base(a, "d")` finds no `ConstructorSymbol` of
        // `B` for two arguments (`B`'s explicit constructor has arity 1 — the
        // call binds `B`'s PRIMARY list) and none of the three `!target` arms
        // above matches `!isThis` with two arguments and
        // `hasAnyConstructor(B)` true, so it does nothing at all. The
        // TWO-level twin (`new D(9)`, skipping `E`) was already correct —
        // there `D` IS the entry and its own `base(a, "d")` is exactly what
        // `prePopulateBasePositionalFields` inspects — and is pinned as a
        // control.
        //
        // `!targetCls->hasPositionalFields` is what keeps this exactly ONE
        // evaluation of `target`'s chain arguments, and it is the same
        // question `entryWalkFilledBase` asks in `emitImplicitBase`:
        // `prePopulateBasePositionalFields` recurses into
        // `prePopulateBasePositionalFields(targetCls, ...)` only through its
        // own `baseClassOf(t)->hasPositionalFields` top gate, so when
        // `targetCls` declares NO primary parameter list of its own, NO such
        // call was made anywhere for this construction and this one cannot
        // duplicate it. When `targetCls` DOES declare one, the entry walk may
        // have reached it and already lowered these very expressions — a
        // second lowering would evaluate a side-effecting chain argument
        // (`base(Counter.Next(), "d")`) twice, the #3562/#4485 defect class —
        // so that shape keeps today's behaviour. It is also unreachable from
        // the shape this fix is about: §22.10 lets only a primary chain to
        // `base(...)`, so a class with a primary parameter list cannot be the
        // `cs->parent` of an explicit `base(...)` at all; what varies here is
        // `targetCls`, the class one level DOWN.
        if (isThis || !targetCls->hasPositionalFields) {
            std::vector<llvm::Value*> targetArgVals(args.begin() + 1,
                                                     args.end());
            prePopulateBasePositionalFields(targetCls, currentThis_,
                                            targetArgVals, target,
                                            /*ctorArgsByRefAbi=*/false);
        }
        // fix #4077: install the unwind edge for the throw / propagate path.
        // Mirrors lowerCall's `closureArgUnwindCleanup` half (mutually
        // exclusive with the post-call release on every concrete edge).
        llvm::BasicBlock* savedClArgUnwind = unwindTarget_;
        if (!chainClosureArgs.empty() && !protoUniformFn())
            unwindTarget_ = closureArgUnwindCleanup(chainClosureArgs);
        // fix #10616 (§28.3 / §28.8 / §12.8, v0.361): the `owned` chain-target
        // formals' UNWIND-ONLY transients are erased just before the call, the
        // #993 discipline `buildOrderedArgs` applies at a `new` site: the
        // callee TAKES those values (§28.8) and disposes them itself, so the
        // caller's transient must not fire afterwards (dispose-exactly-once).
        // They fired already on the edge they exist for — a LATER argument
        // throwing before the call — which unwound through them.
        if (!chainOwnedArgSlots.empty() &&
            (chainOwnedArgSlotsOnPending || !disposeStack_.empty())) {
            std::vector<Disposal>& sink = chainOwnedArgSlotsOnPending
                ? pendingChainOutDisposals_ : disposeStack_.back();
            sink.erase(
                std::remove_if(sink.begin(), sink.end(),
                               [&](const Disposal& d) {
                                   return d.unwindOnly &&
                                          std::find(chainOwnedArgSlots.begin(),
                                                    chainOwnedArgSlots.end(),
                                                    d.slot) !=
                                              chainOwnedArgSlots.end();
                               }),
                sink.end());
        }
        builder_.CreateCall(it->second, args);
        unwindTarget_ = savedClArgUnwind;
        // fix #4077: normal-edge release. The throw / propagate edge already
        // dropped these via the unwind cleanup above (mutually exclusive
        // branches, exactly the lowerCall / lowerNew discipline). Skipped
        // when the call diverged so we never double-release.
        if (!diverged_) {
            // narrow #4834: §28.3 discharge of the argument-position boxes
            // queued above (normal edge only; a throw leaks them — safe).
            for (llvm::Value* b : chainArgBoxReleases)
                refs_->emitBoxRelease(b);
            for (llvm::Value* cl : chainClosureArgs)
                if (!protoUniformFn()) refs_->emitClosureRelease(cl);
            // §28.3.11 K8.1 (v0.361): the chain call is the boundary of the
            // temps its arguments parked (no statement encloses it).
            chainRoot.close(ManagedValue{});
            // fix #4077 (cell half, §27.5 / §28.9, v0.295): the §28.14
            // CAPTURE-CELL half of the closure release above. The closure's
            // ENV pointed at a freshly-allocated capture cell (the boxed `x`
            // for `lambda() => new Res(x)`, allocated inline by lowerLambda
            // in this same Derived$ctor frame); the envdtor drops the env's
            // contents but, per its documented PRIME-DIRECTIVE posture, NOT
            // the capture cell itself. `lowerLambda` recorded those cells
            // in `lastLambdaCapturedCells_`; consume them here so the cell
            // is freed at THIS call site rather than leaking until the
            // outer (Derived$ctor body) scope ends — a leak the pre-fix
            // measurement pinned at 4 B/iter × 500 = 2000 B over the
            // repro's 500 iterations (LSan Direct in
            // `bz$M.Derived$ctor`). Mirrors `lowerCall`'s §28.14 release
            // loop in LlvmBackend_Calls2.cpp's `Emitter::lowerCallDispatch` —
            // gated on the same
            // vector the closure release uses, so it is exactly as wide
            // and never misses a slot. The helper re-runs every per-cell
            // soundness check (#966 / #1017 owner-disposal deferral,
            // #969/#3403 shallower-scope skip) so the addition here is
            // purely the opportunity to decide.
            // fix #4077 (§27.5 / §28.9 / §28.14, v0.295, the chain-call
            // site): the chain call is the CONSTRUCTOR's first lowering
            // step — it runs in emitConstructorBody BEFORE any scoped body
            // block has been pushed onto `disposeStack_`, so
            // `consumeLastLambdaCapturedCells`'s default arm (which writes
            // the cell-free disposal onto `disposeStack_.back()` to be
            // discharged at the nearest scope end) would dereference an
            // empty stack and SIGSEGV. The chain-call ctor body is the
            // captured cell's enclosing scope — there's no further body in
            // the typical chain-only ctor, so a transient disposal-scope
            // pushed here, drained by `emitDisposals` immediately, is the
            // right lifetime: the cell is freed at the chain-call return
            // point, mirroring `lowerCall` / `lowerNew`'s §28.14 discipline
            // (which run inside a scope already on the stack). The
            // helper's #966/#1017/#969/#3403 soundness checks still gate
            // every entry — owner-disposal deferral still pushes onto
            // `disposeStack_[ownerScopeIdx]` if a higher-scope disposal
            // reads through the cell (the helper's `if (disposeStack_
            // .empty())` check, however, would never fire here:
            // we just pushed the transient scope, and that scope is at
            // index 0). Empty after — the transient scope is local to
            // this site.
            if (!chainClosureArgs.empty() && !disposeStack_.empty()) {
                consumeLastLambdaCapturedCells();
            } else if (!chainClosureArgs.empty()) {
                // Empty stack arm: chain-call ctor with no enclosing
                // scope. Push a transient scope, let the helper register
                // the cell-free on it, then drain it here at the
                // chain-call's normal-return edge. The helper's
                // `disposeStack_.back().push_back(dc)`
                // writes to THIS scope (now at index 0), not to a
                // stale empty stack.
                //
                // fix #4077 (depth half, §28.3, v0.295, the chain-call
                // empty-stack arm): the entries in lastLambdaCapturedCells_
                // for the chain-call's lambda were PUSHED when the
                // args were lowered — when disposeStack_.size() was
                // still 0 — so their LastCellEntry::pushScopeDepth is 0.
                // consumeLastLambdaCapturedCells' #4261 skip-block
                // (`if (ce.pushScopeDepth < currentScopeDepth) continue;`)
                // rejects those entries (0 < 1 → skip), so the captured
                // cell leaks per-call. Rebase the chain-call's lambda's
                // entries to the post-transient-push depth so the helper
                // processes them; entries from a NESTED lambda lowered
                // inside the chain-call's lambda's body share the same
                // pre-push depth (the inner lowering happens in the same
                // outer scope frame), so they are rebased too. Compare
                // against the pre-push depth, NOT 0: a future call site
                // that pushes its own scope first (and so lowers the
                // lambda at depth N, then pushes the transient to N+1)
                // would otherwise rebase the wrong entries — here we only
                // own the `disposeStack_.size()`'s-old-depth ones.
                const std::size_t preTransientDepth = disposeStack_.size();
                disposeStack_.emplace_back();
                const std::size_t transientDepth = disposeStack_.size();
                for (auto& ce : lastLambdaCapturedCells_) {
                    if (ce.pushScopeDepth == preTransientDepth)
                        ce.pushScopeDepth = transientDepth;
                }
                consumeLastLambdaCapturedCells();
                emitDisposals(disposeStack_.back(), /*isUnwind=*/false);
                disposeStack_.pop_back();
            }
        }
        // fix #2579 / §22.3: flush the copy-OUT of every accessor-mediated
        // ref/out argument now that the chain-target ctor call has returned
        // normally (!diverged_) — skipped on the throw edge per §22.3's "on
        // an exception exit no write-back occurs". Mirrors lowerCall's
        // post-call discipline.
        emitAccessorRefArgWriteBacks(accessorRefArgs, /*emit=*/!diverged_);
    } else {
        // fix #2579: arg-count mismatch — the call never ran, so no §22.3
        // write-back is owed; release the bracket pins.
        emitAccessorRefArgWriteBacks(accessorRefArgs, /*emit=*/false);
    }
}


// fix #9499 (§22.7 / §22.8, v0.360): the compiled PER-INSTANTIATION
// constructor — the escape from the generic constructor-body inlining
// re-entrancy (see the guard in `inlineCtorBody`).
//
// `void(ptr this, params...)`: the instance under construction plus the
// constructor's own parameters, at the CONCRETE types the inline path bound
// the call site's arguments into (so the call that reaches this function and
// the body that runs here agree on the signature).
//
// Created on demand — the FIRST re-entrant request for that constructor and
// instantiation — and cached per (constructor, type-argument signature,
// parameter-type vector). The BODY is emitted at the END of the module
// (`emitInstCtorBodies`), under the instantiation's own type-argument
// substitution: a generic instantiation's field layout and field stores are
// the concrete ones, and the substitution is not active at the end of the
// module.
llvm::Function* Emitter::instCtorFnFor(sema::ConstructorSymbol* cs,
                                       const std::string& sig,
                                       const std::vector<llvm::Type*>& paramTys) {
    for (const InstCtorEntry& e : instCtorEntries_)
        if (e.cs == cs && e.sig == sig && e.paramTys == paramTys)
            return e.fn;

    std::vector<llvm::Type*> argTys;
    argTys.push_back(ptrTy());  // this
    for (llvm::Type* t : paramTys) argTys.push_back(t);
    auto* fnType = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                           argTys, /*isVarArg=*/false);
    // The name mirrors the `bz$<Type>$…` convention of the other per-type
    // entry points (`bz$<Type>$ctor`, `bz$<Type>$init`, …); the instantiation
    // signature disambiguates a generic class's instantiations. LLVM
    // uniquifies the name if two entries collide.
    //
    // fix #10630 (§22.6 / §2.8.3 rule 4, v0.361): the `I` marker keeps this
    // per-INSTANTIATION entry apart from the class's own cross-module
    // constructor symbol `bz$<Type>$ctor$<signature key>` — a generic class
    // whose constructor takes a CONCRETE parameter (`constructor(x: int)` in
    // `class Box<T>`) renders that key as "int", and the instantiation
    // signature of `Box<int>` is "int" too, so the two names would be equal
    // and LLVM's uniquifier would rename one of them (the cross-module one,
    // whose name the importer must reproduce). The marker sits where the
    // cross-module name has a SEPARATOR, so the two names differ in SHAPE,
    // not only in their tails.
    std::string name = "bz$" + type_identity::mangledTypeName(cs->parent) + "$ctorI";
    if (!sig.empty()) name += "$" + sig;
    auto* fn = llvm::Function::Create(fnType, llvm::GlobalValue::InternalLinkage,
                                      name, module_.get());
    // REGISTER BEFORE the body is emitted: the body lowers the very
    // constructor that asks for this class again, and that nested request
    // must find this function (and emit a CALL to it — the recursion becomes
    // a runtime call, not another inline).
    InstCtorEntry e;
    e.cs = cs;
    e.sig = sig;
    e.fn = fn;
    e.paramTys = paramTys;
    e.substTypes = subst_.llvmTypes();
    e.substSemaTys = subst_.semaTypes();
    instCtorEntries_.push_back(std::move(e));
    return fn;
}


// fix #9499 (§22.7 / §22.8, v0.360): the RE-ENTRANT construction — CALL the
// compiled per-instantiation constructor instead of inlining its body a second
// time.
//
// The constructor's own arguments are read from the slots the inline path
// bound them into: the values are the ones the INLINED body would have read
// (the inline path coerces each argument to the formal's concrete type
// before binding it, so the slot holds the coerced value), and a `ref`/`out`
// parameter's slot is the caller's storage ADDRESS — which is what the
// compiled constructor takes for it (§22.3).
//
// The compiled constructor reports a throw the way every compiled callee
// does: it leaves the exception in `bz_exc` and returns. The pending check
// below is the edge that notices — it reclaims the instance block and routes
// the exception to the enclosing unwind (§22.9), exactly as the ordinary
// (non-generic) constructor-call path does.
void Emitter::emitInstCtorCall(sema::ConstructorSymbol* cs,
                               const std::string& sig, llvm::Value* obj) {
    std::vector<llvm::Value*> callArgs;
    std::vector<llvm::Type*> paramTys;
    callArgs.push_back(obj);
    for (sema::Symbol* psym : cs->params) {
        auto rit = refParams_.find(psym);
        if (rit != refParams_.end()) {
            callArgs.push_back(rit->second.first);
            paramTys.push_back(ptrTy());
            continue;
        }
        auto pit = paramSlots_.find(psym);
        if (pit == paramSlots_.end()) {
            // DEFENSIVE: every path that reaches `inlineCtorBody` binds the
            // constructor's parameters BEFORE it (lowerNew's inline arm,
            // emitChainCall's inline path, and emitSpecializedImplicitBaseCtor's
            // parameterless-only path), so this is unreachable. Bind a zero
            // value rather than dropping the argument, so the call's arity
            // always matches the compiled constructor's signature.
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(psym);
            llvm::Type* formalTy =
                (ps && ps->declType) ? lowerType(ps->declType) : i32();
            callArgs.push_back(llvm::Constant::getNullValue(formalTy));
            paramTys.push_back(formalTy);
            continue;
        }
        llvm::AllocaInst* slot = pit->second;
        llvm::Type* slotTy = slot->getAllocatedType();
        callArgs.push_back(builder_.CreateLoad(slotTy, slot, "ctor.arg"));
        paramTys.push_back(slotTy);
    }
    llvm::Function* fn = instCtorFnFor(cs, sig, paramTys);
    if (!fn) return;
    builder_.CreateCall(fn, callArgs);
    emitNewPendingCheck(obj);
}


// fix #9499 (§22.7 / §22.8, v0.360): emit the recorded per-instantiation
// constructor bodies.
//
// Each body is the class's own constructor body (§22.8 step 3), emitted with
// the SAME compiled-constructor discipline as an ordinary compiled
// constructor: its own frame, the base/this chain first (§22.8 step 1), then
// the class's own field initializers (§22.8 step 2), then the body — and a
// throw leaves the exception in `bz_exc` for the CALLER's pending check (the
// compiled callee's own cleanup disposes the assigned owned fields and the
// base subobject; the caller's pending check reclaims the instance block).
//
// The re-entrancy guard is ARMED while the body is emitted: the constructor's
// own body constructs its own class, and that nested request must CALL this
// function rather than inline the body a second time.
//
// The worklist re-reads its size on every iteration, so a compiled
// constructor created while this loop runs (a constructor body that asks for
// one while it is being lowered) is emitted as well.
void Emitter::emitInstCtorBodies() {
    for (std::size_t i = 0; i < instCtorEntries_.size(); ++i) {
        InstCtorEntry& e = instCtorEntries_[i];
        if (e.emitted) continue;
        e.emitted = true;
        // COPY the entry's own facts into locals: emitting the body can
        // create ANOTHER entry (the body's own nested construction asks for
        // one), and that `push_back` may reallocate the vector — so the
        // reference `e` must not be read after the call.
        sema::ConstructorSymbol* cs = e.cs;
        llvm::Function* fn = e.fn;
        const std::string sig = e.sig;
        auto substTypes = e.substTypes;
        auto substSemaTys = e.substSemaTys;
        // The body is lowered under the INSTANTIATION's own type-argument
        // substitution: a generic instantiation's field layout and field
        // stores are the concrete ones (issue #585's ABI reason), and the
        // substitution is not active at the end of the module.
        auto savedSubst = subst_.llvmTypes();
        auto savedSemaTy = subst_.semaTypes();
        subst_.unscopedWrite().llvmTypes = std::move(substTypes);
        subst_.unscopedWrite().semaTypes = std::move(substSemaTys);
        const auto key = std::make_pair(cs, sig);
        ctorBodyInProgress_.insert(key);
        emitConstructorBody(cs, fn);
        ctorBodyInProgress_.erase(key);
        subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
        subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
    }
}


// §12 / §14 (issue #585): inline a constructor's body into the current function
// with the active generic substitution. `obj` is `this` (already the correct
// subobject), and the ctor's parameters must already be bound in paramSlots_.
// Runs the leading constructor chain (an explicit `base(...)`/`this(...)`, else
// the implicit base) FIRST, with no derived cleanup installed (§22.9 bullet 1:
// a chain-call throw is entirely the chained-to/base ctor's own responsibility
// — see #1555), then installs a constructor-cleanup block — routed to the
// enclosing unwind — as the propagate target for the remaining body/field-init
// steps only. For an ordinary (base-anchored) ctor the cleanup disposes
// assigned owned fields + the base subobject + frees `obj` (mirroring
// lowerNew's inline path and emitConstructorBody); for a `this(...)`-chaining
// ctor (§22.9 v0.181) it instead runs the fully-initialized instance's own
// generated-Dispose() core (destructor + owned fields + base chain) before
// freeing `obj`.
void Emitter::inlineCtorBody(sema::ConstructorSymbol* cs, llvm::Value* obj) {
    auto* cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl);
    if (!cd) return;
    // fix #9499 (§22.7 / §22.8, v0.360): the RE-ENTRANCY GUARD around the
    // generic constructor-body inlining.
    //
    // THE DEFECT (issue #9499): a GENERIC class whose constructor BODY
    // constructs an instance of its OWN class makes the COMPILER recurse
    // forever and die with a SIGSEGV (a stack overflow in codegen). The
    // cycle is
    //
    //   lowerNew(K<int>) → inlineCtorBody(K<int>) → lowerExpr(the ctor body)
    //                    → lowerNew(K<int>) → inlineCtorBody(K<int>) → …
    //
    // because a generic class's constructor body is INLINED at the
    // construction site (issue #585's ABI reason: the T-typed field stores
    // must use the CONCRETE layout), and the body itself contains a
    // `new K<T>(...)` of the very class being constructed.
    //
    // §22.7 / §22.8 do not forbid it: the constructed object is a DIFFERENT
    // object from the one under construction, so the body observes no
    // half-built receiver. The spec does not reject the program, so the
    // compiler must COMPILE it — a SIGSEGV is neither a compilation nor a
    // diagnostic, and it loses the program's exit status.
    //
    // THE FIX: a RE-ENTRANT request — one for a constructor whose body is
    // ALREADY being inlined — must not inline that body a second time. It
    // CALLS the compiled per-instantiation constructor (`instCtorFnFor`),
    // which runs the SAME body (the base chain, the class's own field
    // initializers and the body itself — §22.8 steps 1/2/3), so the nested
    // construction still constructs a fully-initialized instance and the
    // recursion becomes a CALL — the generated program's OWN runtime
    // recursion, which is a question about the program, not about the
    // compiler.
    //
    // The guard is reachable ONLY for a program that today CRASHES the
    // compiler (a generic class whose constructor body constructs its own
    // class), so no admitted program changes shape. A NON-generic class
    // never reaches the inline path (its constructor is CALLED, `ctorFns_`),
    // so it needs no guard — and the key is the constructor AND its active
    // type-argument signature, so two instantiations of one generic class
    // (different bodies, different layouts) are guarded separately.
    const bool guarded = cs->parent && !cs->parent->genericParams.empty();
    const std::string instSig =
        guarded ? ownFieldInitSubstSig(cs->parent) : std::string();
    const auto instKey = std::make_pair(cs, instSig);
    if (guarded) {
        if (ctorBodyInProgress_.count(instKey)) {
            // The re-entrant request — see the comment above.
            emitInstCtorCall(cs, instSig, obj);
            return;
        }
        ctorBodyInProgress_.insert(instKey);
    }
    // The guard is disarmed on every exit from this function (the body may
    // diverge — an unconditional `throw` — but it always returns here).
    struct InstCtorGuard {
        Emitter* self;
        std::pair<sema::ConstructorSymbol*, std::string> key;
        bool armed;
        ~InstCtorGuard() {
            if (armed) self->ctorBodyInProgress_.erase(key);
        }
    } instGuard{this, instKey, guarded};
    // fix #5018 (§28.9 / §14.1, v0.307): defensive reset. The narrow
    // release-safety window #5018 arms around an inlined SETTER body's own
    // statements (`inlinedSetterBareTFieldReleaseSafe_`) must not leak into a
    // constructor inlined FROM that setter body (e.g. `new B<string>(...)`
    // inside a setter) — a constructor body's bare-`T` field stores keep
    // #4965's leak-over-UAF default regardless of what called it. Cleared
    // for the ctor body's own duration and restored on return so an
    // enclosing setter's flag is unaffected once this ctor's inline
    // completes.
    bool savedInlinedSetterBareTFieldReleaseSafeForCtor =
        inlinedSetterBareTFieldReleaseSafe_;
    inlinedSetterBareTFieldReleaseSafe_ = false;
    struct RestoreOnReturn {
        Emitter* self; bool saved;
        ~RestoreOnReturn() {
            self->inlinedSetterBareTFieldReleaseSafe_ = saved;
        }
    } restoreBareTFlag{this, savedInlinedSetterBareTFieldReleaseSafeForCtor};
    currentThis_ = obj;
    // fix-forward #8127 (§8.5 / §18.5, v0.355): the constructor body is
    // inlined into the CALLER's function; record the constructor's owner as
    // `this`'s type for the body (popped when this function returns).
    ThisReceiverScope thisRecvScope(*this, cs ? cs->parent : nullptr);
    // fix #4056 / §9.4 / CG29 / §22.3 (v0.294): a record ctor body's `this` is
    // the receiver POINTER (CG29), but callees expecting the record STRUCT
    // need it loaded. `currentReceiverRecordType`'s methodFns_ lookup misses
    // ctor bodies, so install the ctor's parent record here too — same
    // fallback the standalone emitConstructorBody uses (see the
    // currentCtorParentRecord_ block at its entry).
    const sema::TypeSymbol* savedCtorParentRecord = currentCtorParentRecord_;
    currentCtorParentRecord_ = (cs->parent &&
        cs->parent->kind == ast::TypeDeclKind::Record)
        ? cs->parent : nullptr;
    // fix #2696 / §28.1 / §28.9: an INLINED constructor body is lowered into the
    // ENCLOSING function — this function never touches currentFn_ — so when the
    // enclosing body is the analyzed one, `currentFn_ == stringReleaseEligibleFn_`
    // still holds and the drop-on-overwrite release DOES fire for `s := s + "-x"`
    // on the constructor's own `string` parameter. Without a compensating retain
    // that releases the caller's borrow: the #2696 use-after-free, reached through
    // `new Box<int>($"v-{i}", i)` (the generic-class inline path). Its callers have
    // already bound the parameters into paramSlots_ (this function's documented
    // precondition), which is what the retain reads. Emitted before the chain call
    // and the body, so it dominates every assignment. When the enclosing body is
    // NOT the analyzed one, the helper's own co-gate makes this a no-op, exactly
    // as the release is a no-op there.
    //
    // fix #2817 / #429 / §4.6 / §28.9 / §28.3 (v0.240): the same argument applies
    // to the inlined body's `var` string LOCALS, and there it was NOT satisfied.
    // The three eligibility sets describe the ENCLOSING body's AST, so an inlined
    // constructor body's own LocalDecls are in none of them — yet
    // lowerStringLocalReassign's gate (`currentFn_ == stringReleaseEligibleFn_`)
    // is about the enclosing FUNCTION, so it fires. A BORROW-initialized local
    // (`var s := h.Name;`) therefore took NO bind-time retain and then had its
    // first assignment (`s := s + "-x";`) release the reference it merely
    // borrowed: a use-after-free from ordinary code, reproduced on the base of
    // this change through `new Box<int>(h, i)` inside an ordinary method. The
    // constructor-body pin added to emitConstructorBody above would have EXTENDED
    // that hole to a compiled constructor that chain-calls a generic base/sibling
    // (whose body is inlined into it) — measured: a 1324-byte bounded leak turning
    // into a heap-use-after-free — so closing it is a co-requisite of that pin,
    // not an unrelated fix.
    //
    // Run the analysis for the body actually being lowered and restore the
    // enclosing body's state afterwards (the same save/restore discipline #1483
    // uses for the unwind sets and #2807 added to buildSpecializedMethodFn). The
    // sets are keyed on `const ast::LocalDecl*`, unique per AST node, so the
    // inlined body's verdicts cannot collide with the enclosing body's; the
    // enclosing body only resumes registering after the restore, and the inlined
    // body never names an enclosing local (its AST sees only its own params,
    // locals and fields — the call site already evaluated the arguments).
    //
    // ONLY when the enclosing body is already the analyzed one. If it is not, the
    // drop-on-overwrite release does not fire in it at all, so there is nothing to
    // pair and pinning here would ARM a release with no matching bind-time retain
    // wherever armStringLocalRefcount is itself inert (an expression-bodied
    // lambda, say, whose disposeStack_ is empty) — a use-after-free this fix
    // would have introduced. Leaving that case exactly as it is keeps the bounded
    // leak, which is the safe direction.
    const bool analyzeInlinedCtorBody = (currentFn_ == stringReleaseEligibleFn_);
    std::unordered_set<const void*> savedInlineStringReleaseEligible;
    std::unordered_set<const void*> savedInlineStringBorrowRetainEligible;
    std::unordered_set<const void*> savedInlineStringBorrowAll;
    std::unordered_set<const void*> savedInlineStringLocalCandidates;
    std::unordered_set<const void*> savedInlineValueLikeChoiceStrRelease;
    if (analyzeInlinedCtorBody) {
        savedInlineStringReleaseEligible = stringReleaseEligible_;
        savedInlineStringBorrowRetainEligible = stringBorrowRetainEligible_;
        savedInlineStringBorrowAll = stringBorrowAll_;
        savedInlineStringLocalCandidates = stringLocalCandidates_;
        savedInlineValueLikeChoiceStrRelease = valueLikeChoiceStrReleaseEligible_;
        collectStringReleaseEligible(cd->body);
    }
    retainAssignedStringParams(cd->body, cs->params);

    // fix #6766 (§27.5 / §28.9, v0.359): the closure-local twin of the
    // string analysis above, for the INLINED constructor body (a record or
    // generic-class constructor is lowered into the CALLER's function, so the
    // caller's closure sets describe the caller's own body and name none of
    // this body's locals: MEASURED, `var f := lambda(): int => this.X;` in a
    // record constructor leaked its closure per construction, 8000 B / 300
    // allocations over 100, where the same body in a compiled class
    // constructor was clean after emitConstructorBody's pin). The sets are
    // keyed on `const ast::LocalDecl*`, unique per AST node, so the inlined
    // body's verdicts cannot collide with the enclosing body's; the
    // enclosing body's sets (and tokens) are saved here and restored on
    // return by CaptureReclaimSetScope, the same scope the iterator and
    // async emitters use for exactly this. ONLY when the enclosing body is
    // already the analyzed one for BOTH the closure and the capture-cell
    // families: otherwise the closure-local registration is inert in the
    // enclosing function (an expression-bodied lambda, say) and pinning here
    // would arm a scope-end release with no matching bind-time retain, so the
    // bounded leak is left exactly as it is (the safe direction).
    const bool analyzeInlinedCtorClosures =
        currentFn_ == closureReleaseEligibleFn_ &&
        currentFn_ == cellFreeEligibleFn_;
    std::optional<CaptureReclaimSetScope> inlineCtorClosureScope;
    std::unordered_set<const void*> savedInlineClosureLocalCapturedCell;
    std::unordered_set<const void*> savedInlineClosureLocalCapturedCellReassigned;
    if (analyzeInlinedCtorClosures) {
        inlineCtorClosureScope.emplace(*this);
        // collectCapturedCellClosureLocals clears these two (function entry
        // only, #4434), and CaptureReclaimSetScope does not hold them.
        savedInlineClosureLocalCapturedCell = closureLocalCapturedCell_;
        savedInlineClosureLocalCapturedCellReassigned =
            closureLocalCapturedCellReassigned_;
        boxCaptureLocals_.clear();
        singleCaptureLocals_.clear();
        assignedCaptureVars_.clear();
        returnedCaptureVars_.clear();
        definitelyEscapingLambdas_.clear();
        boxCaptureLocalsFn_ = currentFn_;
        collectCapturedCellClosureLocals(cd->body);
        collectClosureReleaseEligible(cd->body);
        collectBoxCaptureLocals(cd->body, analyzeInlinedCtorBody);
        collectDefinitelyEscapingLambdas(cd->body);
        // Must run AFTER collectClosureReleaseEligible (uses its result).
        collectCellFreeEligible(cd->body);
        // The closure twin of retainAssignedStringParams above, co-gated with
        // the release the analysis arms (#4174 follow-up).
        retainAssignedClosureParams(cd->body, cs->params);
    }

    // §22.9 step 1 (v0.181): run the leading chain (base/this) — recursively
    // inlining a generic base/sibling ctor — BEFORE installing this class's
    // own cleanup block below. An exception during the chain call itself
    // "leaves no derived state to clean up" (§22.9 bullet 1): the chained-
    // to/base ctor's own exception-safety logic (its own inlineCtorBody frame,
    // or its compiled ctor's own cleanup) has already disposed and freed
    // whatever IT constructed, so this class must not repeat that disposal.
    // (Previously the cleanup block below was installed as unwindTarget_
    // BEFORE this call, so a `this(...)`-chain-call throw ALSO ran this
    // class's cleanup over the same object a second time — confirmed via a
    // `this()`-chaining generic ctor whose target threw during its own field
    // initializer: double free, since the target's own cleanup had already
    // freed `obj` and this class's cleanup unconditionally freed it again.)
    bool isThis = false;
    std::size_t startIdx = 0;
    if (!cd->body.empty()) {
        if (const ast::CallExpr* chain = chainCallOf(*cd->body[0], isThis)) {
            emitChainCall(chain, isThis, cs);
            startIdx = 1;
        } else {
            emitImplicitBase(cs->parent, currentThis_);
        }
    } else {
        emitImplicitBase(cs->parent, currentThis_);
    }

    // Build the cleanup block now (after the chain call has completed),
    // capturing the enclosing unwind target, and install it as the propagate
    // target for the REST of construction — this class's own field
    // initializers (if any) and its body (§22.9 steps 2/3). `unwindTarget_` is
    // unchanged across the chain call above (any nested inlineCtorBody frame
    // saves/restores it), so capturing `enclosingUnwind` here is equivalent to
    // capturing it before the call.
    auto* savedInsert = builder_.GetInsertBlock();
    llvm::BasicBlock* enclosingUnwind = unwindBB();
    auto* cleanupBB =
        llvm::BasicBlock::Create(llvm_, "ctor.inline.cleanup", currentFn_);
    builder_.SetInsertPoint(cleanupBB);
    if (isThis) {
        // §22.8/§22.9 (v0.181): a `this(...)`-chaining constructor skips its
        // own field initializers (the chained-to ctor already ran them as its
        // step 2) — by the time ITS OWN body can throw, "the instance is at
        // that point fully initialized," so it is disposed through the normal
        // generated-Dispose() core (destructor body + owned fields + base
        // chain), not the narrower assigned-fields-only cleanup the `else`
        // branch below uses for an ordinary (base-anchored) ctor's field-init
        // or body throw. specializedDisposerCoreFor builds (cached) a core
        // disposer under the ACTIVE generic substitution: the shared,
        // unspecialized disposerCoreFns_[cs->parent] template has the wrong
        // field layout for a non-template-compatible T — the same reason
        // ctorFns_ isn't called directly here (see the #585 comment above) —
        // and mirrors emitBaseDisposeChain's own specialized-core use.
        builder_.CreateCall(specializedDisposerCoreFor(cs->parent), {obj});
    } else {
        emitOwnedFieldDisposals(cs->parent);
        emitBaseDisposeChain(cs->parent);
    }
    builder_.CreateCall(freeFn(), {obj});
    builder_.CreateBr(enclosingUnwind);
    if (savedInsert) builder_.SetInsertPoint(savedInsert);
    unwindTarget_ = cleanupBB;
    unwindScopeDepth_ = disposeStack_.size();

    // §22.8 step 2 (#929/#930): own field initializers after the base chain,
    // before the body (mirrors emitConstructorBody). The inline cleanup block
    // installed above routes a throwing field initializer to owned-field + base
    // disposal. Skipped for a `this(...)` delegation (the chained sibling ctor
    // already ran them, §22.8 step 1).
    if (!isThis)
        emitOwnFieldInit(cs->parent, obj, classStruct(cs->parent));
    // fix #8765 (§27.5 / §28.9, v0.359): the ctor's PARAMETERS are declared in
    // the CTOR BODY's own scope — the scope `lowerScopedBlock` opens below —
    // and are invisible outside it: the caller's frame never names them. So
    // the depth #3403's guard reads for a captured parameter (the scope the
    // parameter is visible in) is this scope's depth, not the caller's
    // function-body ROOT scope the guard hard-coded. Read it off the emitter's
    // own facts — `lowerScopedBlock` pushes exactly one scope — for the ctor
    // body's duration only, and restore it on return so a nested inlined
    // constructor body (one constructor body constructing another) reads its
    // own depth while it is lowered, and the caller's own body reads the
    // root scope again afterwards.
    //
    // Without this the capture cell of a constructor parameter captured by a
    // lambda in an INLINED constructor body was never reclaimed: one 4 B
    // cell per construction (MEASURED: 800 B in 200 allocations over 200
    // constructions). The same body in a COMPILED constructor — whose body
    // scope IS the function-body root scope — is clean, and so is the same
    // body capturing a LOCAL, which the #969 `declScopeDepth_` rule already
    // handles by the local's own recorded depth.
    bool bodyTerminated = false;
    // fix #8779 (§21.7 / §22.7, v0.361): the CONSTRUCTOR twin of the
    // accessor-end block. This body is lowered INTO the CALLER's function, so
    // it has no function of its own to return from, and §21.7 (v0.359)
    // ("Constructors and destructors use `return;` to exit early.") says a
    // `return;` inside it ends the CONSTRUCTOR. Before this, it ended the
    // ENCLOSING function — the CALLER — so the first construction returned
    // from the caller and everything it had left to do was skipped
    // (MEASURED: the issue's generic-class repro printed nothing and exited
    // 0, where the compiled-constructor twin printed `30100`).
    //
    // The end block is created ON DEMAND — by the early `return;` itself
    // (the `ReturnStmt` arm), so a body that never takes it leaves the IR
    // exactly as it was (an end block nothing branches to and that no
    // instruction terminates is not well-formed IR).
    //
    // The constructor's OWN scope (the one `lowerScopedBlock` opens) is the
    // scope the early return disposes; the caller's scopes are left alone
    // (the caller continues after the construction).
    llvm::BasicBlock* ctorEndBB = nullptr;
    {
        CapturedParamScopeDepth ctorParamScopeDepth(
            this, disposeStack_.size() + 1);
        llvm::Function* savedCtorFn = inlinedCtorFn_;
        llvm::BasicBlock* savedCtorEnd = inlinedCtorEnd_;
        const std::size_t savedCtorEndDepth = inlinedCtorEndScopeDepth_;
        inlinedCtorFn_ = currentFn_;
        inlinedCtorEnd_ = nullptr;
        inlinedCtorEndScopeDepth_ = disposeStack_.size();
        bodyTerminated = lowerScopedBlock(cd->body, startIdx);
        // The end block exists only if the body took the early `return;`.
        ctorEndBB = inlinedCtorEnd_;
        inlinedCtorFn_ = savedCtorFn;
        inlinedCtorEnd_ = savedCtorEnd;
        inlinedCtorEndScopeDepth_ = savedCtorEndDepth;
        if (ctorEndBB) {
            // The body took the early `return;`. Its last block either
            // already branches to the end block (the `return;` was the body's
            // last statement) or is OPEN (the `return;` was in a branch of
            // the body and the body ran on) — then it needs the branch.
            //
            // (`terminatorOrNull`, not `getTerminator()`: on LLVM 23 the
            // latter hands back the last instruction of an OPEN block — a
            // `load` — and `getNumSuccessors()` on it aborts the process.)
            llvm::BasicBlock* bodyEndBB = builder_.GetInsertBlock();
            if (!blockEndsWithBrTo(bodyEndBB, ctorEndBB) &&
                !terminatorOrNull(bodyEndBB))
                builder_.CreateBr(ctorEndBB);
        }
    }
    // fix #1239 / §14/§31: if the inlined constructor body diverged — e.g.
    // because it ends with an unconditional `throw` — the current basic block
    // already has a terminator (the `br` to ctor.inline.cleanup).  The
    // non-generic standalone path (emitConstructorBody) handles divergence by
    // omitting the trailing RetVoid; but here the body is inlined INTO the
    // caller's function, so after we return the caller continues emitting
    // instructions into whatever block the builder points at.  If that block
    // already has a terminator, those instructions land AFTER the terminator
    // and produce "Terminator found in the middle of a basic block" (IR_FAIL).
    // Fix: when the body terminated the current block, move the builder to a
    // fresh dead block so the caller's continuation code stays IR-valid
    // (unreachable but well-formed — LLVM's DCE will prune it).
    //
    // fix #8779 (§21.7 / §22.7, v0.361): an early `return;` also terminated
    // the block, but it branched to the CONSTRUCTOR'S END BLOCK — the
    // constructor ended, and the caller continues there. So that case is NOT
    // a divergence: the builder moves to `ctorEndBB` instead of to the dead
    // block, and the caller's continuation stays reachable.
    if (ctorEndBB) {
        builder_.SetInsertPoint(ctorEndBB);
    } else if (bodyTerminated) {
        auto* deadBB = llvm::BasicBlock::Create(
            llvm_, "ctor.inline.unreachable", currentFn_);
        builder_.SetInsertPoint(deadBB);
    }
    // fix #2817: restore the ENCLOSING body's string-refcount state (see the save
    // at the top). stringReleaseEligibleFn_ is untouched — an inlined body shares
    // the enclosing llvm::Function, so only the three sets (plus #2115's) move.
    if (analyzeInlinedCtorClosures) {
        closureLocalCapturedCell_ =
            std::move(savedInlineClosureLocalCapturedCell);
        closureLocalCapturedCellReassigned_ =
            std::move(savedInlineClosureLocalCapturedCellReassigned);
        inlineCtorClosureScope.reset();
    }
    if (analyzeInlinedCtorBody) {
        stringReleaseEligible_ = std::move(savedInlineStringReleaseEligible);
        stringBorrowRetainEligible_ =
            std::move(savedInlineStringBorrowRetainEligible);
        stringBorrowAll_ = std::move(savedInlineStringBorrowAll);
        stringLocalCandidates_ = std::move(savedInlineStringLocalCandidates);
        valueLikeChoiceStrReleaseEligible_ =
            std::move(savedInlineValueLikeChoiceStrRelease);
    }
    // fix #4056: restore the enclosing body's ctor-parent slot so a sibling
    // inlined body (or the standalone ctor) sees the right one.
    currentCtorParentRecord_ = savedCtorParentRecord;
}


// fix #2452 (§22.8 step 1-2 / §2.5 / §2.8.2-§2.8.3, v0.235): see the header
// comment (LlvmBackend_impl.hpp) for the full rationale. `base` is an
// IMPORTED class reached as a construction target (an implicit `base()`, or
// an explicit `base(...)`/`this(...)` chain with no matching
// ConstructorSymbol — i.e. `base` has no explicit constructor at all) whose
// own field initializers must still run. Returns false (no-op) when `base`
// is not imported, has an explicit constructor (the existing ctor-call paths
// already handle that correctly), or is generic (out of scope — matches
// #662's own generic-import boundary; a generic import has no stable
// per-instantiation `bz$<Type>$init` symbol to link against).
bool Emitter::emitImportedBaseFieldInit(const sema::TypeSymbol* base,
                                        llvm::Value* obj,
                                        const sema::TypeSymbol* derived) {
    if (!ctx_.isImported(base) || hasAnyConstructor(base))
        return false;
    if (!base->genericParams.empty()) {
        // fix #2524 (§14.1 / §22.8 / §2.8.2-§2.8.3, v0.236): an imported
        // generic has no stable exported `$init` symbol; its construction is
        // monomorphized in the importer.  Its reconstructed storage members
        // already carry the wire initializer text used by emitOwnFieldInit,
        // while emitInstanceInit builds the per-instantiation vtable.  Run
        // those two steps locally instead of falling through to a nonexistent
        // `bz$<Base>$init` reference.
        //
        // fix #2860 (§2.8.2 clause 2 / §14.1 / §22.8 step 2, v0.240): run that
        // monomorphized sequence under the BASE INSTANTIATION's substitution.
        // #2524 inherited whatever substitution happened to be active at the
        // call, which is the base's own only when the derived class is itself
        // generic AND spells the base's parameter names (`D<T>: B<T>` — the
        // shape #2524's test pins). For a NON-generic derived class
        // (`class D: B<string>`) the active substitution is EMPTY, so
        // `classStruct(base)` below was the T→i32 PLACEHOLDER layout while the
        // object `obj` was allocated with the instantiation's layout (#2840):
        // every initializer store landed at the template's offset and the read
        // — correct since #2840 — saw the §7.9 default. `computeAncestorGenericSubst`
        // seeds from `recvTy->genericArgs` against the receiver's own parameter
        // names, so a non-generic derived class is the 0 == 0 case and its base
        // chain (including intermediate non-generic links) resolves; it returns
        // false and leaves the substitution untouched whenever the chain cannot
        // be resolved, so this cannot install a WRONG one — the generic-derived
        // case above keeps exactly today's behaviour.
        auto savedGenericSubst = subst_.llvmTypes();
        auto savedGenericSema  = subst_.semaTypes();
        if (derived && derived != base) {
            sema::TypeRef synth;
            synth.kind = sema::TypeRef::Kind::Named;
            synth.declaration = const_cast<sema::TypeSymbol*>(derived);
            std::unordered_map<std::string_view, llvm::Type*> ancSubst;
            std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
            if (computeAncestorGenericSubst(&synth, base, ancSubst, ancSema)) {
                subst_.unscopedWrite().llvmTypes = std::move(ancSubst);
                subst_.unscopedWrite().semaTypes = std::move(ancSema);
            }
        }
        llvm::StructType* bst = classStruct(base);
        llvm::Value* vtSlot = builder_.CreateStructGEP(bst, obj, 0, "b.vt.slot");
        llvm::Value* savedVt = builder_.CreateLoad(ptrTy(), vtSlot, "b.vt.save");
        // The base's table is in the object only until `savedVt` is put back.
        emitInstanceInit(base, obj, bst, /*objectIsOfThisClass=*/false);
        // fix #2908: `derived` is the most-derived class this construction
        // reached `base` from; carry it further up the chain as the root rather
        // than letting the recursion narrow to `base`.
        emitImplicitBase(base, obj, derived ? derived : base);
        emitOwnFieldInit(base, obj, bst);
        builder_.CreateStore(savedVt, vtSlot);
        subst_.unscopedWrite().llvmTypes = std::move(savedGenericSubst);
        subst_.unscopedWrite().semaTypes = std::move(savedGenericSema);
        return true;
    }
    // Route through `bz$<Base>$init` — the SAME entry point a *direct*
    // `new ImportedBase()` already uses correctly (confirming the exported
    // body itself is right; only the locally-derived-construction paths
    // failed to reach it). `emitInstanceInitFunction` (emitted while
    // compiling `base`'s OWN module) runs exactly §22.8 steps 1+2 for
    // `base`: its own implicit base chain, then its own field initializers —
    // via the real AST, because in THAT module `base` is local. No new
    // metadata field or export is needed: `bz$<Type>$init` is already
    // unconditionally emitted for every public non-generic class
    // (the `initFns_` emission loop above), exactly mirroring the existing
    // declareImportedInit/declareImportedCtor naming-convention pattern
    // (LlvmBackend_Exprs2.cpp's `lowerNew`) — this is a new CALL SITE for an
    // existing, always-present symbol, not a new ABI surface.
    //
    // `bz$<Base>$init` ALSO installs `base`'s OWN vtable at obj[0] as its
    // first step (`emitInstanceInit`) — correct for a *direct*
    // `new ImportedBase()`, where `base` IS the most-derived type, but wrong
    // here: `obj` belongs to a more-derived class whose own (possibly
    // overriding) vtable was already installed by the `new`-site's own
    // `emitInstanceInit` call before this ever runs. Save/restore the slot
    // around the call so `base`'s vtable store is undone immediately — a
    // plain no-op restore when `base` carries no vtable at all
    // (`specializedVtableFor` returns null and the slot is never touched).
    llvm::StructType* bst = classStruct(base);
    llvm::Value* vtSlot = builder_.CreateStructGEP(bst, obj, 0, "b.vt.slot");
    llvm::Value* savedVt = builder_.CreateLoad(ptrTy(), vtSlot, "b.vt.save");
    llvm::Function* baseInitFn = declareImportedInit(base);
    builder_.CreateCall(baseInitFn, {obj});
    builder_.CreateStore(savedVt, vtSlot);
    return true;
}


// fix #6741: defined in LlvmBackend_Exprs2.cpp (`ctorChainsViaThis`, §22.8: a
// `this(...)`-chaining constructor skips steps 0 and 2).
bool ctorChainsViaThisExported(const sema::ConstructorSymbol* cs);

void Emitter::emitImplicitBase(const sema::TypeSymbol* cls, llvm::Value* obj,
                               const sema::TypeSymbol* root) {
                                   LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    // Without a `new` around it, the call belongs to the declaration.
    llvm::SaveAndRestore site(
        fullExprLoc_, fullExprLoc_.line != 0 ? fullExprLoc_ : cls->declLoc);
    const sema::TypeSymbol* b = symbol_queries::baseClassOf(cls);
    if (!b) {
        // fix #6704 (§22.10 / §22.8 step 1, v0.339): a built-in exception base
        // has no TypeSymbol; the inheritance clause's base call still owes its
        // message / paramName / cause arguments (the explicit `base(...)` chain
        // already stores them through the same helper).
        if (obj && hasBuiltinExceptionBase(cls)) {
            if (const std::vector<ast::CallArgument>* clsBaseArgs =
                    sema::primaryBaseCtorArgsOf(cls)) {
                if (!clsBaseArgs->empty() && (*clsBaseArgs)[0].value)
                    // fix #7233 (§22.5 / §22.10, v0.377): the clause's §22.5
                    // BINDING, published by sema through the clause channel
                    // (`SemaContext::inheritanceClauseBinding` — the same
                    // channel the USER-base clause site uses). Before this
                    // fix the clause site read its slots POSITIONALLY, so
                    // `class MyEx(m, c): Exception(cause := c, message := m)`
                    // stored the CAUSE in the message slot and the program
                    // died with a SIGSEGV; §22.5 binds the argument to the
                    // parameter it NAMES, wherever it sits in the list.
                    emitBuiltinExceptionBaseArgs(
                        *clsBaseArgs, obj,
                        ctx_.inheritanceClauseBinding(clsBaseArgs));
            }
        }
        return;
    }
    // fix #5878 (§22.7, v0.334): "A static constructor runs once before the
    // type's first use." Constructing `b` as a base SUBOBJECT is a first use
    // of `b`, so `b`'s static constructor must run here — before its field
    // initializers, which may read `b`'s own statics.
    //
    // Pre-fix this ran only via `emitInstanceInit`, which is reached on a
    // DIRECT `new B()`. A base reached through the inheritance clause never
    // goes through it: `emitImplicitBase` is the only construction path for a
    // primary-base subobject, and it emitted no static-init guard at all. So
    // `class D(a, b): B` printed nothing from `B`'s static constructor and left
    // `B`'s static fields at their §7.9 defaults, with no diagnostic — a
    // silent MISSING SIDE EFFECT, measured: `B` with
    // `static constructor() Console.WriteLine("base-static-ran")` printed only
    // the derived field's value.
    //
    // It must be emitted HERE and not at the base's own field-init: this is the
    // one site every base-subobject construction converges on, in-module and
    // imported alike (`emitInitEntryBody`'s steps 1+2 and the in-module `new`
    // path both call `emitImplicitBase`), and it precedes every read of `b`'s
    // statics below. `emitEnsureStaticInit` is idempotent (§22.13's
    // once-per-type state machine), so the direct-`new` path's own call is
    // unaffected by this one.
    //
    // GATED on a NON-GENERIC base, and that gate is load-bearing rather than
    // cautious. §3.6 rule 2: a generic's statics are PER-INSTANTIATION, so the
    // type to initialize is `B<string>`, not the `B<T>` template — and this
    // function is handed `mostDerived` (`root`) exactly to resolve which
    // instantiation an ancestor denotes (`computeAncestorGenericSubst` walks
    // `ty->declaration`'s base chain positionally). Calling it here without
    // that substitution targets `B<T>`'s erased template cell, and
    // `emitEnsureStaticInit` then RUNS `B<T>`'s static initializer against it:
    // MEASURED REGRESSION, `virtual_method_per_inst_static_vtable_4966.
    // probe_q5_d_generic_derived` (green pre-fix, red with an ungated call) —
    // `class B<T> { static _c } / class D<T>: B<T>`, constructing `D<string>`
    // reset `B<string>._c` from 20 back to 0, so the next `new B<string>()`
    // printed `10` where `30` was expected. `D<T>`'s OWN `emitInstanceInit` call
    // already covers the per-instantiation case for a DIRECT `new D<string>()`;
    // the subobject gap this fixes is the non-generic one, where the base has
    // exactly one cell and no substitution to get wrong. Narrowing the gate to
    // `b->genericParams.empty()` is the same condition `emitInitEntryBody` and
    // the `$initprimary` arm already use to decide an exported init is safe to
    // emit.
    //
    // `hasAnyStaticMember` is the second half of the same guard and is NOT
    // optional: on an IMPORTED base `emitEnsureStaticInit` unconditionally
    // references the exported `bz$<T>$ensureinit`, which the exporter emits only
    // for a type with static state or any static member. Calling it for a base
    // that has neither emits a reference to an undefined symbol — an
    // UNRESOLVED EXTERNAL that surfaces as a LINK error with no compile
    // diagnostic. MEASURED: `class Local: M.Base` over an imported base with
    // only a non-static property stopped linking
    // (`undefined reference to bz$M.Base$ensureinit`, the
    // `sema_base_abstract_xmod_3238` T3 row, green before / red after). A base
    // with no static member is never init-triggered, so skipping it is also the
    // correct behaviour, not merely the linkable one.
    if (b->genericParams.empty() && hasAnyStaticMember(b)) emitEnsureStaticInit(b);
    // fix #2908 (§14.1 / §12 / §22.8 step 1-2, v0.240): the class this
    // construction sequence started at — see the declaration comment. At an
    // entry point (`root == nullptr`) this is `cls`, so nothing changes there;
    // it is the RECURSION below that stops narrowing the receiver level by
    // level. Every helper this hands it to uses it for one purpose only: as the
    // synthesized receiver of `computeAncestorGenericSubst`, whose walk is
    // positional from the receiver's base clauses and therefore both correct and
    // strictly more resolvable from the most-derived end.
    const sema::TypeSymbol* mostDerived = root ? root : cls;
    // §11.1 / §22.8 (#929): a primary-ctor class `cls(...): b(baseArgs)` chains to
    // b's constructor. If b has an EXPLICIT constructor of matching arity, call it
    // with the evaluated inheritance-clause arguments (running its body), so a
    // primary-ctor derived class actually invokes a PARAMETERIZED base ctor
    // (previously only base positional FIELDS were pre-populated and only an
    // arity-0 base ctor was ever called, so `Derived(v): Base(v)` with an explicit
    // `Base.constructor(x)` left the base unconstructed). The args reference cls's
    // primary-ctor params, which are stored as positional backing fields at the
    // `new` site (read here via implicitFieldAddr against currentThis_ == obj). A
    // primary / no-explicit-ctor base has no ConstructorSymbol, so ctorByArity
    // returns null and control falls through to prePopulateBasePositionalFields +
    // the no-ctor field-init below — keeping the two mechanisms mutually exclusive.
    // §22.8 step 1 / §22.10 / §11.1 (#3911/#3916): read the inheritance-
    // clause argument EXPRESSIONS via `primaryBaseCtorArgsOf`, NOT a raw
    // `dynamic_cast<ast::TypeDecl*>(cls->decl)` — the latter is null for
    // every imported class (the #2374-class gap, deliberately load-bearing
    // elsewhere — see CLAUDE.md §6 / Symbol.hpp), and that nullity is
    // exactly the gap that dropped a generic imported MIDDLE ancestor's
    // OWN base clause arguments (measured: `bp=0` instead of `bp=7` on
    // `class Derived(a): Mid<int>(a)` over an imported `Mid<T>(mp): Base(mp)`
    // because this arm saw no `primaryBaseCtorArgs` to evaluate for `mid`).
    // The accessor returns the local vector when `cls` has a real decl, the
    // imported-replay vector when it does not, and null when neither
    // applies — a `if (auto* args = ...)` guard mirrors the ctor/dtor/
    // method-body accessor's call pattern.
    if (const std::vector<ast::CallArgument>* clsBaseArgs =
            sema::primaryBaseCtorArgsOf(cls)) {
        if (!clsBaseArgs->empty()) {
            std::size_t n = clsBaseArgs->size();
            // fix #3731 (§22.8 step 1 / §22.10, v0.286): resolve the base
            // call with `ctorForArgs` — the SAME resolver `new` uses to pick
            // between a class's explicit constructors and its §22.10 PRIMARY
            // constructor (`ctorForArgs` returning null is how a direct-`new`
            // site already recognizes "route to the primary", #3625/#3713) —
            // not the raw arity match `ctorByArity` performed. `ctorByArity`
            // only sees `ConstructorSymbol`s, so a base declaring BOTH a
            // primary constructor of arity `n` AND an explicit constructor of
            // a DIFFERENT arity used to find no arity-`n` match here and fall
            // straight through to the arity-0 fallback below, which then
            // matched the explicit constructor and called it with NO
            // arguments at all — silently dropping the base-clause value the
            // primary was supposed to receive (measured: `bp=0` instead of
            // `bp=7`). `ctorForArgs` also resolves an overload set by
            // argument type when more than one explicit constructor shares
            // arity `n`, which `ctorByArity` never attempted.
            // fix #3742 (§22.8 step 1 / §22.10, v0.286): the resolution this
            // arm used to spell inline is now `baseClauseExplicitCtor`
            // (LlvmBackend_Exprs2.cpp) — byte-for-byte the same three steps
            // (`ctorForArgs`, the on-demand imported declaration, the
            // `arg_size() == n + 1` guard), stated once so that
            // `prePopulateBasePositionalFields` can ask the SAME question and
            // decline to evaluate these arguments a second time. `.cs` selects
            // this arm exactly as the old `if (ctorForArgs(...))` did (so a
            // resolved-but-not-callable constructor still falls through to the
            // arity-0 fallback below and NOT into the route-to-primary `else
            // if`); `.fn` is the callable.
            BaseClauseExplicitCtor bce =
                baseClauseExplicitCtor(b, *clsBaseArgs);
            if (sema::ConstructorSymbol* bt = bce.cs) {
                if (bce.fn) {
                    std::vector<llvm::Value*> args;
                    args.push_back(obj);
                    bool ok = true;
                    // fix #4520 (§22.5 / §22.8 step 1 / §22.10, v0.306):
                    // install the §22.5 binding sema published for THIS
                    // clause against THIS constructor's formal list, before
                    // anything below pairs an argument with a parameter.
                    //
                    // This loop paired `clsBaseArgs[i]` with formal `i` and
                    // never read `arg.name`, so a named clause binding an
                    // explicit base constructor lost its names entirely:
                    // measured on 6c05b4cf, `class D(v: int) : B(b := "e",
                    // a := v)` over `constructor(a: int, b: string)` compiled
                    // clean and printed `0` and a blank line where `4` / `e`
                    // is correct. It is the third and last site of the family
                    // #4484 (the `base(...)` chain) and #4491 (the clause
                    // bound to the base's PRIMARY list) fixed, and, like
                    // those, the binding is computed by the ONE binder body —
                    // here over `FormalsView::of(*ctor)`, this call's own
                    // formal list — and merely READ here.
                    //
                    // The channel is its own (`inheritanceClauseCtorBinding`,
                    // keyed on the clause's argument vector, which is exactly
                    // the `clsBaseArgs` pointer `sema::primaryBaseCtorArgsOf`
                    // just returned): the sibling table describes the base's
                    // PRIMARY parameter list, and this call binds a different
                    // one. An IMPORTED derived class's replayed vector is a
                    // different address and finds no entry, so the
                    // local/imported split stays pointer identity with no
                    // #3152 seam read added.
                    //
                    // THE CONSTRUCTOR IDENTITY IS CHECKED, not assumed: sema
                    // resolves the callee by arity, `baseClauseExplicitCtor`
                    // by `ctorForArgs` (which also discriminates an overload
                    // set by argument type). Where they could ever disagree
                    // the binding is ignored and this loop keeps today's
                    // positional pairing — a lost fix, never a wrong-slot
                    // store. The size tests are the same discipline: only a
                    // TOTAL binding over exactly these arguments re-keys the
                    // loop, which is also the only shape
                    // `baseClauseExplicitCtor` declares callable for a named
                    // clause (it requires `nFormals == args.size()` there).
                    //
                    // fix #4550 (§22.5 / §22.8 step 1 / §22.10, v0.306): the
                    // `paramToArg.size() == clsBaseArgs->size()` conjunct is
                    // GONE. It said "only a binding that supplies every formal
                    // re-keys this loop", which was #4520's own way of saying
                    // "only the shape `baseClauseExplicitCtor` declares
                    // callable for a named clause" — and that predicate now
                    // also admits a named SHORT clause whose omitted slots
                    // §22.5 fills from their defaults. Keeping the conjunct
                    // would have left exactly that shape reading its arguments
                    // by SOURCE POSITION, which is the mispairing #4520
                    // removed. What still holds is constructor identity and a
                    // binding that describes THIS formal list.
                    const std::vector<int>* ctorParamToArg = nullptr;
                    if (const sema::SemaContext::InheritanceClauseCtorBinding*
                            pub = ctx_.inheritanceClauseCtorBinding(
                                clsBaseArgs)) {
                        if (pub->ctor == bce.cs &&
                            pub->paramToArg.size() ==
                                sema::formalParamCount(*bce.cs))
                            ctorParamToArg = &pub->paramToArg;
                    }
                    // The FORMAL a given SOURCE argument binds to, and its
                    // inverse. Both degenerate to the identity when nothing
                    // was published, which is exactly the textual-order
                    // pairing this arm has always used and is the same answer
                    // for an all-positional clause.
                    auto formalForArg = [&](std::size_t ai) -> std::size_t {
                        if (!ctorParamToArg) return ai;
                        for (std::size_t pi = 0; pi < ctorParamToArg->size();
                             ++pi)
                            if ((*ctorParamToArg)[pi] == static_cast<int>(ai))
                                return pi;
                        return ai;  // unreachable for a total binding
                    };
                    // fix #4550: an UNBOUND formal (one §22.5 leaves to its
                    // default) has no source argument at all, and answering
                    // `pi` for it — as this did — names whatever argument
                    // happens to sit at that index. Answer an out-of-range
                    // index instead; the one caller skips it.
                    auto argForFormal = [&](std::size_t pi) -> std::size_t {
                        if (!ctorParamToArg || pi >= ctorParamToArg->size())
                            return pi;
                        const int ai = (*ctorParamToArg)[pi];
                        return ai >= 0 ? static_cast<std::size_t>(ai)
                                       : clsBaseArgs->size();
                    };
                    // §22.5 "Evaluation order": the supplied arguments are
                    // evaluated in call-site TEXTUAL order, "for positional
                    // and named arguments alike; naming an argument changes
                    // which parameter it binds to, never when it runs". So
                    // this loop stays SOURCE-indexed and only the slot each
                    // value lands in is re-keyed — the same split #4484 and
                    // #4491 made on their own arms.
                    //
                    // fix #4550: sized by the constructor's FORMAL count, not
                    // by the clause's argument count. A named short clause
                    // supplies fewer values than there are slots, and the
                    // omitted ones are filled below from their §22.5 defaults
                    // — per SLOT, because with names the omitted slots need
                    // not be a trailing run.
                    std::vector<llvm::Value*> byFormal(
                        sema::formalParamCount(*bce.cs), nullptr);
                    // fix #11458, #11436 (§12.8, §29.11, §14.1, v0.377): as
                    // at a `base(...)` call. Without an enclosing scope the
                    // wrappers are released after the call.
                    std::vector<Disposal> clauseWraps;
                    std::vector<llvm::AllocaInst*> ownedClauseWraps;
                    std::unordered_map<std::string_view, llvm::Type*> unusedTys;
                    std::unordered_map<std::string_view, const sema::TypeRef*>
                        clauseSubst;
                    if (!b->genericParams.empty()) {
                        sema::TypeRef derived;
                        derived.kind = sema::TypeRef::Kind::Named;
                        derived.declaration =
                            const_cast<sema::TypeSymbol*>(cls);
                        if (!computeAncestorGenericSubst(&derived, b, unusedTys,
                                                         clauseSubst))
                            clauseSubst.clear();
                    }
                    for (std::size_t i = 0; i < clsBaseArgs->size(); ++i) {
                        const auto& a = (*clsBaseArgs)[i];
                        if (!a.value) { ok = false; break; }
                        llvm::Value* v = lowerExpr(*a.value);
                        const std::size_t fi = formalForArg(i);
                        // fix #3433 (§4.7 / §22.8 / §11.1, v0.283): the
                        // inheritance-clause face of the same gap — see the
                        // `base(...)` site in emitChainCall above. §11.1's
                        // `class D(): B(args)` chains to B's constructor
                        // through this loop, which owed the unit placeholder
                        // byte for a `()`-typed formal just as the explicit
                        // chain call does.
                        // fix #4520: the formal whose TYPE the §4.7 rescue
                        // must read is the one §22.5 BINDS this argument to,
                        // not the one at its source position.
                        if (!v)
                            v = unitValueForCtorParam(v, bt, fi, a.value.get());
                        if (!v) {
                            // #1386: ICE — lowerExpr returned null for a
                            // positional-base-ctor argument.
                            ctx_.diagnostics().report(
                                Severity::Error, a.value->span.begin,
                                "internal: lowerExpr returned null for "
                                "positional base-constructor argument — #1386");
                            ok = false;
                            break;
                        }
                        // Coerce a numeric arg to the base ctor's param type
                        // (a no-op for pointer/struct args, per §5.1).
                        v = coerceNumericToType(
                            v, bce.fn->getFunctionType()->getParamType(fi + 1),
                            /*srcUnsigned=*/false);
                        bool minted = false;
                        if (fi < byFormal.size())
                            byFormal[fi] = wrapChainEnumerableArg(
                                v, *bce.cs, fi, clauseSubst, a.value.get(),
                                ownedClauseWraps, minted,
                                disposeStack_.empty() ? clauseWraps
                                                      : disposeStack_.back());
                    }
                    // fix #3777 (§22.5 / §22.8 step 1 / §22.10, v0.286): the
                    // §22.10 inheritance-clause face of the chain-call fill.
                    // `baseClauseExplicitCtor` resolves a base constructor
                    // whose parameters the clause OMITS (`class D(v: int) :
                    // P(v)` over `P.constructor(n: int, s: string := "d")`),
                    // so this loop owes those slots their §22.5 defaults —
                    // through the SAME fill the `this(...)` / `base(...)`
                    // chain uses, which is itself `buildOrderedArgs`'s own fill
                    // body. Before this the clause resolved no callable
                    // constructor at all and the base subobject was never
                    // constructed: a `string`-typed omitted slot stayed a null
                    // pointer and the first read SEGV'd.
                    //
                    // fix #4550 (§22.5 / §22.8 step 1 / §22.10, v0.306): the
                    // fill is PER SLOT (`fillOmittedCtorSlots`) and runs
                    // BEFORE the values are appended, rather than
                    // `fillOmittedCtorArgs` appending a trailing run after
                    // them. With names the omitted slots need not be a
                    // trailing run at all — `: B(k := 3)` against
                    // `constructor(a: int := 1, k: int := 7)` leaves a HOLE at
                    // slot 0 — and an append-to-the-end fill puts the default
                    // in the wrong parameter. The two spellings agree exactly
                    // where they overlap: for an all-positional clause every
                    // supplied value already sits at its own index and the
                    // holes are the tail.
                    //
                    // §22.5 "Evaluation order" is preserved by the split: the
                    // SUPPLIED arguments were lowered above in call-site
                    // textual order, and the omitted DEFAULTS are materialized
                    // here, afterwards, in declaration order.
                    const std::size_t nBaseFormals = bce.cs->params.size();
                    if (ok && !fillOmittedCtorSlots(
                                  *bce.cs, bce.fn->getFunctionType(),
                                  /*coerceNumericDefaults=*/true, byFormal))
                        ok = false;
                    // Every slot must now hold a value; the check is here so
                    // that a partial binding can never push a null into `args`
                    // (which LLVM would take as a malformed call) — it falls
                    // through to the same "not callable" disposition an
                    // abandoned argument already had.
                    if (ok)
                        for (llvm::Value* v : byFormal)
                            if (!v) { ok = false; break; }
                    if (ok)
                        for (llvm::Value* v : byFormal) args.push_back(v);
                    if (ok && args.size() == nBaseFormals + 1) {
                        // fix #4077 (§22.10 "Constructor chaining" / §28.14 /
                        // §28.9, v0.295): the §22.10 INHERITANCE-CLAUSE twin
                        // of the emitChainCall fix above. The base-ctor
                        // call here is the §22.10 inheritance-clause face
                        // of the same gap: a lambda LITERAL in the clause
                        // is a +1 closure producer whose closure cell + env
                        // + capture cells leak per construction. The
                        // §22.10 explicit `base(...)` arm (emitChainCall)
                        // and the generic-method-call site (lowerCall,
                        // #1073) already enforce the §28.14 release; this
                        // site was the third twin. The base ctor body for
                        // an inheritance-clause class has no separate
                        // `bz$M.Derived$ctor` function to release in (the
                        // chain is inlined INTO the caller, exactly as the
                        // IR shows for `class D(x): Base(lambda() =>
                        // new Res(x)) end D` — `Main` builds the closure
                        // cell, env, and capture cells itself, then calls
                        // `bz$M.Base$ctor` directly with no follow-up
                        // release). The fix: collect the closure-arg
                        // release set BEFORE the call (same triple as
                        // emitChainCall — function-typed formal, +1
                        // closure producer source arg, bound value),
                        // install the unwind edge, then release on
                        // normal return + drain the captured cells via
                        // `consumeLastLambdaCapturedCells()` (the
                        // `lastLambdaCapturedCells_` was populated by
                        // `lowerLambda` IF `currentFn_ ==
                        // cellFreeEligibleFn_` — for an inlined base
                        // ctor that's typically true; if not, the empty-
                        // stack fallback below handles the chain-only
                        // ctor shape).
                        std::vector<llvm::Value*> baseClauseClosureArgs;
                        if (!diverged_) {
                            for (std::size_t pi = 0;
                                 pi < bce.cs->params.size(); ++pi) {
                                auto* ps = dynamic_cast<
                                    sema::ParameterSymbol*>(
                                        bce.cs->params[pi]);
                                if (!ps || !ps->modifier.empty()) continue;
                                sema::TypeRef* pt = paramTypeOf(ps);
                                if (!pt ||
                                    pt->kind != sema::TypeRef::Kind::Function)
                                    continue;
                                // fix #4520: the clause argument supplying
                                // formal `pi` is the one §22.5 BINDS there,
                                // not the one at source position `pi`
                                // (`argForFormal` is the identity when no
                                // binding was published).
                                // fix #4550: `continue`, not `break` — an
                                // out-of-range answer now means "§22.5 leaves
                                // this slot to its default", which says
                                // nothing about the slots after it. (A
                                // materialized default is not a clause
                                // expression, so it is not a +1 closure
                                // producer this loop owes a release for.)
                                const std::size_t sa = argForFormal(pi);
                                if (sa >= clsBaseArgs->size()) continue;
                                const auto& a = (*clsBaseArgs)[sa];
                                if (!a.value) continue;
                                if (!isPlusOneClosureProducer(a.value.get()))
                                    continue;
                                const std::size_t argSlot = pi + 1;
                                if (argSlot >= args.size() || !args[argSlot])
                                    continue;
                                baseClauseClosureArgs.push_back(args[argSlot]);
                            }
                        }
                        llvm::BasicBlock* savedBCUnwind = unwindTarget_;
                        if (!baseClauseClosureArgs.empty() && !protoUniformFn())
                            unwindTarget_ = closureArgUnwindCleanup(
                                baseClauseClosureArgs);
                        // fix #6741 (§22.10 / §22.8 step 0-1, v0.340): the
                        // inheritance-clause twin of #4584's `!isThis` half
                        // in `emitChainCall`. `bce.cs`'s OWN leading
                        // `base(...)` may bind the PRIMARY list of ITS base
                        // (`class C : A` with `constructor(x) base(x + "!")`
                        // over `class A(m)`); nothing writes those slots
                        // unless `prePopulateBasePositionalFields` reaches
                        // them, and the entry walk stops at the first base
                        // without a primary list of its own (`b`), so for
                        // `class D(m) : C(m)` it never examined `A`.
                        // `!b->hasPositionalFields` is the #4584 question: if
                        // `b` HAS a list, the entry walk reached it and
                        // already lowered these expressions (one evaluation,
                        // §22.5). A `this(...)`-chaining `bce.cs` is covered
                        // by emitChainCall's hop. Values, not by-ref addresses.
                        if (!b->hasPositionalFields &&
                            !ctorChainsViaThisExported(bce.cs)) {
                            std::vector<llvm::Value*> bcArgVals(
                                args.begin() + 1, args.end());
                            prePopulateBasePositionalFields(
                                b, obj, bcArgVals, bce.cs,
                                /*ctorArgsByRefAbi=*/false);
                        }
                        dischargeOwnedArgWraps(ownedClauseWraps);
                        builder_.CreateCall(bce.fn, args);
                        unwindTarget_ = savedBCUnwind;
                        if (!diverged_ && !clauseWraps.empty())
                            emitDisposals(clauseWraps, /*isUnwind=*/false);
                        if (!diverged_) {
                            for (llvm::Value* cl : baseClauseClosureArgs)
                                if (!protoUniformFn()) refs_->emitClosureRelease(cl);
                            if (!baseClauseClosureArgs.empty() &&
                                !disposeStack_.empty())
                                consumeLastLambdaCapturedCells();
                            else if (!baseClauseClosureArgs.empty()) {
                                disposeStack_.emplace_back();
                                consumeLastLambdaCapturedCells();
                                emitDisposals(disposeStack_.back(),
                                              /*isUnwind=*/false);
                                disposeStack_.pop_back();
                            }
                        }
                        // fix #3759 (§22.8 step 1 / §22.10 / §28.9, v0.286):
                        // the §22.10 base-clause twin of #429 (ARGUMENT-PASS)
                        // in `lowerCall`. A +1 string producer (interpolation
                        // `: Base($"v{n}")`, concat, range-slice,
                        // user-method-return) directly as a base-ctor argument
                        // holds an independent rc=1 reference, and the base
                        // constructor receives the parameter as a BORROW (Bezel
                        // parameters are borrows by default — strings are
                        // runtime-managed, §28.9) without retaining it. The
                        // `#429` lowerCall post-call release here brings rc→0
                        // (if the base ctor only reads the string) or rc→1
                        // (if the base ctor stored it via `lowerStringFieldStore`,
                        // which transfers a producer). Same `!diverged_` guard
                        // (an exception path is the pre-existing safe leak),
                        // same `isPlusOneStringProducer` predicate the lowerCall
                        // post-call release uses — the two release sites stay
                        // in lockstep so an interpolated base-clause argument
                        // is reclaimed exactly once per construction. Without
                        // this, the producer leaks 18 B / 200 iterations per
                        // construction: 2 heap objects × 200 = 400 (7200 B),
                        // measured under ASan/LSan on r12-cycle-1.
                        // per §22.10 / §28.9, issue #3759; sibling #3742.
                        if (!diverged_) {
                            for (std::size_t ai = 0;
                                 ai < clsBaseArgs->size(); ++ai) {
                                const auto& a = (*clsBaseArgs)[ai];
                                // Skip args past the ctor's declared arity —
                                // these are the §22.5 defaults
                                // `fillOmittedCtorArgs` materialized above
                                // (its own release is internal); the clause
                                // itself supplied no expression at this
                                // position. Aligns with `lowerCall`'s
                                // `ai < args.size()` bound.
                                // fix #4520: the value lowered from SOURCE
                                // argument `ai` now sits at the slot §22.5
                                // binds it to, so the release must read that
                                // slot rather than `ai + 1` (the identity
                                // when no binding was published).
                                const std::size_t slot = formalForArg(ai) + 1;
                                if (slot >= args.size()) break;
                                if (a.value && isPlusOneStringProducer(a.value.get()))
                                    refs_->emitStringRelease(args[slot]);
                            }
                        }
                        return;
                    }
                }
            } else if (b->hasPositionalFields && hasAnyConstructor(b) &&
                       sema::recordPositionalFieldSymbols(b).size() == n) {
                // fix #3731 (§22.8 step 1 / §22.10, v0.286): `ctorForArgs`
                // found no explicit constructor for these `n` args, `b`
                // declares BOTH a primary constructor (`hasPositionalFields`)
                // AND at least one explicit constructor (`hasAnyConstructor`
                // — otherwise the plain no-explicit-ctor base below already
                // handles it byte-identically), and `n` matches the
                // primary's own arity exactly — the base clause routes to
                // `b`'s PRIMARY constructor, mirroring `new`'s
                // `directPrimaryNew` resolution (#3625/#3713) one level up
                // the construction chain. §22.10: "This replaces an explicit
                // `base(...)` call" — the base-clause call resolves like any
                // other constructor call, and an explicit constructor that
                // does NOT match these arguments never shadows the primary.
                //
                // `b`'s own positional-param fields are ALREADY populated:
                // `prePopulateBasePositionalFields` (LlvmBackend_Exprs2.cpp)
                // stores the inheritance-clause argument VALUES (the SAME
                // values read above via `primaryBaseCtorArgsOf`) into them
                // at the construction entry point (the `new` site locally,
                // `emitInitEntryBody` across a module), strictly before this
                // function runs. So there is nothing to
                // (re-)store here; what remains is exactly §22.8 steps 1+2
                // for `b` ITSELF — its own base chain, then its own field
                // initializers — run UNCONDITIONALLY, because `b`'s explicit
                // constructor (the reason this shape reaches codegen at all)
                // is deliberately NOT invoked on this path, and nothing else
                // runs them.
                //
                // IMPORTED NON-GENERIC: `b`'s field initializers live in the
                // exporter's AST, unreachable here (the #2374-class gap) —
                // route through the exporter's `bz$<Base>$initprimary` entry
                // point (fix #3713), which runs exactly steps 1+2 with NO
                // vtable store (`emitInitEntryBody`'s `installVtable=false`)
                // — so, unlike `emitImportedBaseFieldInit`'s `bz$<Base>$init`
                // call, no vtable-slot save/restore is needed around it.
                // `primaryInitFn` is only ever DEFINED by the exporter for a
                // non-generic class (the `initFns_` emission loop above is
                // gated on `genericParams.empty()`, and `emitInstanceInit
                // Function` early-returns when `ts` never entered that map),
                // so this arm is gated to `b->genericParams.empty()`.
                //
                // LOCAL, and fix #3747 (§22.8 step 1 / §22.10, v0.286)
                // IMPORTED GENERIC: the SAME two calls the no-explicit-ctor
                // fallback below makes for `b` when `hasAnyConstructor(b)` is
                // false — `emitLocalBaseFieldInit` already carries the
                // generic ancestor substitution that case needs (it computes
                // `computeAncestorGenericSubst` from `mostDerived` itself,
                // exactly like `emitImportedBaseFieldInit`'s own #2524
                // generic arm does), so a generic base with both forms is not
                // a separate case here EITHER WAY. #3747 measured that an
                // imported GENERIC `b` has no exported `$initprimary` (the
                // exporter's `initFns_` gate above requires
                // `genericParams.empty()` — there is no entry point to call),
                // but it ALSO has no exported `ast::TypeDecl` at all (#2374:
                // "no ast::TypeDecl exists for imported types" — see
                // ModuleLoader.cpp's TypeSymbol shell comment) whether or not
                // it is generic, so `ctx_.isImported(b)` was never the right
                // axis to gate this specific step on: a generic import is
                // already reconstructed member-by-member (ModuleLoader pass 3
                // re-parses `ctorBodyText`/`fieldInitText` and attaches
                // `ast::ConstructorDecl`/field-initializer text to `b`'s own
                // members, #662c/#2860/#2874), which is exactly the
                // machinery `emitOwnFieldInit` (via `emitLocalBaseFieldInit`)
                // and the `emitImplicitBase` recursion already consume for
                // the pre-existing no-explicit-ctor generic-import shape
                // (`emitImportedBaseFieldInit`'s #2524 arm). Before this fix,
                // a base declaring BOTH forms fell through this `else if`
                // (excluded by `!b->genericParams.empty()`) to the bottom
                // arity-0 fallback, which found the SAME explicit
                // zero-arg constructor `ctorForArgs` above already rejected
                // for these `n` args and called it with NO arguments —
                // silently dropping the base-clause value exactly as #3731
                // measured for the non-generic case (`bp=0` instead of the
                // supplied value).
                if (ctx_.isImported(b) && b->genericParams.empty()) {
                    builder_.CreateCall(primaryInitFn(b), {obj});
                } else {
                    emitImplicitBase(b, obj, mostDerived);
                    emitLocalBaseFieldInit(b, obj, mostDerived);
                }
                return;
            }
        }
    }
    // fix #3792 (§22.5 / §22.8 step 1 / §12.8, v0.287): the IMPLICIT base
    // chain previously selected its target with `ctorByArity(b, 0, nullptr)`
    // — EXACT arity, no §22.5 fill — so a derived class whose base ctor
    // parameters are ALL §22.5-defaulted found no arity-0 candidate, fell
    // through to the `else if` arm below, the base had no positional fields
    // for that arm to pre-populate, and the base subobject was never
    // constructed: `base();` printed 5, omitting it printed 0 (calloc zero),
    // silently. Use the SAME `ctorForArgs` `new` uses to pick between a
    // class's explicit constructors and the §22.10 primary constructor —
    // its `argsCanFill` / `argsCanFillSymbolic` fallback admits an
    // all-defaulted ctor with zero supplied args (#3082), so the implicit
    // base chain now reaches it. Its EXACT-arity arm still wins for a real
    // arity-0 ctor (`ctorArityCount(b, 0, nullptr) == 1`), preserving every
    // pre-existing call: §22.6's order is preserved because it IS
    // `ctorForArgs`'s order.
    // fix #4595 (§22.5 "Evaluation timing" / §22.8 step 0-1 / §22.10, v0.306):
    // did `prePopulateBasePositionalFields`'s own walk, started once at the
    // construction entry point, already materialize `b`'s §22.10 positional
    // defaults? That walk begins at `mostDerived` and recurses into a base
    // ONLY while each successive base declares positional fields of its own
    // (its `if (!baseTs->hasPositionalFields) return;` top gate,
    // LlvmBackend_Exprs2.cpp) — so it visits `cls`, and therefore fills `cls`'s
    // direct base `b`, exactly when every class from `baseClassOf(mostDerived)`
    // down to `cls` has `hasPositionalFields`.
    //
    // This replaces the plainer `cls != mostDerived` the #4574 arm below shipped
    // with. That spelling answers the same question correctly for a
    // pass-through ancestor — an intermediate class with NO primary list, which
    // is exactly what stops the walk — but NOT for an intermediate class that
    // HAS one, where the walk does reach `b` and the arm then materialized a
    // default a SECOND time. MEASURED on this commit's parent (97718f8a), with
    // `class B(n: int := 1, k: int := Counter.Next())`, `class D(m: int := 2) :
    // B` and `class E : D`: `new E()` printed `k=2 cnt=2` where §22.5
    // "Evaluation timing" admits one evaluation (`k=1 cnt=1`) — the #3562/#4485
    // defect class, reintroduced one level up. Widening the arm's gate to reach
    // a base with NO explicit constructor (this fix) would have extended that
    // second evaluation to the no-ctor spelling as well, so the tighter
    // predicate lands with it.
    bool entryWalkFilledBase = (cls == mostDerived);
    if (!entryWalkFilledBase) {
        for (const sema::TypeSymbol* y = symbol_queries::baseClassOf(mostDerived); y;
             y = symbol_queries::baseClassOf(y)) {
            if (!y->hasPositionalFields) break;
            if (y == cls) { entryWalkFilledBase = true; break; }
        }
    }
    std::vector<ast::CallArgument> emptyArgs;
    if (sema::ConstructorSymbol* target = ctorForArgs(b, emptyArgs, nullptr)) {
        // fix #2882 (§22.8 step 1 / §14.1 / §12, v0.240): when `b` is a generic
        // instantiation whose lowered layout differs from the erased template's,
        // `ctorFns_[target]` is the WRONG body for this object — see the
        // declaration comment. Inline the target's body under the base
        // instantiation's substitution instead, exactly as emitChainCall already
        // does for an explicit `base()`. Returns false (and this falls through
        // unchanged) for every shape whose layout it cannot prove differs —
        // including every non-empty `target->params` (the inline path's
        // obligation 1 refuses one), so a non-arity-0 all-defaulted target
        // simply reaches the lowered-call arm below.
        // fix #2908: ask about the base chain from the MOST-DERIVED class, not
        // from `cls` — obligation 2 below synthesizes a receiver out of this
        // argument and needs no seed when that receiver is non-generic.
        if (emitSpecializedImplicitBaseCtor(mostDerived, b, target, obj)) return;
        auto it = ctorFns_.find(target);
        // §2.5 / §12 (issue #328 / #103): an implicit base chain into an IMPORTED
        // base runs the dependency's `bz$<Base>$ctor`; declare it on demand so
        // the base subobject is constructed (mirrors emitChainCall).
        if (it == ctorFns_.end() && ctx_.isImported(b)) {
            declareImportedCtor(target);
            it = ctorFns_.find(target);
        }
        // fix #3792 (§22.5 / §22.8 step 1 / §12.8, v0.287): the IMPLICIT-base
        // twin of the `fillOmittedCtorArgs` call `emitChainCall` and the
        // §22.10 inheritance-clause arm above make for the EXPLICIT `base()`
        // and the `class D : B(args)` chains. The constructor selected here
        // may have ALL of its parameters §22.5-defaulted — `target->params`
        // non-empty but every slot has a default — so the call must materialize
        // those defaults and pass them in order. `fillOmittedCtorArgs` is the
        // ONE constructor-call fill (fix #3777, v0.286) and answers the
        // LOCAL/IMPORTED question its own way; reusing it here means "what
        // value does an omitted parameter take" stays single-sourced across
        // every chain site (CLAUDE.md §6). The args.size() == nBaseFormals + 1
        // gate is `fillOmittedCtorArgs`'s contract — it grew the vector by
        // exactly the number of omitted slots.
        if (it != ctorFns_.end()) {
            std::vector<llvm::Value*> args;
            args.push_back(obj);
            const std::size_t nBaseFormals = target->params.size();
            if (fillOmittedCtorArgs(*target, it->second->getFunctionType(),
                                    /*coerceNumericDefaults=*/true,
                                    args, /*outIsLocal=*/nullptr) &&
                args.size() == nBaseFormals + 1) {
                builder_.CreateCall(it->second, args);
            }
        }
    } else if (b->hasPositionalFields && !entryWalkFilledBase) {
        // fix #4595 (§22.5 "Optional parameters and named arguments" /
        // §22.8 step 0-1 / §22.10 "Primary constructors" / §12.8, v0.306):
        // this gate also read `hasAnyConstructor(b)` until #4595. Dropping
        // that conjunct is the whole of that fix: `b` reached through a
        // PASS-THROUGH ancestor and declaring NO explicit constructor at all
        // dropped its §22.10 defaults for exactly the same reason #4574's
        // shape did, and for exactly as long. With `hasAnyConstructor(b)`
        // false the arm below this one took the call
        // (`!emitImportedBaseFieldInit(b, ...)` → `emitImplicitBase` +
        // `emitLocalBaseFieldInit`), and NEITHER of those materializes a
        // §22.10 POSITIONAL parameter's default — the same reason stated for
        // the `hasAnyConstructor(b)` spelling further down this comment. So
        // `b`'s positional fields stayed at their calloc zero, silently.
        //
        // MEASURED on this commit's parent (97718f8a = origin/main cafdfc52
        // + #4574 + #4575), issue #4595's own repro:
        //
        //   class B(n: int := 1, s: string := "d") ... end B;   // NO ctor
        //   class D : B end D;
        //   class E : D end E;
        //   new E()   // printed `0` and a blank line; `1` / `d` is correct
        //
        // The ONE-LEVEL spelling (`class D : B end D;`, `new D()`) printed
        // `1` / `d` correctly both before and after — that is fix #3792's
        // shape, where `B` IS the entry's direct base and
        // `prePopulateBasePositionalFields` already reaches it. `cls !=
        // mostDerived` is what keeps this arm off that already-correct path,
        // exactly as it does for #4574's; see its own paragraph below.
        //
        // The ROUTING below is split on `hasAnyConstructor(b)` so that each
        // half keeps byte-identical behaviour to the arm that used to own it:
        // #4574's shape keeps the `primaryInitFn` / `emitImplicitBase` +
        // `emitLocalBaseFieldInit` pair it introduced, and #4595's shape
        // keeps the `emitImportedBaseFieldInit`-first sequence the
        // no-explicit-ctor fallback below runs. Only the default
        // materialization above them is now shared.
        //
        // fix #4574 (§22.5 "Optional parameters and named arguments" /
        // §22.8 step 0-1 / §22.10 "Primary constructors" / §12.8
        // "Constructor chaining", v0.306): the "route to the primary" arm
        // the §22.10 inheritance-clause block above already has
        // (`b->hasPositionalFields && hasAnyConstructor(b)`, a few lines
        // up), given to THIS arity-0 fallback too — for a base `b` reached
        // by an IMPLICIT `base()` call, with no clause and no explicit
        // `base(...)`/`this(...)` written anywhere in the chain reaching
        // it.
        //
        // §12.8/§22.5 (fix #4549) already require every parameter of such
        // a `b` to carry a default before an implicit `base()` into it is
        // ACCEPTED at all — so by the time this line runs, sema has
        // already confirmed `b` is parameterless-callable. What was
        // missing is codegen actually MATERIALIZING those defaults:
        // `ctorForArgs(b, {})` above returned null because a §22.10
        // PRIMARY constructor has no `ConstructorSymbol` (the same reason
        // a direct `new` site routes to the primary, #3625/#3713) — so
        // this arm, unlike the one immediately below it, is reached
        // whenever `b` ALSO declares an explicit constructor
        // (`hasAnyConstructor(b)`): the field-init fallback below is gated
        // on `!hasAnyConstructor(b)` and so never fires for this shape,
        // and nothing else in the chain ever writes `b`'s positional
        // fields either — they stay at their calloc zero, with no
        // diagnostic at any severity.
        //
        // `entryWalkFilledBase` (fix #4595 — `cls != mostDerived` until then,
        // see the predicate's own comment above for why that was too weak) is
        // the guard against DOUBLE materialization,
        // not an incidental narrowing. Whenever THIS `emitImplicitBase`
        // call is the construction ENTRY POINT for the class whose
        // implicit `base()` reaches `b` DIRECTLY (`cls == mostDerived`),
        // the `new` site — or, for a `this(...)`-hop target, fix #4575's
        // own call — has already run `prePopulateBasePositionalFields` for
        // THIS SAME `cls`, and that function's trailing §22.5 default-fill
        // loop (LlvmBackend_Exprs2.cpp) has ALREADY materialized every one
        // of `b`'s defaults: its top gate tests `baseClassOf(cls)`'s own
        // `hasPositionalFields`, which — when `b` is `cls`'s DIRECT base —
        // is exactly `b`'s. Filling them again here too would evaluate a
        // non-constant default (`Counter.Next()`, an `owned`-factory) a
        // SECOND time, the exact defect class fix #3562/#4485 exist to
        // prevent. `entryWalkFilledBase` is false only when the entry
        // walk STOPPED before reaching `cls` — which happens exactly when
        // some class between the construction entry and `cls` (inclusive)
        // has NO primary parameter list of its own, i.e. when this
        // recursion was reached through `emitImplicitBase`'s OWN "no-ctor
        // pass-through ancestor" recursion below (`b` becomes the NEXT
        // `cls`). That
        // intermediate class has no positional fields of ITS OWN, so
        // `prePopulateBasePositionalFields`'s top gate — keyed on the
        // ENTRY's DIRECT base, not on `b` — returns before ever examining
        // `b`, and this arm is the only place left to do it.
        //
        // MEASURED on cafdfc52 (origin/main, this commit's parent):
        //
        //   class B(n: int := 1, s: string := "d")
        //     public constructor(a: int) Console.WriteLine(a.ToString()); end;
        //   end B;
        //   class D : B end D;
        //   class E : D end E;
        //
        // `new E()` compiles clean with `bezelc` (exit 0, no diagnostic)
        // and reading `n`/`s` off the constructed `E` prints `0` and a
        // blank line where `1` / `d` is correct — `D` (E's direct base)
        // declares no primary list of its own, so
        // `prePopulateBasePositionalFields(E, ...)`'s top gate never
        // reaches `B`, and this recursive `emitImplicitBase(D, obj,
        // mostDerived=E)` call's arity-0 fallback for `B` is the only
        // remaining place that could have written `B`'s fields — until
        // this fix, it silently did not. The ONE-LEVEL spelling
        // (`class D : B end D;`, `new D()`) was already correct, because
        // there `B` IS the entry's direct base and
        // `prePopulateBasePositionalFields` already reaches it.
        //
        // Neither `emitLocalBaseFieldInit`/`emitOwnFieldInit` NOR the
        // IMPORTED `primaryInitFn` entry point below materialize a §22.10
        // POSITIONAL parameter's default themselves (`emitOwnFieldInit`
        // reads `dynamic_cast<ast::FieldDecl>(m->decl)`, which is null for
        // a posParam field — its `decl` is the owning `TypeDecl`, per
        // `FieldSymbol::posParam`'s own declaration comment, Symbol.hpp).
        // So this loop, mirroring `prePopulateBasePositionalFields`'s own
        // trailing default-fill loop and sharing its ONE materialization
        // (`positionalParamDefaultValue`, fix #3777), must run before
        // either of those two "run `b`'s own construction sequence" calls,
        // exactly as case (a)'s clause arm above documents for its own
        // (externally pre-filled) slots.
        llvm::StructType* bst = classStruct(b);
        for (const sema::Symbol* m : sema::recordPositionalFieldSymbols(b)) {
            auto* fs = const_cast<sema::FieldSymbol*>(
                static_cast<const sema::FieldSymbol*>(m));
            auto idxIt = fieldIndex_.find(fs);
            if (idxIt == fieldIndex_.end()) continue;
            llvm::Value* v = positionalParamDefaultValue(
                *fs, obj, subst_.llvmTypes(), subst_.semaTypes());
            if (!v) continue;  // no default declared — unreachable per fix
                                // #4549's own §12.8 check, kept as the same
                                // defensive no-op every other caller of this
                                // helper uses.
            llvm::Type* fieldTy = bst->getElementType(idxIt->second);
            v = coerceNumericToType(v, fieldTy, /*srcUnsigned=*/false);
            builder_.CreateStore(
                v, builder_.CreateStructGEP(bst, obj, idxIt->second));
        }
        if (hasAnyConstructor(b)) {
            if (ctx_.isImported(b) && b->genericParams.empty()) {
                builder_.CreateCall(primaryInitFn(b), {obj});
            } else {
                emitImplicitBase(b, obj, mostDerived);
                emitLocalBaseFieldInit(b, obj, mostDerived);
            }
        } else if (!emitImportedBaseFieldInit(b, obj, mostDerived)) {
            // fix #4595: `b` declares no explicit constructor, so this is the
            // no-explicit-ctor fallback below, verbatim — `emitImported
            // BaseFieldInit` first (a no-op returning false for a LOCAL `b`),
            // then `b`'s own base chain and field initializers. Its
            // `if (!hasAnyConstructor(b))` guard on the field-init call is
            // unconditionally true here, so the two are the same sequence.
            emitImplicitBase(b, obj, mostDerived);
            emitLocalBaseFieldInit(b, obj, mostDerived);
        }
    } else if (!emitImportedBaseFieldInit(b, obj, mostDerived)) {
        // fix #2452 (§22.8 step 1-2 / §2.5, v0.235): `b` may be an IMPORTED
        // no-explicit-ctor class — emitImportedBaseFieldInit (above) handles
        // that shape by running the base's OWN exported `bz$<Base>$init`
        // instead of emitOwnFieldInit, whose AST-walk silently no-ops for
        // every field of an imported `b` (the #2374-class gap: an imported
        // symbol's `decl` is always null). Returns false for a LOCAL `b` (or
        // an out-of-scope generic import), falling through to the original
        // local path unchanged.
        //
        // §22.8 (#930): `b` has no parameterless ctor. If `b` is a
        // no-explicit-ctor class, run its own base sequence then its own field
        // initializers (step 2) — there is no `b` ctor to do so. (If `b` had
        // only parameterized ctors, an implicit `base()` is a sema error and
        // never reaches codegen.)
        //
        // fix #2873 half (b) (§22.8 step 2 / §14.1 / §12, v0.240): the plain
        // `emitOwnFieldInit(b, obj, classStruct(b))` this used to be is the
        // LOCAL twin of the imported branch above, and it had the same gap
        // #2860 closed there — see emitLocalBaseFieldInit.
        // fix #2908 (§14.1 / §12 / §22.8 step 1-2, v0.240): carry the SAME root
        // down the recursion, and hand it — not `cls` — to the field-init helper.
        // Measured on `class Leaf : Mid<int>` over `class Mid<U> : Base<string>`:
        // one level down this used to call `emitLocalBaseFieldInit(Base, obj,
        // Mid)`, whose synthesized `Mid` receiver needs `U` bound in the ACTIVE
        // substitution — empty at a `new Leaf()` in a non-generic caller, because
        // #2889's whole-chain composition in `lowerNew` is gated on the NEW'd
        // class being generic. So `Base`'s `owned cell` / `ba` initializers ran
        // through the ERASED `%class.Base` while the object was allocated as
        // `%class.Leaf$spec0`, overwriting the inherited `bv: string` slot:
        // `SEGV ... WRITE ... in __asan::Allocator::Deallocate` under
        // `bz_string_release`, on legal single-module code with no diagnostic.
        emitImplicitBase(b, obj, mostDerived);
        if (!hasAnyConstructor(b))
            emitLocalBaseFieldInit(b, obj, mostDerived);
    }
}


// fix #2882 (§22.8 step 1 "The base or chained constructor call" / §14.1 / §12,
// v0.240). See the declaration comment in LlvmBackend_impl.hpp.
//
// This is the CONSTRUCTOR-BODY face of the placeholder-layout family whose other
// faces are #2840 (access), #2860 (imported field init), #2873 (disposer + local
// field init) and, right below, emitLocalBaseFieldInit. In every one of them the
// shared, type-erased body compiled against `T -> i32` was called for a concrete
// instantiation whose layout it was not compiled against. Measured on
// `GCtor<T> { v: T; owned cell: Cell; a: int }` at T = string, reached through
// `class DCtor : GCtor<string>` with NO derived constructor: the base ctor's
// `cell := new Cell()` stored 8 bytes early, over `v`, and the read of `d.cell`
// loaded the still-zero slot — `SEGV on unknown address 0x35`, no output at all.
//
// WHY INLINING AND NOT A "SPECIALIZED CONSTRUCTOR FACTORY". The issue's own lead
// asked for a per-instantiation ctor function analogous to
// specializedDisposerCoreFor. None is needed: the codebase already solves this
// exact problem for the EXPLICIT `base()` spelling by INLINING the target's body
// under the base substitution (emitChainCall's #585/#617 block above), which is
// why the issue's own narrowing found `class DChain : GCtor<string>` with
// `constructor() base(); end` to be correct today. Inlining the same body from
// the implicit chain reuses that proven mechanism verbatim — including its
// recursion into the base's OWN chain and its §22.9 cleanup discipline — rather
// than introducing a second, parallel specialization mechanism to keep in sync.
//
// THREE PROOF OBLIGATIONS, and the code refuses to act unless all three hold:
//   1. There is a real body to inline (`target->decl` is a live
//      ast::ConstructorDecl). An IMPORTED base ctor has none; that shape keeps
//      today's declareImportedCtor call. See the note at the end of the commit.
//   2. The base instantiation's substitution is KNOWN.
//      `computeAncestorGenericSubst` (#2840, reused by #2860 and #2873) returns
//      false rather than installing one it cannot resolve — notably for
//      `class D<U> : B<U>`, where the synthesized receiver carries no arguments
//      while `D` declares one.
//   3. The layout under that substitution actually DIFFERS from the erased
//      template's. This is #2019's predicate, spelled exactly as
//      emitBaseDisposeChain spells it: compare the base's instance-storage
//      LLVM-type sequence under the empty (placeholder) substitution against the
//      sequence under the concrete one. Identical sequences ⇒ identical offsets
//      ⇒ the shared ctor is already right, so `T = int` and every base with no
//      parameter-typed storage keep the existing call with no behaviour change.
bool Emitter::emitSpecializedImplicitBaseCtor(const sema::TypeSymbol* cls,
                                              const sema::TypeSymbol* base,
                                              sema::ConstructorSymbol* target,
                                              llvm::Value* obj) {
    if (!cls || !base || !target || !obj) return false;
    if (base->genericParams.empty()) return false;
    // Obligation 1: a real, parameterless body to inline. `inlineCtorBody`
    // requires an ast::ConstructorDecl and reads no arguments here (an implicit
    // base chain is always arity 0), so nothing needs binding in paramSlots_.
    if (!target->params.empty()) return false;
    // fix #2890 (§2.5 / §22.8 step 1 / §14.1, v0.240): the IMPORTED sibling of
    // #2882's own-generic case. An imported generic base's parameterless ctor
    // has no live ast::ConstructorDecl — the #783 mechanism does not
    // reconstruct ctors across the boundary today (only methods, in the cases
    // the re-parse succeeds for), so the obligation-1 dynamic_cast below
    // would silently decline and the caller's `declareImportedCtor + CreateCall`
    // would invoke the exporter's placeholder-layout `bz$<Base>$ctor` against
    // an object laid out for the instantiation. Every store in that body lands
    // 8 bytes early (or wherever the placeholder's offset points) over a
    // different storage slot, the first owned-field initialization corrupts an
    // adjacent field's header, and a SEGV follows with no diagnostic at any
    // severity. This is the issue's repro on `GCtor<T> { v: T; owned cell:
    // Cell; a: int }` at T = string, reached through `class DCtor :
    // GCtor<string>` with NO derived constructor: the base ctor's `cell := new
    // Cell()` wrote over `v`, and `d.cell` read the still-zero slot. Detect
    // the EXACT layout question the inline path below asks (so the accept-
    // controls — `T = int` and any imported generic base with no parameter-
    // typed storage — keep compiling with no behaviour change) and reject when
    // it differs. A located compile error is the honest fallback the #783
    // design note promises and is strictly better than the SEGV. Scoped to
    // the IMPORTED case so the existing local-class path is untouched; it has
    // its own live decl and the inline path below takes it from here.
    if (ctx_.isImported(base)) {
        // SEAM-ACCESSOR: target->decl is the AST gate — for imported bases this
        // is null (ModuleLoader doesn't reconstruct ctor decls across the
        // boundary yet, #783), so the dynamic_cast returns nullptr and the
        // layout-mismatch diagnostic fires. This is the precise condition
        // #2890 detects; the read is intentional and gated by isImported.
        if (!dynamic_cast<const ast::ConstructorDecl*>(target->decl)) {
            sema::TypeRef synth;
            synth.kind = sema::TypeRef::Kind::Named;
            synth.declaration = const_cast<sema::TypeSymbol*>(cls);
            std::unordered_map<std::string_view, llvm::Type*> ancSubst;
            std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
            if (computeAncestorGenericSubst(&synth, base, ancSubst, ancSema)) {
                auto savedSubst = subst_.llvmTypes();
                auto savedSema = subst_.semaTypes();
                subst_.unscopedWrite().llvmTypes.clear();
                subst_.unscopedWrite().semaTypes.clear();
                std::vector<llvm::Type*> tmplLayout = instanceStorageTypes(base);
                subst_.unscopedWrite().llvmTypes = ancSubst;
                subst_.unscopedWrite().semaTypes = ancSema;
                std::vector<llvm::Type*> specLayout = instanceStorageTypes(base);
                subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
                subst_.unscopedWrite().semaTypes = std::move(savedSema);
                if (tmplLayout != specLayout) {
                    SourceLocation loc;
                    // SEAM-ACCESSOR: cls->decl is null for imports; the guard handles
                    // that — we only read span.begin when non-null, so the read is
                    // sound under the AST gate.
                    if (cls->decl) loc = cls->decl->span.begin;
                    ctx_.diagnostics().report(
                        Severity::Error, loc,
                        "implicit base chain into imported generic class `" +
                            std::string(base->name) +
                            "` is not yet monomorphized for this instantiation "
                            "(\xC2\xA7""14.1 / \xC2\xA7""2.5 / #783, #2890): this "
                            "class's parameterless constructor body could not be "
                            "reconstructed importer-side, so the only available "
                            "callee is the defining module's placeholder-compiled "
                            "`bz$" + std::string(base->name) +
                            "$ctor` — and this instantiation does not lay `" +
                            std::string(base->name) +
                            "` out the way that placeholder (`int` for every type "
                            "parameter) does, so the callee would write this "
                            "object's storage at the placeholder's offsets and "
                            "silently corrupt it. Use an instantiation whose "
                            "layout matches the placeholder (an `int` argument, "
                            "or any base with no parameter-typed storage), until "
                            "importer-side ctor monomorphization lands");
                    return true;  // skip the declareImportedCtor + CreateCall.
                }
            }
        }
    }
    if (!dynamic_cast<const ast::ConstructorDecl*>(target->decl)) return false;

    // Obligation 2: the base instantiation's substitution.
    sema::TypeRef synth;
    synth.kind = sema::TypeRef::Kind::Named;
    synth.declaration = const_cast<sema::TypeSymbol*>(cls);
    std::unordered_map<std::string_view, llvm::Type*> ancSubst;
    std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
    if (!computeAncestorGenericSubst(&synth, base, ancSubst, ancSema))
        return false;

    // Obligation 3: the #2019 layout-identity question. collectInstanceStorage /
    // storageType only READ the substitution — no fieldIndex_ / classStruct side
    // effects — so measuring both sequences is free of emission consequences.
    // (llvm::Type* are context-unique, so `==` on the vectors is structural.)
    // fix #2897 (§14.1 / §12 / §22.8, v0.240): resolve each slot under the
    // substitution of the class that DECLARES it, for the same reason
    // emitBaseDisposeChain does — one flat name-keyed map cannot hold a derived
    // class's `T` and an ancestor's differently-bound `T` at once, and this
    // comparison would then wrongly conclude "identical" and leave the erased
    // template constructor writing at the placeholder's offsets.
    auto baseFieldLayout = [&]() {
        return instanceStorageTypes(base);
    };
    auto savedGenericSubst = subst_.llvmTypes();
    auto savedGenericSema  = subst_.semaTypes();
    subst_.unscopedWrite().llvmTypes.clear();
    subst_.unscopedWrite().semaTypes.clear();
    std::vector<llvm::Type*> tmplLayout = baseFieldLayout();
    subst_.unscopedWrite().llvmTypes = ancSubst;
    subst_.unscopedWrite().semaTypes = ancSema;
    std::vector<llvm::Type*> specLayout = baseFieldLayout();
    if (tmplLayout == specLayout) {
        // The shared template body writes at exactly this object's offsets —
        // leave the existing call in place (the `T = int` accept-control).
        subst_.unscopedWrite().llvmTypes = std::move(savedGenericSubst);
        subst_.unscopedWrite().semaTypes = std::move(savedGenericSema);
        return false;
    }

    // Inline the base ctor's body onto this object, with the base
    // instantiation's substitution active. The frame save/restore mirrors
    // emitChainCall's inline path exactly (its documented precondition is that
    // the caller owns currentThis_ / locals_ / paramSlots_ / the unwind state);
    // `locals_`/`paramSlots_` are cleared so the base body cannot see the
    // enclosing frame's bindings, and there are no arguments to bind.
    llvm::Value* subObj = obj;
    llvm::Value* savedThis = currentThis_;
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRefParams = refParams_;
    llvm::BasicBlock* savedUnwindTarget = unwindTarget_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    locals_.clear();
    paramSlots_.clear();
    inlineCtorBody(target, subObj);
    unwindTarget_ = savedUnwindTarget;
    unwindScopeDepth_ = savedUnwindDepth;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals);
    paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRefParams);
    subst_.unscopedWrite().llvmTypes = std::move(savedGenericSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedGenericSema);
    return true;
}


// fix #2873 half (b) (§22.8 step 2 / §14.1 / §12, v0.240). See the declaration
// comment in LlvmBackend_impl.hpp.
//
// `classStruct(base)` is evaluated under whatever substitution happens to be
// active, which for a NON-generic derived class (`class DS : GBase<string>`)
// is EMPTY — so `base`'s field initializers stored at the T→i32 PLACEHOLDER
// offsets while `obj` was allocated with the instantiation's (correct,
// #617/#1101-B/#2840) layout. Measured on
// `GBase<T> { v: T; owned cell: Cell; a: int }` at T = string: `cell` was
// written 8 bytes early, over `v`, and the read of `d.cell` — correct since
// #585/#2840 — loaded the still-zero slot and SEGV'd with no output at all.
// This is the CONSTRUCTION face of the placeholder leak whose DISPOSAL face is
// #2873's other half; both are repros of that issue.
//
// `computeAncestorGenericSubst` seeds `curArgs` from `recvTy->genericArgs`
// against the receiver's own parameter names, so a non-generic derived class is
// the 0 == 0 case and its chain (including intermediate non-generic links,
// `Leaf : Mid : GBase<string>`) resolves; it returns false and leaves the maps
// untouched whenever the chain cannot be resolved — notably `class D<U> : B<U>`
// (the synthesized receiver carries no arguments while `D` declares one) and
// the renamed-parameter `class Sub<U> : Base<T>` shape that is still #2289 — so
// this cannot install a WRONG substitution: an unresolvable chain keeps exactly
// today's behaviour.
void Emitter::emitLocalBaseFieldInit(const sema::TypeSymbol* base,
                                     llvm::Value* obj,
                                     const sema::TypeSymbol* derived) {
    if (!base) return;
    auto savedGenericSubst = subst_.llvmTypes();
    auto savedGenericSema  = subst_.semaTypes();
    if (derived && derived != base && !base->genericParams.empty()) {
        sema::TypeRef synth;
        synth.kind = sema::TypeRef::Kind::Named;
        synth.declaration = const_cast<sema::TypeSymbol*>(derived);
        std::unordered_map<std::string_view, llvm::Type*> ancSubst;
        std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
        if (computeAncestorGenericSubst(&synth, base, ancSubst, ancSema)) {
            subst_.unscopedWrite().llvmTypes = std::move(ancSubst);
            subst_.unscopedWrite().semaTypes = std::move(ancSema);
        }
    }
    emitOwnFieldInit(base, obj, classStruct(base));
    subst_.unscopedWrite().llvmTypes = std::move(savedGenericSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedGenericSema);
}


void Emitter::bindParameters(llvm::Function* fn, bool hasThis,
                    const std::vector<sema::Symbol*>* paramSyms) {
    std::size_t paramIdx = 0;
    bool first = true;
    pendingOwnedParams_.clear();
    for (auto& arg : fn->args()) {
        if (hasThis && first) {
            currentThis_ = &arg;
            first = false;
            continue;
        }
        first = false;
        sema::Symbol* psym =
            (paramSyms && paramIdx < paramSyms->size())
                ? (*paramSyms)[paramIdx]
                : nullptr;
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(psym);
        if (ps && isByRefMod(ps->modifier)) {
            // CG50: a ref/out parameter — the argument is the caller's
            // storage address; reads/writes go through it.
            llvm::Type* elemTy =
                ps->declType ? lowerType(ps->declType) : i32();
            refParams_[psym] = {&arg, elemTy};
        } else {
            llvm::AllocaInst* slot = entryAlloca(arg.getType());
            builder_.CreateStore(&arg, slot);
            if (psym) paramSlots_[psym] = slot;
            // §28.3: an `owned` parameter is auto-disposed on an
            // exception unwind out of the method. Defer its registration until
            // the function-body root dispose scope exists (lowerScopedBlock
            // registers pendingOwnedParams_ into the outermost scope), since no
            // scope is open yet here.
            if (psym) pendingOwnedParams_.push_back({psym, slot});
            // #9543 (§22.3, §37.8, v0.375): a by-value inline array of
            // strings takes its own references HERE, where every body kind
            // binds its parameters; the body's root scope releases them. (A
            // frame body keeps its parameters in the frame, as before.)
            if (!smStateStruct_) ownStringSlotsOf(psym, slot, /*bind=*/true);
        }
        ++paramIdx;
    }
}


const std::vector<sema::Symbol*>* Emitter::paramSymbolsOf(const ast::MethodDecl* md) {
    for (const auto& sym : ctx_.symbols()) {
        if (sym->decl != md) continue;
        if (auto* ms = dynamic_cast<sema::MethodSymbol*>(sym.get())) {
            return &ms->params;
        }
    }
    return nullptr;
}


bool Emitter::emitReturn(llvm::Function* fn, llvm::Value* v) {
    // §22.16 (v0.203, #2053) Slice 4b: if the ensures epilogue is armed for
    // THIS function, redirect the return into the result temp + a branch to
    // the epilogue block (which evaluates the ensures clauses and then
    // performs the actual ret). The `fn == ensuresFn_` check is load-bearing
    // — it scopes the redirect to the function that owns the epilogue, so a
    // nested lambda/accessor body (which sets its own currentFn_ and emits
    // its own returns) does not accidentally route through the outer
    // method's epilogue.
    if (ensuresFn_ && fn == ensuresFn_) {
        if (ensuresResultSlot_ && v) {
            // Coerce v to the function's return type BEFORE storing, so the
            // epilogue's reload sees a value of the right shape (matches the
            // coercion emitReturn would apply on the direct-ret path).
            llvm::Type* retTy = fn->getReturnType();
            v = coerceThisRecordValue(v, retTy);
            v = unwrapNarrowedNullable(v, retTy);
            if (v && v->getType() != retTy &&
                llvm::isa<llvm::StructType>(retTy)) {
                if (auto* st = llvm::dyn_cast<llvm::StructType>(retTy)) {
                    if (st->getNumElements() == 2 &&
                        st->getElementType(0) == nullablePrimHasValTy()) {
                        if (v->getType()->isPointerTy() &&
                            llvm::isa<llvm::ConstantPointerNull>(v)) {
                            v = llvm::ConstantAggregateZero::get(retTy);
                        } else if (v->getType() == st->getElementType(1)) {
                            llvm::Value* res = builder_.CreateInsertValue(
                                llvm::UndefValue::get(retTy),
                                llvm::ConstantInt::get(
                                    nullablePrimHasValTy(), 1), {0u});
                            v = builder_.CreateInsertValue(res, v, {1u});
                        }
                    }
                }
            }
            // fix #7049: the same layout-identical reinterpret as the
            // direct-ret path below, before the dead-template null stub.
            if (emittingGenericTemplateBody_ && v && v->getType() != retTy)
                v = reinterpretToType(v, retTy);
            if (emittingGenericTemplateBody_ && v && v->getType() != retTy)
                v = llvm::Constant::getNullValue(retTy);
            builder_.CreateStore(v, ensuresResultSlot_);
        }
        builder_.CreateBr(ensuresExitBB_);
        return true;  // current block terminated by the branch
    }
    if (fn->getReturnType()->isVoidTy()) builder_.CreateRetVoid();
    else {
        llvm::Type* retTy = fn->getReturnType();
        // §9 / §9.1 (#1759): `return this` in a RECORD method — `this` lowered
        // to the receiver POINTER (CG29 / §9.2), but a record method returns the
        // record STRUCT by value. Load the struct so the value-semantics copy is
        // returned, not the 8-byte pointer (which fails IR verification: `ret
        // ptr` vs `ret %record.T`). A no-op for every other returned value.
        v = coerceThisRecordValue(v, retTy);
        // #914: returning a narrowed value-nullable (sema proved it non-null) as
        // a non-nullable return type — unwrap the {flag, value} struct to its
        // value (the inverse of the non-nullable→nullable wrap below).
        v = unwrapNarrowedNullable(v, retTy);
        // CG-nullable: coerce plain primitive to nullable-prim struct
        // when the function's return type is {i1, primType}.
        if (v && v->getType() != retTy &&
            llvm::isa<llvm::StructType>(retTy)) {
            if (auto* st = llvm::dyn_cast<llvm::StructType>(retTy)) {
                if (st->getNumElements() == 2 && st->getElementType(0) == nullablePrimHasValTy()) {
                    if (v->getType()->isPointerTy() &&
                        llvm::isa<llvm::ConstantPointerNull>(v)) {
                        v = llvm::ConstantAggregateZero::get(retTy);
                    } else if (v->getType() == st->getElementType(1)) {
                        llvm::Value* res = builder_.CreateInsertValue(
                            llvm::UndefValue::get(retTy),
                            llvm::ConstantInt::get(nullablePrimHasValTy(), 1), {0u});
                        v = builder_.CreateInsertValue(res, v, {1u});
                    }
                }
            }
        }
        // fix #5090 (§5.1, v0.307): cross-type S?→T? nullable lift at return.
        // When the return value is a nullable struct of one primitive type ({i8, S})
        // and the declared return type is a nullable struct of a different primitive
        // ({i8, T}), the value must be lifted: extract S, convert to T, re-wrap as
        // {i8, 1, T}. This is the return-site twin of the arg-binding wrap that
        // wrapArgForNullableValueFormal applies — without it, `return x` in a body
        // specialized at T=double where x: S?=int? produces a bare {i8, i32} return
        // against a {i8, double} function return type → IR verifier failure.
        if (v && v->getType() != retTy &&
            llvm::isa<llvm::StructType>(v->getType()) &&
            llvm::isa<llvm::StructType>(retTy)) {
            auto* vs = llvm::dyn_cast<llvm::StructType>(v->getType());
            auto* rts = llvm::dyn_cast<llvm::StructType>(retTy);
            if (vs && rts &&
                vs->getNumElements() == 2 && rts->getNumElements() == 2 &&
                vs->getElementType(0) == nullablePrimHasValTy() &&
                rts->getElementType(0) == nullablePrimHasValTy() &&
                vs->getElementType(1) != rts->getElementType(1)) {
                // Extract the hasValue flag and payload from the source nullable.
                llvm::Value* hasVal = builder_.CreateExtractValue(v, {0u}, "lift.hasVal");
                llvm::Value* payload = builder_.CreateExtractValue(v, {1u}, "lift.payload");
                // Coerce the payload from S to T (int↔fp conversion).
                llvm::Type* targetPayloadTy = rts->getElementType(1);
                if (payload->getType() != targetPayloadTy) {
                    if (payload->getType()->isIntegerTy() && targetPayloadTy->isIntegerTy()) {
                        llvm::IntegerType* srcInt = llvm::cast<llvm::IntegerType>(payload->getType());
                        llvm::IntegerType* dstInt = llvm::cast<llvm::IntegerType>(targetPayloadTy);
                        if (dstInt->getBitWidth() > srcInt->getBitWidth())
                            payload = builder_.CreateSExt(payload, targetPayloadTy, "lift.zxt");
                        else
                            payload = builder_.CreateTrunc(payload, targetPayloadTy, "lift.trunc");
                    } else if (payload->getType()->isIntegerTy() &&
                               targetPayloadTy->isFloatingPointTy()) {
                        // int → float/double conversion.
                        payload = builder_.CreateSIToFP(payload, targetPayloadTy, "lift.sitofp");
                    } else if (payload->getType()->isFloatingPointTy() &&
                               targetPayloadTy->isIntegerTy()) {
                        // float/double → int conversion.
                        payload = builder_.CreateFPToSI(payload, targetPayloadTy, "lift.fptosi");
                    } else if (payload->getType()->isFloatingPointTy() &&
                               targetPayloadTy->isFloatingPointTy()) {
                        if (payload->getType()->isDoubleTy())
                            payload = builder_.CreateFPExt(payload, targetPayloadTy, "lift.fpext");
                        else
                            payload = builder_.CreateFPTrunc(payload, targetPayloadTy, "lift.fptrunc");
                    }
                }
                // Re-wrap as the target nullable type {i8, T}.
                // First insert hasVal at index 0, then payload at index 1.
                llvm::Value* newVal = llvm::UndefValue::get(retTy);
                newVal = builder_.CreateInsertValue(newVal, hasVal, {0u});
                newVal = builder_.CreateInsertValue(newVal, payload, {1u});
                v = newVal;
            }
        }
        // #817 / §14.2: in an UNSPECIALIZED generic TEMPLATE body, a `T`-typed
        // field/local read takes the i32/`{i8,i32}` placeholder layout, which can
        // be irreconcilable with a CONCRETE signature return type (e.g.
        // `GetConcrete(): Counter?` returning a `T?` field → `{i8,i32}` value vs a
        // `ptr` return). CreateRet requires an exact type match, so this would be
        // malformed IR rejected by the verifier — even though the template is dead
        // code (every call binds the substitution and routes to a specialization,
        // where this flag is false and the layouts agree). Substitute a type-safe
        // `ret null` for the dead template. Gated on the flag so a genuine
        // return-coercion bug in a non-generic method (or a live specialization)
        // still fails loudly at the verifier rather than being silently nulled.
        //
        // fix #7049 (§14.1, §2.4, §2.8.2, v0.340): the template body is NOT
        // always dead. An exported generic METHOD's placeholder body is the
        // one an importing module calls for an `int` instantiation, so the
        // null stub silently returned a zeroed value there (`Opt<T>.Some(x)`
        // built as `choice.Opt$spec0` against a `choice.Opt` return →
        // `Wrap<int>(5)` read back 0). When the two are layout-identical
        // aggregates the value is the same bits under another struct name:
        // reinterpret it instead, and keep the null stub only for a
        // genuinely irreconcilable layout.
        if (emittingGenericTemplateBody_ && v && v->getType() != retTy)
            v = reinterpretToType(v, retTy);
        if (emittingGenericTemplateBody_ && v && v->getType() != retTy)
            v = llvm::Constant::getNullValue(retTy);
        builder_.CreateRet(v ? v : llvm::Constant::getNullValue(retTy));
    }
    return true;
}


void Emitter::emitImplicitReturn(llvm::Function* fn) {
    // §22.16 (v0.203, #2053) Slice 4b: a method falling off its end is a
    // normal-completion path — route it through the armed ensures epilogue
    // (if any) so the postconditions evaluate before the implicit return.
    if (ensuresFn_ && fn == ensuresFn_) {
        if (ensuresResultSlot_) {
            // A value-returning method that fell through without `return
            // expr;` is ill-typed (sema's bodyAlwaysExits rejects it); the
            // null store below is a defensive fallback so the epilogue's
            // reload sees a defined value rather than an uninitialised
            // slot on the (already-diagnosed) error path.
            builder_.CreateStore(
                llvm::Constant::getNullValue(fn->getReturnType()),
                ensuresResultSlot_);
        }
        builder_.CreateBr(ensuresExitBB_);
        return;
    }
    if (fn->getReturnType()->isVoidTy()) builder_.CreateRetVoid();
    else builder_.CreateRet(
        llvm::Constant::getNullValue(fn->getReturnType()));
}


// §29.3 / §30.2 (#2132): map a suspend-live local's alloca to its reserved
// state-machine frame field, so the per-suspend spill/restore (emitAwaitSuspend
// for async, the yield handler for iterators — both iterate smAllocaToField_)
// saves and reloads it across the suspend. A no-op outside a state machine, or
// when the local is not in smLocalFields_ (i.e. not suspend-live).
//
// §27.5: every place that makes the slot of a declared local, of an inline
// `out` variable or of a pattern variable calls this, in any body, so it is
// also where the local's birth is recorded (LocalBirth). Not born here: a
// parameter (its birth is the entry of the function, or the recorded binding of
// an inlined body); a catch variable, whose slot lowerTry makes without coming
// here (its capture keeps the refresh of fix #3503); a `for` variable, which
// has no birth store of its own: the loop writes its slot for each pass, and a
// capture copies it into a cell of that pass.
void Emitter::mapSuspendLocalSlot(const ast::Node* declNode,
                                  llvm::AllocaInst* slot) {
    if (slot && declNode && builder_.GetInsertBlock() &&
        !cellVars_.count(slot) &&
        !dynamic_cast<const ast::ForStmt*>(declNode)) {
        LocalBirth born;
        llvm::BasicBlock* at = builder_.GetInsertBlock();
        born.block = llvm::WeakVH(at);
        if (!at->empty()) born.after = llvm::WeakVH(&at->back());
        // The condition of a `while` runs once for each pass, and is lowered
        // before its loop is on loopStack_: a variable it declares is born in
        // that loop.
        born.loops = loopStack_.size() +
                     (whileCondFn_ && whileCondFn_ == currentFn_ ? 1 : 0);
        for (llvm::User* u : slot->users()) born.binds.emplace_back(u);
        localBirths_[slot] = std::move(born);
        // §27.5, §37.8 (v0.376): the cell of a captured local can exist at an
        // exit that is lowered before the capture (the capture sits in a loop
        // that the local was born outside of, or `makeCellsAhead` makes the
        // cell before a statement), and the capture is what registers the
        // cell's release. So the scope that declares the local gets the
        // question now (see Disposal::cellExitsPending). An inline `out`
        // variable comes here under its identifier, and is in locals_ under
        // its declaration.
        if (!disposeStack_.empty()) {
            auto ofThisSlot = [&](const void* candidate) {
                if (candidate == static_cast<const void*>(declNode))
                    return true;
                auto known =
                    locals_.find(static_cast<const ast::Node*>(candidate));
                return known != locals_.end() && known->second == slot;
            };
            const void* decl = nullptr;
            // The facts of the body: its captured locals, and the variables
            // that a statement names beside its own capture (which are also
            // known where the capture sets are not, cellAheadVars_).
            if (currentFn_ == boxCaptureLocalsFn_)
                for (const auto* captured :
                     {&singleCaptureLocals_, &multiCaptureLocals_})
                    for (const void* candidate : *captured)
                        if (!decl && ofThisSlot(candidate)) decl = candidate;
            if (auto ahead = cellAheadVars_.find(currentFn_);
                !decl && ahead != cellAheadVars_.end())
                for (const sema::Symbol* sym : ahead->second) {
                    auto* local = dynamic_cast<const sema::LocalSymbol*>(sym);
                    if (!decl && local && local->decl &&
                        ofThisSlot(local->decl))
                        decl = local->decl;
                }
            if (decl) {
                // The scope that declares it: an `if` condition's recipient
                // belongs to the enclosing block (noteInlineOutVarSlot).
                std::size_t scope = disposeStack_.size() - 1;
                auto depth = declScopeDepth_.find(decl);
                auto depthFn = declScopeDepthFn_.find(decl);
                if (depth != declScopeDepth_.end() &&
                    depthFn != declScopeDepthFn_.end() &&
                    depthFn->second == currentFn_ && depth->second >= 1 &&
                    depth->second <= disposeStack_.size())
                    scope = depth->second - 1;
                Disposal pending{nullptr, nullptr};
                pending.cellExitsPending = slot;
                disposeStack_[scope].push_back(pending);
            }
        }
    }
    if (!smStateStruct_ || !smSelf_ || !slot) return;
    auto fit = smLocalFields_.find(declNode);
    if (fit == smLocalFields_.end()) return;
    unsigned field = fit->second;
    // §27.5 / §29.7 (#9543 step F2): a captured local has a second field, and its
    // value goes there from the declaration on, not from the capture site on: a
    // suspension lowered before that site must not leave the VALUE where the
    // teardown reads a cell. The slot keeps that field when the local moves into
    // a cell (fix #3484): it is the fall-back address while the holder is null,
    // and a `for` reads its next value there.
    auto preBox = smLocalPreBoxField_.find(declNode);
    const bool isCellHolder = cellVars_.count(slot) != 0;
    if (preBox == smLocalPreBoxField_.end()) {
        if (isCellHolder)
            smAllocaToField_.remove_if(
                [&](const auto& kept) { return kept.second == field; });
    } else if (!isCellHolder) {
        field = preBox->second;
    }
    // The frame reserved the field for this declaration, so it holds the slot. A
    // narrower one would overwrite its neighbours at every suspension.
    const llvm::DataLayout& dl = module_->getDataLayout();
    if (dl.getTypeAllocSize(slot->getAllocatedType()) >
        dl.getTypeAllocSize(smStateStruct_->getElementType(field))) {
        ctx_.diagnostics().report(
            Severity::Error, declNode->span.begin,
            "internal: the frame field of a suspended local is narrower than "
            "the local (#9543)");
        return;
    }
    smAllocaToField_[slot] = field;
    // A `for` variable is boxed at the start of each pass (lowerForBody), before
    // any suspension of the body.
    if (field != fit->second && !dynamic_cast<const ast::ForStmt*>(declNode)) {
        // The frame keeps the holder across the passes of a loop, so the birth
        // nulls it here, each time it runs.
        llvm::AllocaInst* holder = makeSuspendedCellHolder(slot, fit->second);
        builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), holder);
        if (auto born = localBirths_.find(slot); born != localBirths_.end())
            born->second.holderNulled = true;
    }
}

llvm::AllocaInst* Emitter::makeSuspendedCellHolder(llvm::AllocaInst* slot,
                                                   unsigned field) {
    llvm::AllocaInst* holder = entryAlloca(ptrTy());
    storeNullAtEntry(holder);
    cellVarSyncSlot_[holder] = slot;
    smAllocaToField_[holder] = field;
    return holder;
}

// fix #2935 (stdlib closed surfaces; language spec §3/#605, v0.240) — see the
// header for the contract, and lowerLocalDecl's call site below for the full
// derivation of why the value-demanding half of the property is essential.
//
// A user type that merely SHARES a built-in's name is excluded: it carries a
// real `decl`, or (imported) a non-empty `moduleName`, neither of which a
// synthetic built-in TypeSymbol has (sema/Symbol.hpp: moduleName is "Empty
// only for a synthetic TypeSymbol with no real module").
std::string Emitter::builtinReceiverOfMemberCall(const ast::Expr* e,
                                                 std::string* outMember,
                                                 std::string* outAppliedMember) {
    auto* call = dynamic_cast<const ast::CallExpr*>(e);
    if (!call) return {};
    // SEMA MUST BE AS IGNORANT AS CODEGEN. A caller has already established
    // that lowering produced no value; that alone is NOT enough, because a
    // real, documented, working member can legitimately produce no value at a
    // value-shaped site. The counterexample that forced this conjunct is
    // #2167's BOUND drain view:
    //
    //     var d := arr.Drain();          // stdlib §4.5 — real and implemented
    //     for var item in d do … end;
    //
    // `d`'s slot is DELIBERATELY dead: `lowerOwnedSeqDrainFor` recognises the
    // bound form by walking back to `d`'s LocalDecl initializer and lowers the
    // for-in through the receiver, so nothing ever needs a value in the slot.
    // Requiring `!ctx_.exprType(*call)` excludes it exactly — sema types
    // `Drain()` `IOwningEnumerable<T>` — while a member that does not exist is
    // typed by nobody. The conjunction also keeps the mirror-image case out:
    // `Array<T>.GetHashCode()` is dispatched structurally and sema never types
    // it either, but codegen DOES produce a value for it, so it never reaches
    // a caller of this predicate.
    //
    // Residual, deliberate and narrow: `var v: int := r.Bogus();` supplies the
    // local's type from the ANNOTATION, so sema types nothing but the CallExpr
    // still has no type — that shape is still caught — whereas anything sema
    // manages to type is not. A missed detection is the safe direction here; a
    // false reject is not.
    if (ctx_.exprType(*call)) return {};
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || !ma->target) return {};
    // fix #2976 (stdlib §6.5, v0.240): THE FAILING HOP NEED NOT BE THE CALL'S
    // OWN CALLEE. `src.Event.Subscribe(Handle)` on an `EventSource<int>` is
    // this exact predicate's shape one hop lower: `Event` names nothing on
    // §6.5's closed surface (`Subscribe`/`Raise`/`Add`/`Remove` — there is no
    // `Event` member), and `Subscribe` — a REAL member — is then applied to
    // that nothing. Testing only `call->callee`'s immediate target asked about
    // `src.Event`'s TYPE, which sema never set, so the whole initializer
    // degraded to a zero-initialized slot behind #2434's warning and THE
    // SUBSCRIPTION WAS NEVER CREATED: the program printed its trailing line
    // and exited 0 with the handler unfired. Silently omitting work the user
    // asked for is strictly worse than #2935's plausible numeric 0.
    //
    // So walk DOWN the member-access spine to the innermost hop, and stop the
    // moment sema typed one. That keeps #2935's "sema must be as ignorant as
    // codegen" conjunct at EVERY hop rather than only at the last: a chain
    // whose inner hop sema DID type is left alone here exactly as before (that
    // hop is a real member, so the failure — if any — is above it and this
    // predicate must not blame the inner name for it). The hop we stop at is
    // the one reported, because it is the first thing on the spine that
    // nothing could make sense of; blaming `Subscribe` would be false.
    const ast::MemberAccessExpr* appliedTo = nullptr;
    while (auto* inner =
               dynamic_cast<const ast::MemberAccessExpr*>(ma->target.get())) {
        if (!inner->target) break;
        if (ctx_.exprType(*inner)) break;   // sema typed this hop — stop above it
        appliedTo = ma;
        ma = inner;
    }
    const sema::TypeRef* rt = ctx_.exprType(*ma->target);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return {};
    const sema::TypeSymbol* rd = rt->declaration;
    if (rd && (rd->decl || !rd->moduleName.empty())) return {};  // user type
    std::string rn = rd ? std::string(rd->name) : std::string(rt->headName());
    if (rn.empty() || !sema::isBuiltinTypeName(rn)) return {};
    if (outMember) *outMember = std::string(ma->member);
    if (outAppliedMember && appliedTo)
        *outAppliedMember = std::string(appliedTo->member);
    return rn;
}


// fix #2974 (language spec §11.7 "Static classes" / §12.5; stdlib §6.8,
// v0.240): the `new` twin of `builtinReceiverOfMemberCall`. Is `e` a `new` on a
// name the `builtinTypeArity` registry resolves without any user `TypeDecl`?
// Returns that name when it is, an empty string otherwise. Callers use it where
// a VALUE IS DEMANDED and lowering produced none.
//
// ⚠ IT DELIBERATELY LACKS ITS TWIN'S "SEMA WAS IGNORANT TOO" CONJUNCT, and that
// is a difference in the language rather than a relaxation. #2935 needs that
// conjunct because `lowerCallExpr` returns nullptr both for "nothing lowered
// this" and for "an arm lowered it and the result is unit" — a real,
// unit-returning member can legitimately produce no value. NO SUCH AMBIGUITY
// EXISTS FOR `new`: sema types every `new T(…)` as `T` (so the conjunct would
// reject everything, not filter anything), and there is no unit-valued
// construction, so "produced no value at a value-demanding site" is
// unambiguously a failure. Measured population on this base: `Domain`, `Path`,
// `File`, `Directory`, `Debug`, `BitConverter`, `Encoding` and `Linq` — eight,
// against the one #2974 reports.
//
// A user type that merely SHARES a built-in's name is excluded exactly as in
// the twin: it carries a real `decl`, or (imported) a non-empty `moduleName`.
// A `new T()` on a generic type PARAMETER is excluded because `T` is not a
// registry name — its own no-value shape is #2477's, diagnosed there.
std::string Emitter::unconstructedBuiltinNewName(const ast::Expr* e) {
    auto* ne = dynamic_cast<const ast::NewExpr*>(e);
    if (!ne) return {};
    // Resolved exactly as `lowerNew` resolves it: the explicit `ne->type` when
    // present, else the inferred target-typed `new(...)` shorthand's own
    // recorded exprType (§17.7, #979).
    const sema::TypeRef* rt = ne->type
        ? ctx_.resolvedType(*ne->type)
        : ctx_.exprType(*ne);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return {};
    const sema::TypeSymbol* rd = rt->declaration;
    if (rd && (rd->decl || !rd->moduleName.empty())) return {};  // user type
    std::string n = rd ? std::string(rd->name) : std::string(rt->headName());
    if (n.empty() || !sema::isBuiltinTypeName(n)) return {};
    // ⚠ A VALUE-SHAPED BUILT-IN IS EXEMPT, and this conjunct was forced by
    // MEASUREMENT, not by review. Re-running a 34-spelling `new <builtin>(…)`
    // grid on the fixed compiler showed the gate also newly rejecting
    // `new Guid()`, `new IntPtr()`, `new ExceptionInfo()` and
    // `new ReadOnlyStringSpan()`. Measured on the PARENT compiler,
    //
    //     var g := new Guid(); Console.WriteLine(g.ToString());
    //
    // prints `00000000-0000-0000-0000-000000000000` — exactly the documented
    // `Guid.Empty`. It is not a degraded null at all: for a value-shaped
    // built-in the substituted all-zero pattern IS `default(T)` (§17.11), and
    // §14.2 states outright that "`new T()` for a value substitution is
    // equivalent to `default(T)`". Rejecting that would have broken a program
    // that works and returns the right answer. Whether `new Guid()` is legal
    // Bezel at an ordinary (non-generic) site is a question the spec does not
    // settle, and CLAUDE.md rule 1 says an unclear spec is an ISSUE, not an
    // interpretation quietly committed to in codegen. Filed separately.
    //
    // The test is the EXISTING registry split rather than a new list:
    // `kNonHeapReservedBuiltins` (common/BuiltinRegistry.cpp) is already the
    // authority for "a reserved built-in whose representation is not a heap
    // pointer" — the temporal/identity value records, the span shapes,
    // `ExceptionInfo`, `JsonOptions`, the FFI value types — and it is
    // snapshot-pinned. What remains gated is exactly the pointer-shaped half,
    // where "produced no value" IS a null reference: a value the language has
    // no legal way to produce for a non-nullable reference type, and the one
    // #2922 MEASURED faulting at address 0x8.
    //
    // All eight members of #2974's population — `Domain`, `Path`, `File`,
    // `Directory`, `Debug`, `BitConverter`, `Encoding`, `Linq` — are in NEITHER
    // registry table (`lowerTypeRef`'s Named case has no arm for them), so they
    // are not value-shaped and stay rejected, as do `Subscription`,
    // `CancellationToken`, `Task` and `Type`.
    if (common::isReservedBuiltinTypeName(n) &&
        !common::isHeapPointerReferenceBuiltin(n))
        return {};
    return n;
}


// fix #2974: the shared text of the two value-demanding `new` diagnostics.
// It offers THREE readings and asserts none of them, because the population is
// not uniform: `Domain`/`Path`/`File`/`Directory`/`Debug`/`BitConverter` are
// `public static class` (§11.7), `Encoding` is `public abstract class` (§12.5),
// `Linq` is not a declared stdlib type at all, and a built-in like `Lock` or
// `SemaphoreToken` is a real class obtained only from a factory. Saying "static"
// would be false for most of them — the #2935 re-wording lesson, applied before
// it had to be paid for a second time.
std::string Emitter::unconstructedBuiltinNewNote(const std::string& n,
                                                 const char* siteClause) {
    return "`new " + n + "(\xE2\x80\xA6)` produced no value, so it cannot " +
           siteClause + ". `" + n + "` has no user declaration, so its "
           "CONSTRUCTOR surface is exactly what the standard library documents "
           "for it: either `" + n + "` may not be instantiated at all (`new` on "
           "a static class is a compile error \xE2\x80\x94 language spec "
           "\xC2\xA7""11.7 \xE2\x80\x94 as it is on an abstract class, "
           "\xC2\xA7""12.5, and several built-ins are obtained only from a "
           "factory), or this argument list matches no documented constructor "
           "(#2974)";
}


// fix #2976 (stdlib §6.5, v0.240): the parenthetical the two value-demanding
// diagnostics append when the failing hop was NOT the call's own callee — see
// builtinReceiverOfMemberCall. A reader who is told only "`Event` … produced no
// value" for `src.Event.Subscribe(h)` still has to work out where `Subscribe`
// went; saying so is the difference between a diagnostic that is merely true
// and one that identifies the edit to make.
std::string Emitter::builtinMemberChainNote(const std::string& member,
                                            const std::string& appliedMember) {
    if (appliedMember.empty()) return {};
    return " (the failing hop is `" + member + "`; `." + appliedMember +
           "(\xE2\x80\xA6)` was then applied to its missing value, so naming `" +
           appliedMember + "` here would be wrong \xE2\x80\x94 #2976)";
}

// fix #3712 (§3.2 / §15.1 / §17.11, v0.286): the ONE unit-typed
// collection-literal-element decision, hoisted from fix #3528's local-decl-
// only guard so the static-field, instance-field and return-statement store
// loops share it too instead of re-deriving it. See the declaration
// (LlvmBackend_impl.hpp) for the full rationale; in short: `lowerExpr`
// returns nullptr for a UNIT-typed expression by the #3421 convention, so a
// null `ev` here is only a genuine #1386 lowering failure when the
// element's OWN sema type is NOT Unit.
llvm::Value* Emitter::lowerCollectionLiteralElementOrUnitNull(
    const ast::Expr& elemExpr, llvm::Type* elemTy) {
    const sema::TypeRef* et = ctx_.exprType(elemExpr);
    if (et && et->kind == sema::TypeRef::Kind::Unit)
        return llvm::Constant::getNullValue(elemTy);
    return nullptr;
}


bool Emitter::lowerScopedBlock(const std::vector<std::unique_ptr<ast::Stmt>>& body,
                               std::size_t startIdx,
                               const std::vector<Disposal>* scopeDisposals) {
    disposeStack_.emplace_back();
    // fix #9094 (§35.5 *The owning match*, §27.5, v0.359): the disposals the
    // CALLER wants ON THIS SCOPE (the owning match's transferred payload
    // binding's §35.5 auto-drop) are registered HERE — on the scope this call
    // opens — so they fire at this scope's exit (the normal edge's disposal
    // pass below) and on its abnormal exits (the unwind edge emits the same
    // scope's entries). They are registered FIRST, so the scope's disposal
    // pass (reverse order) runs them LAST: the payload outlives the arm's own
    // locals, which may still refer to it.
    if (scopeDisposals && !scopeDisposals->empty())
        for (const auto& d : *scopeDisposals) disposeStack_.back().push_back(d);
    // §28.3: the function-body ROOT scope (the first one pushed)
    // owns the unwind disposal of the method's `owned` parameters. Register them
    // here, where a scope finally exists, then clear so nested scopes don't
    // re-register. (A lambda/thunk body that opens its own root scope inherits
    // an empty pendingOwnedParams_ unless its own bindParameters filled it.)
    if (disposeStack_.size() == 1 && !pendingOwnedParams_.empty()) {
        auto pending = std::move(pendingOwnedParams_);
        pendingOwnedParams_.clear();
        for (auto& [psym, slot] : pending) {
            // #9543: see holdsStringSlots
            ownStringSlotsOf(psym, slot, /*bind=*/false);
            registerUnwindOwnedParam(psym, slot);
        }
    }
    // fix-forward (rev-m07 finding 1) / §22.13 / §28.3 (v0.361): the
    // PER-INSTANTIATION ensureinit a GENERIC class's static method runs before
    // its body (the specialized `$spec` callee — see buildSpecializedMethodFn)
    // is deferred to this scope, and runs HERE — after the scope opened and
    // after it registered the method's `owned` parameters, and before the
    // body's first statement (§22.13: the static fields are initialized before
    // any of the type's methods can run on behalf of an outside observer).
    //
    // A RAISING initializer must unwind through a scope that owns the
    // parameter: with the guard at the function ENTRY (where it was before
    // this deferral) the raise escaped before this scope existed, so the
    // callee never enrolled (and so never disposed) the `owned` argument it
    // was handed — §28.3: "Exceptions therefore do not produce leaks."
    // MEASURED: 16 bytes leaked per call; the base is clean (there the raise
    // happened inside the body, after this scope had opened).
    if (disposeStack_.size() == 1 && pendingGenericInstInit_) {
        emitEnsureGenericInstStaticInit(*pendingGenericInstInit_);
        pendingGenericInstInit_.reset();
    }
    // fix #8970 (§28.3.10, v0.359): the same registration for a CLOSURE's own
    // `owned` parameters — the closure body opens its OWN root scope (its
    // `disposeStack_` is cleared before the body is lowered), so the drain
    // lands in the closure body's scope, not the enclosing method's.
    if (disposeStack_.size() == 1 && !pendingLambdaOwnedParams_.empty()) {
        auto pending = std::move(pendingLambdaOwnedParams_);
        pendingLambdaOwnedParams_.clear();
        for (auto& [psym, slot] : pending)
            registerUnwindOwnedParam(psym, slot, /*lambdaBody=*/true);
    }
    // fix #633 / §33.4: Main(args: Array<string>) prolog built the args array
    // before any scope opened.  Consume the pending Disposal here (ROOT scope
    // only) so emitDisposals runs bz_array_free(arr, bz_string_release) on both
    // the normal-exit and unwind-exit paths, exactly once per program run.
    if (disposeStack_.size() == 1 && pendingArgsDisposal_) {
        disposeStack_.back().push_back(std::move(*pendingArgsDisposal_));
        pendingArgsDisposal_.reset();
    }
    // fix #4975 (§22.4/§28.11, v0.307): a leading `this(...)`/`base(...)`
    // chain call's `out owned var` / `out using var` recipient Disposal was
    // queued in emitChainCall before this ROOT scope existed — drain it here,
    // same pattern and same ROOT-scope-only guard as the two blocks above.
    if (disposeStack_.size() == 1 && !pendingChainOutDisposals_.empty()) {
        auto pending = std::move(pendingChainOutDisposals_);
        pendingChainOutDisposals_.clear();
        for (auto& d : pending) disposeStack_.back().push_back(d);
    }
    bool terminated = false;
    for (std::size_t i = startIdx; i < body.size(); ++i) {
        if (body[i] && lowerStmt(*body[i])) { terminated = true; break; }
    }
    if (!terminated) emitDisposals(disposeStack_.back());
    disposeStack_.pop_back();
    return terminated;
}


bool Emitter::lowerBody(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    for (const auto& s : body) {
        if (s && lowerStmt(*s)) return true;
    }
    return false;
}

Emitter::Emitter(sema::SemaContext& ctx, llvm::LLVMContext& llvmCtx,
                 const CodegenOptions& opts)
    : ctx_(ctx), llvm_(llvmCtx),
      module_(std::make_unique<llvm::Module>("bezel", llvmCtx)),
      runtime_(*module_),
      runtimeTypes_(llvmCtx),
      builder_(llvmCtx),
      checkedDisposal_(opts.checkedDisposal),
      checkedContracts_(opts.checkedContracts),
      isMainModule_(opts.isMainModule) {
    // fix #4593 (spec §7.2, stdlib §2.6 / §4.4 / §9.8, v0.306): stamp the host
    // DataLayout BEFORE a single type is lowered. A fresh llvm::Module
    // carries the EMPTY DataLayout, in which `i64` has a 4-byte ABI
    // alignment; x86-64 gives it 8. Every `module_->getDataLayout()
    // .getTypeAllocSize(T)` below — `collectionElemSize`, `lazyElemSize`,
    // the dictionary entry stride, the async/iterator frame size, the box
    // payload size — is handed to the runtime as a memcpy byte count for
    // storage the BACKEND lays out with the host layout, so any aggregate
    // whose padding depends on an i64 member was measured short. See
    // setHostTargetLayout's comment in LlvmBackend.hpp for the full story.
    setHostTargetLayout(*module_);
    refs_ = std::make_unique<RefCounting>(
        IrContext{llvm_, *module_, builder_, module_->getDataLayout()},
        runtime_, ctx_.diagnostics());
    types_ = std::make_unique<TypeInstantiator>();
    witnesses_ = std::make_unique<WitnessResolver>(
        ctx_, *types_, [this](sema::MethodSymbol* m) { return methodFns_.count(m) != 0; },
        [this](const sema::MethodSymbol* m) { return vtableSlot_.count(m) != 0; });
    owningReturns_ = std::make_unique<OwningReturnFaces>(ctx_);
    enumerators_ = std::make_unique<EnumeratorDispatch>(
        IrContext{llvm_, *module_, builder_, module_->getDataLayout()}, runtime_,
        *refs_, [this](const std::string& text) {
            return lowerStringLiteralConst("\"" + text + "\"", /*verbatim=*/false);
        });
    variance_ = std::make_unique<InterfaceVariance>(
        IrContext{llvm_, *module_, builder_, module_->getDataLayout()}, runtime_,
        *types_,
        [this](const sema::TypeSymbol* iface,
               const std::vector<const sema::TypeRef*>& args) {
            return ifaceInstItabKey(iface, args);
        });
}

Emitter::~Emitter() = default;

bool Emitter::bindRangeElemToEnumerableParam(
        const sema::TypeRef* formalTy, const sema::TypeRef* argTy,
        const std::vector<ast::GenericParam>& genericParams,
        std::unordered_map<std::string_view, llvm::Type*>& subst,
        std::unordered_map<std::string_view, const sema::TypeRef*>& semaTy) {
    if (!formalTy || !argTy) return false;
    if (formalTy->kind != sema::TypeRef::Kind::Named ||
        formalTy->declaration ||
        builtinTypeName(formalTy) != "IEnumerable")
        return false;
    if (formalTy->genericArgs.size() != 1 || !formalTy->genericArgs[0])
        return false;
    const sema::TypeRef* tel = formalTy->genericArgs[0];
    if (!isBareTypeParamRef(tel)) return false;
    std::string_view tn = tel->headName();
    bool isParam = false;
    for (const auto& gp : genericParams)
        if (gp.name == tn) { isParam = true; break; }
    if (!isParam) return false;
    if (subst.count(tn)) return false;
    if (!isRangeType(argTy)) return false;
    if (argTy->genericArgs.size() != 1 || !argTy->genericArgs[0])
        return false;
    // The element is written in the CALLER's scope: resolve it there,
    // exactly as the argument-driven inference resolves its argument.
    const sema::TypeRef* elem = types_->substitute(
        argTy->genericArgs[0], subst_.semaTypes());
    if (!elem) return false;
    subst[tn] = lowerTypeRef(elem);
    semaTy[tn] = elem;
    return true;
}

std::unique_ptr<llvm::Module> Emitter::run() {
    // CG8: build every class's instance layout first (so field
    // access and `new` see field indices). CG6: declare all static
    // method functions, then emit bodies.
    // #405 / §31.4: build the built-in exception vtables/descriptors BEFORE
    // declareStructs — class layout (lowerTypeRef) consults builtinVtable_ to
    // lower a built-in-exception-typed field to a pointer (it is a reference
    // type, §31.1), so the set must already be populated. setupBuiltin
    // Exceptions only creates module globals + the shared no-op dispose; it
    // depends on nothing declared later.
    setupBuiltinExceptions();  // CG22
    setupBuiltinObject();      // CG22 / fix #5340
    declareStructs();
    declareStatics();
    declareFunctions();
    // #510 / §10 / CG30: computeEnumValues must run BEFORE declareVtables
    // so that enumValue_ is populated when declareVtables calls
    // ensurePropertyAccessorFn to emit virtual/interface property accessor
    // bodies. An arrow getter `=> Enum.Member` calls lowerExpr →
    // enumConstant() which consults enumValue_; if enumValue_ is empty
    // (because computeEnumValues had not run yet) enumConstant() returns
    // nullptr and the body emits `ret i32 0` regardless of the accessor's
    // declared value — Bug2 of #510. computeEnumValues depends only on
    // ctx_.symbols() (populated by sema before codegen), so moving it here
    // is safe; it has no dependency on methodFns_, vtables_, or any other
    // codegen state that declareVtables or declareFunctions populates.
    computeEnumValues();  // CG30 — moved before declareVtables (fix #510)
    // #429 (box RETURN + FIELD-STORE category) / §8.6 / §28.9, reordered
    // here by fix #2500 (§23.3/§28.9): determine, BEFORE any caller of
    // ensurePropertyAccessorFn runs —
    //   (a) which locally-compiled methods always return boxable value
    //       sources (boxReturnMethods_) — callers of these treat the result
    //       as a +1 box producer and may release it at scope end;
    //   (b) which Object/interface-typed CLASS fields ONLY receive boxable
    //       value stores across the entire class (boxStorageFields_) —
    //       emitDisposerCore releases these fields via bz_box_release.
    // Both analyses depend only on ctx_ (sema, resolved before codegen),
    // fieldIndex_ (declareStructs above), and methodFns_/ctorFns_
    // (declareFunctions above) — none on vtables or late codegen state — so
    // moving them here (before declareVtables/emitExportedPropertySetters,
    // the two earliest ensurePropertyAccessorFn callers) is sound. This is
    // required so that ensurePropertyAccessorFn's auto-SETTER body can
    // consult isBoxStorageMember to decide whether to retain/release a
    // box-typed backing field (the box twin of #2490's string/closure ARC):
    // the body is built ONCE on first request and memoized, and before this
    // reorder both first-call sites ran ahead of collectBoxStorageFields,
    // leaving boxStorageFields_ empty at the point the setter body needed
    // it (the ordering hazard #2500 documents). The analyses STILL satisfy
    // their original "before the method body loop" obligation (that loop is
    // well below), so collectBoxReleaseEligible's isPlusOneBoxProducer ->
    // isUserMethodBoxReturnCall continues to see a populated
    // boxReturnMethods_, and the disposer (emitted after all method bodies)
    // sees a fully-populated boxStorageFields_.
    collectBoxReturnMethods();
    // fix #2879: the STRING twin of boxReturnMethods_. Must run before
    // any caller of isUserMethodObjectStringReturnCall — currently the
    // Console.WriteLine / Debug.WriteLine path (tryLowerConsoleCall) and
    // the §18.5 interpolation hole path (appendPart in
    // LlvmBackend_Exprs.cpp). The pre-pass depends only on ctx_ and
    // methodFns_, both populated above, so placing it next to its box
    // sibling is sound (and isUserMethodObjectStringReturnCall is
    // consulted only at emission time below).
    collectObjectStringReturnMethods();
    collectBoxStorageFields();
    gDynFnvalStorageFields = &dynFnvalStorageFields_;  // fix #9061
    // fix #8214 (§28.9 / §4.6 / §8.6, v0.355): the OBJECT-STRING STORAGE
    // twin of collectBoxStorageFields above. Must run BEFORE the
    // method-body emission loop (the store site consults the set) and
    // BEFORE collectStringReleaseEligible (the string-escape walk consults
    // it to keep the source's scope-end release armed). It depends only on
    // ctx_ (sema, resolved before codegen), fieldIndex_ (declareStructs
    // above) and methodFns_/ctorFns_ (declareFunctions above) — none on
    // vtables or late codegen state — so placing it here is sound, exactly
    // as for its box sibling.
    collectObjectStringStorageFields();
    declareVtables();  // CG17: after functions exist (needs fn ptrs)
    // fix #2864 (§8.6 "Boxing" / §23.2 / §2.5, v0.240): MOVED UP from just
    // below `emitExportedIndexer*` to here. §8.6's box vtables/descriptors
    // must exist BEFORE any emitter that lowers a user accessor BODY, or
    // `boxValue`'s `boxVtableFor` returns null, `boxForTarget` is a silent
    // no-op, and the body `ret`s a raw `i32` from the `ptr`-returning
    // accessor — "Function return type does not match operand type of return
    // inst!", a hard build failure on `public property Q: Object => 5;`
    // (#2864's repro, both the expression and the `get => do … end;` block
    // spelling). The four `emitExported{Property,Indexer}{Getters,Setters}`
    // calls below are exactly such emitters: each wraps
    // `ensurePropertyAccessorFn`/`ensureIndexer{Getter,Setter}Fn`, whose
    // bodies are lowered on first request and memoized.
    //
    // ⚠ THIS IS AS EARLY AS IT CAN GO, and the limit is MEASURED, not
    // assumed. Moving the call one step further — inside `declareVtables()`
    // between its Pass C and Pass D, which would also close the remaining
    // VIRTUAL/vtable face (#2759, whose accessor bodies are lowered by
    // Pass D itself) — compiles #2759's repro but REGRESSES a working
    // program to a SIGSEGV: `setupBoxDescriptors`'s own Pass C calls
    // `ensurePropertyAccessorFn`/`ensureIndexerGetterFn` for a RECORD's
    // interface-satisfying accessors, and a body lowered before Pass D runs
    // ahead of the `vtables_[ts]` globals Pass D creates, so `emitVtableInit`
    // (LlvmBackend_Setup.cpp — `if (auto* vt = specializedVtableFor(t))`)
    // silently SKIPS the vptr store for any `new C()` in that body and the
    // object carries a null vtable word. Reproduced: a `record R(a) : IP`
    // whose `get => do using var h := new Helper(a*3); return h.v; end;`
    // returns 21 on the parent commit and segfaults (exit 139) with the
    // call moved before Pass D. Trading a build failure for a silent null
    // vptr is the wrong direction, so #2759 stays open and its pinned test
    // (`expr_getter_object_boxing_2761_test.cpp`) stays red-on-fix.
    //
    // `setupBoxDescriptors` itself only needs `descArray_` FILLED for
    // classes/interfaces (declareVtables Pass C) plus `methodFns_`
    // (declareFunctions) — nothing the four calls below produce — so the
    // dependency direction is one-way and this placement is the correct one.
    setupBoxDescriptors();  // §8.6: after descArray_/vtable globals exist
    // §2.5 / §22.9 (issue #503): emit ExternalLinkage getter stubs for
    // non-virtual public properties (exporter side). After declareVtables so
    // propGetSlot_ is populated; virtual properties are skipped.
    emitExportedPropertyGetters();
    // fix #2400: the SETTER twin — emit ExternalLinkage setter stubs for
    // non-virtual public properties WITH a setter (exporter side). Same
    // ordering requirement as the getter call above (propSetSlot_ populated).
    emitExportedPropertySetters();
    // fix #8438 (§28.9 / §2.4, v0.357): the store thunks of the dynamic
    // box-storage fields an importer can write. After
    // collectBoxStorageFields (the classification) and the vtable setup
    // (the run-time box test reads the shared box Dispose slot).
    emitExportedBoxFieldStoreThunks();
    // fix #2885 (§22.12/§22.13/§23, v0.240): the STATIC-property accessor
    // stubs — the shape the two calls above skip entirely. Same ordering
    // requirement and same reason (ensurePropertyAccessorFn builds the
    // bodies; ensureInitFns_ is already populated by declareFunctions, so a
    // static accessor body's own static-field access still emits its
    // §22.13 init guard).
    emitExportedStaticPropertyAccessors();
    // fix #2414: the INDEXER analogs of the two calls immediately above —
    // same ordering requirement (propGetSlot_/propSetSlot_ populated by
    // declareVtables, which also runs buildVtable's isVirtualIndexer gate).
    // Gated on `!isMainModule_` (§33.1/§33.6: a main-module executable is
    // never itself an importable artifact, so nothing can ever call a
    // cross-module indexer-accessor symbol emitted for one) — UNLIKE
    // emitExportedPropertyGetters/-Setters just above, which run
    // unconditionally. This gate is deliberate, not just an optimization:
    // probing this fix live turned up is_transitive_generic_2192's
    // `is_transitive2_reified_int_matches_2192_14_1` — a single-module,
    // no-indexer, no-import executable-build test — flipping from a
    // reproducible PASS to a reproducible FAIL whenever
    // emitExportedIndexerGetters/-Setters were called unconditionally
    // (bisected: commenting out just these two calls fixed it; the two
    // functions' own loops provably never entered their `isIndexer`
    // branch for that program, ruled out by both a stderr trace and a
    // file-write trace that logged zero indexer members across every
    // class it visited — yet the *mere execution* of the enclosing
    // no-op-outcome loop, even wrapped in nothing but dynamic_casts and
    // a vector walk, changed the unrelated test's result). That is the
    // signature of a pre-existing, latent memory-safety bug elsewhere in
    // the reified-generic descriptor/`is`-check machinery being exposed
    // by an incidental codegen-layout shift, not a logic error in the
    // code added here — filed as its own issue (see this fix's PR/commit
    // description) since chasing the root cause is a separate, larger
    // undertaking. Restricting these two calls to library builds
    // (already semantically correct — see above) happens to sidestep
    // the trigger entirely: this exact executable-build program takes
    // isMainModule_ == true, so the calls below never fire for it, while
    // every #2414 cross-module test (which compiles the exporting side
    // with `-c` / `compileObject`, isMainModule_ == false) is unaffected.
    if (!isMainModule_) {
        emitExportedIndexerGetters();
        emitExportedIndexerSetters();
    }
    // fix #2387 / fix #2400 / fix #2414: declareImportedPropertyGetters /
    // declareImportedPropertySetters / declareImportedIndexerGetters /
    // declareImportedIndexerSetters (importer-side external getter/setter
    // stubs) now run INSIDE declareVtables() itself, between the buildVtable
    // loops and Pass D — see the call site there for why.
    // fix #2864: setupBoxDescriptors() used to be called here; it now runs
    // immediately after declareVtables() (see the call site above for why).
    declareExterns();  // CG26
    // collectBoxReturnMethods()/collectBoxStorageFields() now run BEFORE
    // declareVtables() (see the call site just above computeEnumValues) so
    // that ensurePropertyAccessorFn — invoked from declareVtables (Pass D)
    // and emitExportedPropertySetters — sees a populated boxStorageFields_
    // for the auto-setter body's box-ARC branch (fix #2500).
    // fix #3020 (#1608): methodFns_/ctorFns_/disposerFns_ are POINTER-KEYED
    // unordered_maps. A pointer-keyed map's bucket order varies with the key
    // address, which varies across processes/forks (different heap layout
    // under ASLR), so emitting these bodies in iteration order made the
    // rodata global order — and therefore the GNU build-id — vary run to run.
    // Sort by the LLVM function name (a stable, deterministic string), the
    // established precedent of accessorSpecTagFor (LlvmBackend_Setup.cpp:5883,
    // "an iteration-order-dependent key would make [output] vary run to run").
    {
        std::vector<std::pair<sema::MethodSymbol*, llvm::Function*>> sorted(
            methodFns_.begin(), methodFns_.end());
        std::sort(sorted.begin(), sorted.end(),
                  [](const auto& a, const auto& b) {
                      return a.second->getName() < b.second->getName();
                  });
        for (auto& [sym, fn] : sorted) {
            emitFunctionBody(sym, fn);
        }
        // fix-forward #9457 (§22.3 / §28.3 / §28.9, v0.360): publish
        // every local method's own store-discipline mask, so the metadata
        // builder ships each exported method's choice to its importers.
        // A caller that cannot see the callee's body — an IMPORTED callee
        // — must mirror that choice exactly, and a disagreement is a
        // refcount soundness bug (the non-author review of 4f4a34741
        // measured it as REGRESSION R1). The sweep runs here, after every
        // body is emitted, so it covers the methods the loop above never
        // reached as well.
        publishLocalRefParamStoreMasks();
    }
    emittingGenericTemplateBody_ = false;  // #817: don't leak into ctors/etc.
    // fix #4933 (§11.2 / §14.1, v0.307): after every method body exists and
    // with no caller substitution active, re-point the erased itable slots
    // of a non-generic class over a concrete generic base.
    patchConcreteDerivedGenericBaseItables();
    // fix #6377 (§14.1 / §12.1 / §23.4, v0.338): the CLASS-VTABLE twin —
    // #4933 above repairs the ITABLE slots, which its repro could only
    // reach through an interface; a virtual member inherited from a
    // generic base also dispatches through the class's OWN vtable, and
    // that slot was left on the erased template.
    patchConcreteDerivedGenericBaseVtables();
    publishEnumeratorMembers();
    {
        std::vector<std::pair<sema::ConstructorSymbol*, llvm::Function*>>
            sorted(ctorFns_.begin(), ctorFns_.end());
        std::sort(sorted.begin(), sorted.end(),
                  [](const auto& a, const auto& b) {
                      return a.second->getName() < b.second->getName();
                  });
        for (auto& [sym, fn] : sorted) {
        // §2.5 / §14 (issue #328 item 1, fix #711): an IMPORTED class's
        // ctorFns_ entry is an EXTERNAL declaration — the DEFINING module
        // owns `bz$<Type>$ctor` and emitted its body there. Skip it, exactly
        // as the disposer loop below skips imported disposers. Without this,
        // an imported GENERIC class whose ctor body was exported (#662
        // Foundation C, so `cs->decl != nullptr`) had a second definition of
        // the template symbol emitted importer-side by declareImportedCtor +
        // this loop → `multiple definition of bz$Container$ctor` at link.
        // That standalone copy is also DEAD: every use of an imported
        // generic ctor goes through the per-instantiation inline path
        // (lowerNew / emitChainCall → inlineCtorBody with subst_
        // active), never a call to the unspecialized template symbol.
        if (ctx_.isImported(sym)) continue;
        emitConstructorBody(sym, fn);
        }
    }
    // fix #9499 (§22.7 / §22.8, v0.360): emit the compiled
    // PER-INSTANTIATION constructors — the escape from the generic
    // constructor-body inlining re-entrancy (a generic class whose
    // constructor body constructs an instance of its OWN class used to make
    // the compiler recurse forever and die with a SIGSEGV).
    //
    // AFTER the ctorFns_ loop above, so the compiled per-instantiation
    // bodies are lowered alongside every other constructor body. The
    // worklist re-reads its size on every iteration, so a compiled
    // constructor created while this loop runs (a constructor body that
    // asks for one while it is being lowered) is emitted as well.
    emitInstCtorBodies();
    for (auto& e : staticCtors_) {
        emitStaticConstructorBody(e.cs, e.type, e.fn);
    }
    {
        std::vector<std::pair<const sema::TypeSymbol*, llvm::Function*>>
            sorted(disposerFns_.begin(), disposerFns_.end());
        std::sort(sorted.begin(), sorted.end(),
                  [](const auto& a, const auto& b) {
                      return a.second->getName() < b.second->getName();
                  });
        for (auto& [ts, fn] : sorted) {
            // §2.5 (issue #328 item 1): an IMPORTED class's disposerFns_ entry is
            // an EXTERNAL declaration (the exporter holds the body); skip it.
            if (ctx_.isImported(ts)) continue;
            emitDisposerBody(ts, fn);
        }
    }
    // fix #3470 / §28.12 step 2: emit the physical-reclamation-only disposer
    // for each class that got one (declareFunctions gates the population).
    // Emitted HERE, in the same post-lowering pass as the ordinary
    // disposers, so no caller's `subst_` is active — the field
    // classification and base-chain resolution inside see exactly what
    // emitDisposerBody sees. Same deterministic name sort as above (#3020).
    {
        std::vector<std::pair<const sema::TypeSymbol*, llvm::Function*>>
            sorted(disposerReclaimFns_.begin(), disposerReclaimFns_.end());
        std::sort(sorted.begin(), sorted.end(),
                  [](const auto& a, const auto& b) {
                      return a.second->getName() < b.second->getName();
                  });
        for (auto& [ts, fn] : sorted) emitDisposerReclaimBody(ts, fn);
    }
    // §2.5 / §22.8 (issue #328 item 2+3): emit the exported
    // `bz$<Type>$init` body for every public non-generic class declared in
    // THIS module. (An IMPORTED type's entry in initFns_ is an external
    // declaration — emitInstanceInitFunction is a no-op for it: imported
    // types are never declared with a local init body here, only via
    // declareImportedInit at the `new` site.)
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (ts && initFns_.count(ts)) emitInstanceInitFunction(ts);
    }
    // fix #4597 (§22.16, v0.306): lower the §22.16 unchecked faces every
    // loop above minted at its `this`-receiver call sites. Here, and not
    // inside the methodFns_ loop, because a face is minted DURING a body's
    // lowering (so the loop's own iteration is already in flight) and
    // because a ctor, disposer or init body's `this`-receiver call mints
    // one too. Before finalizeVtableTable() for the reason stated there —
    // every body must be lowered before allVtables_ is closed.
    emitPendingUncheckedFaces();
    // #9203: and the owning faces that the bodies above asked for. A face can ask
    // for another of either kind.
    for (auto faces = owningReturns_->takePending(); !faces.empty();
         faces = owningReturns_->takePending()) {
        for (auto& [ms, face] : faces) emitFunctionBody(ms, face);
        emitPendingUncheckedFaces();
    }
    // #1843 / §8.6 #417: now that every method/ctor/disposer/init body has
    // been lowered, allVtables_ holds every vtable an object can carry —
    // including the per-monomorphization vt$C$specN created lazily above.
    // Materialize the real bz$vtable$table (bz_obj_is_string's whitelist).
    finalizeVtableTable();
    // FINDING [3]: malformed IR (e.g. a block with two terminators) reached
    // the optimizer as a segfault because nothing checked the IR after
    // emission. The module verifier turns such a defect into a printed
    // report instead of a crash deep in an LLVM pass.
    //
    // The corpus-surfaced malformed-IR defects this verifier originally
    // flagged (bz_string_split arg-count mismatch; dead unterminated
    // ine.null/env.null blocks; the rt.inc continue-target with no
    // terminator; the void-handler lambda defined as i32 / case+conditional
    // all-arms-diverge join blocks) are now FIXED, so the full test suite is
    // verifier-clean. The verifier therefore runs unconditionally in
    // ASSERT builds (!NDEBUG) — early detection of any future malformed-IR
    // regression — and remains opt-in via BEZEL_VERIFY_IR in release builds.
    // It stays NON-FATAL here (report-and-continue): the JIT test path uses
    // emitModule directly and is more lenient than the AOT file-emission
    // path. The AOT boundary (emitObjectFile) runs the verifier independently
    // and returns false on failure, so the driver exits non-zero (#506).
    // fix #3484 (§27.5, v0.283): every function body is complete, so the
    // dominance question boxedStorage deferred can now be answered against
    // the finished CFGs. Must run BEFORE the verifier — it is what makes the
    // exposed capture-cell holder reads well-defined.
    fixupCapturedCellHolderReads();
    // fix #8743: after every fixup that can add a use of an await result.
    retargetUnobservedObjectAwaitReads();
    // fix #11040 (§2.8.3 rule 4 / §14.1, v0.366): every body is complete, so
    // record what the one body of each member of a generic class needs of the
    // instantiation. The metadata carries it to the importers, which ask it
    // before they call that body (exportedBodyFit).
    if (module_)
        erased_body::recordUses(
            ctx_, *module_,
            // No substitution is active here: a type parameter is one that
            // every body of the module was compiled without a binding for.
            [&](const sema::TypeRef& t) {
                return isBareTypeParamRef(&t) &&
                       substLlFind(&t) == subst_.llvmTypes().end();
            },
            [&](const sema::TypeSymbol& t) -> llvm::StructType* {
                auto it = structs_.find(&t);
                return it == structs_.end() ? nullptr : it->second;
            },
            [&](const sema::Symbol& member,
                llvm::SmallVectorImpl<llvm::Function*>& bodies) {
                if (auto* ps = dynamic_cast<const sema::PropertySymbol*>(&member)) {
                    // Tag 0: the accessor under no binding (accessorSpecTag_).
                    for (bool isSet : {false, true}) {
                        auto it = propAccessorFns_.find({ps, isSet, 0u});
                        if (it != propAccessorFns_.end())
                            bodies.push_back(it->second);
                    }
                    if (auto it = indexerGetterFns_.find({ps, 0u});
                        it != indexerGetterFns_.end())
                        bodies.push_back(it->second);
                    if (auto it = indexerSetterFns_.find({ps, 0u});
                        it != indexerSetterFns_.end())
                        bodies.push_back(it->second);
                } else if (auto* ms =
                               dynamic_cast<const sema::MethodSymbol*>(&member)) {
                    auto it = methodFns_.find(const_cast<sema::MethodSymbol*>(ms));
                    if (ms->genericParams.empty() && it != methodFns_.end())
                        bodies.push_back(it->second);
                }
            });
#ifndef NDEBUG
    bool wantVerify = true;
#else
    bool wantVerify = std::getenv("BEZEL_VERIFY_IR") != nullptr;
#endif
    if (module_ && wantVerify &&
        llvm::verifyModule(*module_, &llvm::errs())) {
        llvm::errs() << "bezel codegen: IR verification failed "
                        "(malformed IR emitted; see report above)\n";
    }
    // #628 (part 1): any Error-severity diagnostic emitted during codegen
    // (e.g. "not yet implemented: codegen for this for statement", `typeof`,
    // `GetType`, `await` in a catch guard) must abort emission — return
    // nullptr so the caller sees a failed module and produces no binary.
    // The diagnostic was already printed; the module may be partially built
    // and must not be handed to the AOT/JIT paths.
    if (ctx_.diagnostics().hasErrors()) return nullptr;
    return std::move(module_);
}

bool Emitter::staticInitBaked(const sema::Symbol* m) const {
    auto it = staticInitBaked_.find(m);
    return it != staticInitBaked_.end() && it->second;
}

// per §33.1/§2.4 (#1563): a static `Main` is the native process entry
// point only when this compilation unit IS the executable's main module
// (isMainModule_). In a library build (§33.6: "a library module has no
// entry point") — which is also how a dependency module is compiled,
// §2.5 — a same-shaped `Main` is an ordinary method: no native `main`
// symbol, no argc/argv ABI, no process-boundary unwind handling. Not
// `static` (was, pre-#1563) since it now reads instance state.
//
// fix #10631 (§33.2 / §33.5, v0.361): "is the entry point" is sema's
// decision, not a NAME test. `sema::isQualifyingMain` is the §33.2
// predicate (public + static + the eight accepted signatures), and it is
// the SAME predicate `sema::checkEntryPoint` selects the program's entry
// point with — so it is READ here, not re-derived. The former name test
// (`ms->name == "Main"`) admitted EVERY static method named `Main`, and
// each of them was then lowered with the process C ABI (`main` symbol,
// `(i32 argc, ptr argv)`): an ordinary call to such a method emitted
// malformed IR, and a non-qualifying `Main` declared before the real
// entry point took the process entry over (§33.2: "a method named `Main`
// with a non-qualifying signature is an ordinary method").
bool Emitter::isMain(sema::MethodSymbol* ms) const {
    return isMainModule_ && sema::isQualifyingMain(*ms);
}

bool Emitter::isStaticField(const sema::FieldSymbol* fs) {
    for (auto mod : fs->modifiers) {
        if (mod == "static") return true;
    }
    return false;
}

bool Emitter::isStaticProperty(const sema::PropertySymbol* ps) {
    if (!ps) return false;
    for (auto mod : ps->modifiers)
        if (mod == "static") return true;
    return false;
}

// CG33 / §9.2 / §2.8.2 clause 1 (#3152): "is this member auto-property
// storage?" and "does this symbol carry an auto-property DECLARATION?" are
// two different questions, and codegen used to keep its own copy of each
// (`Emitter::isAutoProperty` / `Emitter::isAutoPropertyStorage`) beside
// sema's two. Four bodies, one question, and they drifted: sema's storage
// twin reached exactly one of sixteen call sites while the AST-only
// original kept the other fifteen.
// The definitions now live ONCE, in `sema/Symbol.hpp` — use
// `sema::isAutoPropertyStorageSymbol(m, ctx_)` for the storage question and
// `sema::hasAstAutoPropertyDecl(m)` only where the `ast::PropertyDecl`
// itself is about to be read (or where the walk is provably local).
//
// §23.1 (#743): a STATIC auto-property — the AST-only shape, but for the
// `static` form. Its backing storage is a module-level global (instance
// auto-properties use field storage); declareStatics allocates it and
// staticFieldGlobal routes the implicit get/set there.
bool Emitter::isStaticAutoProperty(const sema::Symbol* m) {
    auto* ps = dynamic_cast<const sema::PropertySymbol*>(m);
    if (!ps || ps->isIndexer) return false;
    auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
    if (!pd || pd->isIndexer ||
        pd->bodyKind != ast::PropertyBodyKind::Auto)
        return false;
    for (auto mod : ps->modifiers)
        if (mod == "static") return true;
    return false;
}

// fix #2421 (§24/§2.8.2/§2.8.3 rule 4, v0.236): the EventSymbol
// classification bits the event-dispatch path recovers from
// `ast::EventDecl` in the LOCAL path (collectInstanceStorage /
// emitOwnFieldInit / ctor-cleanup need isStatic; the ifaceEventIndex_
// index + itab$C$I BUILD loops need isAsync) are decl-dependent
// (`dynamic_cast<const ast::EventDecl*>(es->decl)`), so they always
// returned false for an IMPORTED EventSymbol (no decl crosses the module
// boundary — ModuleLoader.cpp's Event case reconstructs the symbol
// without one). An imported event was therefore silently DROPPED by every
// one of those consumers: no fieldIndex_ slot, no itable index, no itable
// entry — so cross-module Subscribe/Raise resolved to nothing and the
// handler never fired (filed as #2421, one layer past #2407's symbol
// reconstruction). These helpers mirror isAutoPropertyStorageSymbol's shape
// exactly: try the local decl-based bit first (unchanged for every LOCAL
// event); when the decl is null (an imported event), consult the wire-
// carried classification (ctx_.importedEventIsStatic/Async, set from
// MetaMember::isEventStatic/isEventAsync by ModuleLoader.cpp) instead of
// silently treating it as a non-event. A WRONG guess on either bit is a
// real hazard, not just an imprecision — it would reserve an importer-
// side itable/struct slot the exporter's real layout does not have (or
// vice versa), an itable/struct-layout MISMATCH between the two
// compilations (the exact class #2420/#2406 caught elsewhere) — so the
// wire bit is the sole safe source of truth for an imported event.
bool Emitter::eventIsStatic(const sema::EventSymbol* es) {
    if (!es) return false;
    if (auto* ed = dynamic_cast<const ast::EventDecl*>(es->decl))
        return ed->isStatic;
    if (es->decl != nullptr) return false;  // non-EventDecl decl
    return ctx_.importedEventIsStatic(es);
}

bool Emitter::eventIsAsync(const sema::EventSymbol* es) {
    if (!es) return false;
    if (auto* ed = dynamic_cast<const ast::EventDecl*>(es->decl))
        return ed->isAsync;
    if (es->decl != nullptr) return false;  // non-EventDecl decl
    return ctx_.importedEventIsAsync(es);
}

sema::TypeRef* Emitter::paramTypeOf(sema::Symbol* p) {
    auto* ps = dynamic_cast<sema::ParameterSymbol*>(p);
    if (!ps) return nullptr;
    if (ps->resolvedDeclType) return ps->resolvedDeclType;
    return ps->declType ? ctx_.resolvedType(*ps->declType) : nullptr;
}

void Emitter::noteCdNonClassThisFn(const sema::TypeSymbol* t, llvm::Function* fn) {
    if (t && fn && (t->kind == ast::TypeDeclKind::Record ||
                    t->kind == ast::TypeDeclKind::Enum ||
                    t->kind == ast::TypeDeclKind::Choice))
        cdNonClassThisFns_.insert(fn);
}

sema::ConstructorSymbol* Emitter::ctorByArity(const sema::TypeSymbol* cls,
                                              std::size_t n,
                                              const sema::ConstructorSymbol* exclude) {
    if (!cls) return nullptr;
    for (sema::Symbol* m : cls->members) {
        auto* cs = dynamic_cast<sema::ConstructorSymbol*>(m);
        if (!cs || cs->isStatic || cs == exclude) continue;
        if (cs->params.size() == n) return cs;
    }
    return nullptr;
}

// fix #3777 (§22.8 step 1 / §12.8 / §22.5 / §22.6, v0.286): `exclude` is
// the §22.10 "no self-chain" carve-out `ctorByArity` has always taken, and
// it must be threaded through EVERY arm here, not only the exact-arity one.
// `emitChainCall` now selects a `this(...)` target through this resolver
// rather than through the raw `ctorByArity`, so the fill pass below can
// reach the ENCLOSING constructor itself whenever that constructor's own
// trailing parameters are defaulted — `constructor(x: int, y: bool := false)`
// whose body writes `this(x)` fills `y` and calls itself forever. The
// exclusion is what makes the widened admission safe.
sema::ConstructorSymbol* Emitter::ctorForArgs(
    const sema::TypeSymbol* cls,
    const std::vector<ast::CallArgument>& args,
    const sema::ConstructorSymbol* exclude,
    bool chainCall) {
    if (!cls) return nullptr;
    // fix #4853 (§22.6 "Implicit conversions and tie-breaking" / §22.7,
    // v0.307): when sema's §22.6 resolution already SELECTED this `new`
    // site's constructor (`ExprTC::checkNewExprArgs` publishes it, keyed
    // by the address of `NewExpr::args` — see
    // `SemaContext::setResolvedNewCtor`), lower that constructor. The
    // search below is a proxy that cannot express §22.6's exact-match
    // ranking; re-deriving the choice with it picked the first declared
    // candidate in the argument's type class — `(a: Animal)` over an
    // exact `(d: Dog)`, and a `(n: int)` constructor, INAPPLICABLE under
    // §5.1, for a `long` argument (silent truncation). Adopted only when
    // it is a non-static constructor of `cls` itself and not `exclude`;
    // any other shape keeps the proxy. Never consulted for a chain call,
    // whose argument vector is not a `new` site's.
    if (!chainCall) {
        if (sema::ConstructorSymbol* rc = ctx_.resolvedNewCtor(&args)) {
            if (!rc->isStatic && rc != exclude) {
                for (sema::Symbol* m : cls->members)
                    if (m == rc) return rc;
            }
        }
        // fix #10672 (§22.6 *The argument's static type* / §22.7 /
        // §22.10, v0.361): a target with BOTH a §22.10 PRIMARY
        // constructor and DECLARED ones (the COMBINED form) is ranked by
        // §22.6 over all of them together — the primary is a
        // constructor (§22.7), so it is a candidate at `new C(...)` like
        // any body constructor. Sema's own ranking of that set publishes
        // its answer (`SemaContext::setNewCtorSelection`, written by
        // `ExprTC::resolvePrimaryBodyCtorOverload`); the proxy below
        // re-derives the choice from the argument's DECLARED type, so a
        // §7.4-narrowed `int?` argument — whose §22.6 STATIC type is
        // `int` — read as `int?` and selected the DECLARED `(x: int?)`
        // constructor over the exact PRIMARY `(X: int)`.
        //
        // Adopt sema's answer: the PRIMARY is the invoked constructor, so
        // this proxy must report "no explicit constructor matches" —
        // which is exactly what a null return means to every caller
        // (`directPrimaryNew`, `lowerNew`'s ctor-call section,
        // `emitChainCall`'s primary arm, and — for a RECORD — the §9.1
        // positional fast path in `buildRecordValue`).
        //
        // fix #10682 (§9.1 / §9.3 / §22.6, v0.362): the RECORD half of
        // the consult above. A RECORD's generated PRIMARY is a
        // constructor of the record, and §9.3 puts it in the SAME
        // candidate set as the body's DECLARED constructors:
        //
        //   §9.1: "For each positional record, the compiler generates: A
        //   primary constructor whose parameters are the positional
        //   fields, in declaration order."
        //   §9.3: "The auto-generated members are present and the body
        //   adds further members", and the body's constructor conflict
        //   rule is §22.6's OVERLOAD IDENTITY — "the body may not
        //   declare a constructor with the same parameter list as the
        //   auto-generated primary constructor, in §11.3's clash sense
        //   (§22.6's overload identity)". A rule that judges the two
        //   against ONE overload identity judges them by §22.6's
        //   ranking, and §22.6 ranks "constructors" (§22.7: "Multiple
        //   constructors are permitted"), not classes only.
        //
        // So the record's §22.6 winner is the invoked constructor, and
        // §22.6 *The argument's static type* decides it: "a read of a
        // binding §7.4 has narrowed non-null is of its non-nullable
        // type ... so ... `F(x: T)` beside `F(x: T?)` on a narrowed `T?`
        // argument selects `F(T)`" — the record's generated `(X: int)`
        // is EXACT at a §7.4-narrowed `int?` argument and the declared
        // `(x: int?)` only converts.
        //
        // The record's OWN lowering path reads a null `ctorForArgs`
        // answer as "the PRIMARY is the invoked constructor" too, and
        // for the same reason the class path does: `buildRecordValue`'s
        // §9.1 positional fast path IS the generated primary — the
        // primary's parameters ARE the positional fields, and the fast
        // path stores each argument into its positional field
        // (`Emitter::buildRecordValue`, LlvmBackend_Exprs2.cpp). The
        // fast path is reached exactly when no EXPLICIT constructor
        // claims the call (`explicitCs == nullptr`), the call's arity
        // is the positional-field count, and the record's body storage
        // admits it (#4039's widening, #4058's refinement).
        //
        // The VALUE half needs no separate work here: sema already
        // publishes the §22.6-static-typed read for a primary winner
        // (`ExprTC::resolvePrimaryBodyCtorOverload` publishes
        // `SemaContext::markNarrowedValueRead` for every argument bound
        // to a non-nullable primary parameter whose own type is
        // nullable), and `Emitter::lowerExpr`'s #6674 arm extracts the
        // payload for a published read — so the fast path's
        // `lowerExpr` of the narrowed argument stores the VALUE, not
        // the `{i8 hasValue; T}` carrier.
        //
        // Only a LOCAL target reaches here with a published selection: an
        // imported class's or record's `new` is lowered by
        // `checkImportedNewExprArgs`, which does not run this ranking
        // (`resolvePrimaryBodyCtorOverload` needs the local
        // `ast::TypeDecl`, which an imported type does not have), so
        // the table holds no entry for it and the proxy keeps its
        // answer.
        if ((cls->kind == ast::TypeDeclKind::Class ||
             cls->kind == ast::TypeDeclKind::Record) &&
            ctx_.newCtorSelection(&args) ==
                sema::SemaContext::NewCtorSelection::Primary)
            return nullptr;
    }
    // fix #3760 (§22.10 / §12.8 / §22.8, v0.287): a SINGLE explicit
    // constructor whose arity matches the chain call still has to
    // type-match the call's positional args before we can adopt it as
    // the chain target. The pre-#3760 path returned the only arity-
    // match unconditionally, which let `this(int)` from a (a, b) ctor
    // in `class C(x: int)` bind to an arity-1 (s: string) sibling
    // whose first param is a string and the call's first arg is an
    // int. The (s) ctor then chains `this(int, int)` back to the (a,
    // b) ctor, and the two form a closed loop — overflow at run time.
    // The fix factors the type-class check (the same one the >1
    // branch below already runs) into a small lambda that the ==1
    // arm also consults, so a single sibling whose types disagree
    // with the call's args is REJECTED and the caller falls through
    // to the §22.10 primary arm (line 12189) when the class has one,
    // or to the default-arity fill arm otherwise.
    auto typeClassOf = [&](const sema::TypeRef* t) -> int {
        if (!t) return -1;
        using P = sema::PrimitiveType;
        // Nullable-vs-non-nullable compatibility (fix #3760, follow-up):
        // a non-nullable primitive VALUE (`int`) and its `?` form (`int?`)
        // are the same typeClass for ctor-selection purposes — a primitive
        // is a value, not a reference, and `T?` at `T = int` admits an
        // `int` argument silently. Returning 3 for nullable primitives
        // here would reject `new B<int>(5)` against `constructor(u: T?)`
        // (the #3501 N6 control), where the arg class is 1 and the param
        // class would be 3 — the only arity-match in the class, so my
        // ==1 arm would null-out `ctorForArgs` and the call would be
        // silently dropped.
        //
        // For NAMED types the nullable flag still matters: a `T?` named
        // reference can carry null and an arg of a non-nullable named
        // type is fine, but a non-null `T` (nullable=false) cannot accept
        // an arg whose declared type is `T?`. The pre-#3760 >1 arm
        // encoded this by mapping `nullable=true` to class 3 and the
        // non-nullable named to class 3 too (kind == Named → 3), so the
        // both-named case agreed; this fix keeps that behaviour for
        // NAMED while flattening the primitive nullability. (Both named
        // forms resolve to class 3, so the nullable distinction is moot
        // for the class returned — `isNullable` is unused above; the
        // comment is kept so the next reader knows why the primitive
        // branch below diverged from the pre-#3760 nullable-early
        // shortcut.)
        (void)t->nullable;  // see NAMED branch — nullable is informational only
        if (t->kind == sema::TypeRef::Kind::Function) return 3;
        if (t->kind == sema::TypeRef::Kind::Primitive) {
            switch (t->primitive) {
            case P::Bool:   return 0;
            case P::Char:   return 1; // char is i32 in LLVM
            case P::Int:   case P::Long:   case P::Byte:
            case P::SByte: case P::Short:  case P::UShort:
            case P::UInt:  case P::ULong:  return 1;
            case P::Float:  return 2;
            case P::Double: case P::Decimal: return 2;
            // fix #4822 (§5.1 / §22.6 stage 3, v0.307): `string` is its
            // OWN class, not the Named class 3. No class, record or
            // interface value converts to `string` (§5.1), and `string`
            // converts to no Named type but `IComparable<string>` /
            // `IEquatable<string>` (the relaxed pass's boxing arm). Filed
            // under 3, a class-typed argument "matched" a `string`
            // parameter: `new H(sq)` picked `(s: string)` over the
            // applicable `(s: IShape, k: int := 2)` and read the `Sq`
            // object as a string.
            case P::String: return 4; // regardless of nullable
            default: return -1;
            }
        }
        if (t->kind == sema::TypeRef::Kind::Named) {
            // A `T` generic parameter is referenced through a TypeRef
            // whose `declaration` is a GenericParamSymbol — a Symbol,
            // not a TypeSymbol. `dynamic_cast<TypeSymbol*>` returns
            // null on a generic parameter, so the call below reports
            // `-1` for "unknown / don't care" and the type-class check
            // accepts any arg type — the same fallback the >1 branch
            // already relied on for these shapes pre-#3760. Without
            // this, `base(n)` from `class IntBox: Box<int>` chains to
            // `Box<T>::constructor(v: T)` and the typeClass verdict
            // (`Named` → 3 vs `Int` → 1) rejects the only arity-match,
            // so the call is silently dropped.
            if (dynamic_cast<const sema::TypeSymbol*>(t->declaration))
                return 3;  // named: class 3 either way
            return -1;
        }
        return -1;
    };
    // fix #4790 (§22.5 "Optional parameters and named arguments" / §22.6
    // stage 3, v0.307): the parameter TYPE at slot `pi` of `cs`, resolved
    // the same both-sources way #3760's original `localParamType` always
    // has — the local AST when `cs` carries an `ast::ConstructorDecl`
    // (`cd->params[pi].type`, resolved via `ctx_.resolvedType`), falling
    // back to the imported `ParameterSymbol::resolvedDeclType`/`declType`.
    // Pulled out of `ctorTypeMatches` (which used to nest an identical
    // lambda, capturing its OWN `cs` parameter) so the generalized
    // defaulted-candidate check below — over a constructor whose arity
    // EXCEEDS the call's argument count, a shape `ctorTypeMatches` itself
    // refuses outright via its `cs->params.size() != args.size()` guard —
    // can ask the identical question about a DIFFERENT `cs`.
    auto paramTypeAt = [&](sema::ConstructorSymbol* cs,
                           std::size_t pi) -> const sema::TypeRef* {
        if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl)) {
            if (pi < cd->params.size() && cd->params[pi].type)
                return ctx_.resolvedType(*cd->params[pi].type);
        }
        if (pi < cs->params.size()) {
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(cs->params[pi]);
            // Prefer the already-resolved `resolvedDeclType` (filled
            // by sema for an inferred-typed lambda param) when
            // available; fall back to resolving `declType` (the AST
            // type). `ps->declType` is `const ast::Type*` here —
            // ParameterSymbol's own field shadows the inherited
            // `Symbol::declType` (a `sema::TypeRef*`).
            if (ps) {
                if (ps->resolvedDeclType) return ps->resolvedDeclType;
                if (ps->declType) return ctx_.resolvedType(*ps->declType);
            }
        }
        return nullptr;
    };
    // fix #4790 (§22.6 stage 3, v0.307): does call argument `arg`
    // type-match parameter slot `pi` of `cs`? The exact per-argument rule
    // `ctorTypeMatches` applied inline before this fix (the #3760
    // null-vs-nullable follow-up; the #4046 §5.1 int-family→floating
    // widening) — pulled out so the exact-arity check and the
    // generalized defaulted-candidate check below apply IDENTICALLY.
    // #4790's own defect was these two disagreeing: the exact-arity arm
    // type-checked a bound argument and the defaulted-fill arm
    // (`argsCanFill`/`argsCanFillSymbolic`, LlvmBackend_Assign.cpp) never
    // did.
    //
    // fix #4790 rework (§5.1 / §14.2 clause 5 / §22.6 stages 3 + 5,
    // v0.307): the class comparison below is a RANKING proxy, not a model
    // of §5.1. Used alone as an applicability gate (as the first #4790
    // commit did) it made `ctorForArgs` return null for calls sema had
    // accepted through a §5.1 conversion it does not model — a primitive
    // boxed into the builtin interface it conforms to (`new C(5)` against
    // `constructor(v: IComparable<int>, k: int := 7)`), or `null` into a
    // type-parameter slot (`new Box<string?>(null)` against
    // `constructor(v: T, k: int := 9)`) — and the `new` silently
    // zero-filled the object. The search therefore runs in two passes
    // (`relaxedPass`, below): the STRICT pass is the class comparison,
    // which keeps every same-class candidate ahead of a converting one
    // (§22.6 stage 5's exact-match preference: `(n: int)` still beats a
    // sibling `(v: IComparable<int>)` for `new C(5)` whatever their
    // declaration order); only when it finds nothing does the RELAXED
    // pass also admit the §5.1 conversions the class proxy cannot see.
    //
    // fix #4853 (§22.6 stage 5 "exact beats converting" / §5.1, v0.307):
    // two tiers now run BEFORE that strict pass, for every call sema did
    // not resolve for us (a chain call, a class with a §22.10 primary, an
    // imported class, an undecidable overload set):
    //   * `Exact` — a candidate is admitted only when every supplied
    //     argument's static type IS its parameter type. Such a candidate
    //     is better-or-equal at every position than any other applicable
    //     one, so it is §22.6's winner (the three arms' order supplies the
    //     defaulted-arity tie-break among exact candidates);
    //   * `NoNarrow` — the class proxy minus a numeric pair that is not a
    //     §5.1 widening (`long` → `int`, `double` → `float`), so a
    //     converting candidate §5.1 admits outranks one it does not.
    // The later tiers keep the pre-#4853 verdicts (the `Proxy` tier also
    // admits an integer CONSTANT narrowed by value, which the proxy cannot
    // tell from a run-time narrowing), so these tiers only ever change
    // WHICH admitted candidate is chosen, never whether one is.
    enum class Tier { Exact, NoNarrow, Proxy, Relaxed };
    Tier tier = Tier::Proxy;
    bool relaxedPass = false;
    // fix #4853: exact static-type identity for the `Exact` tier —
    // deliberately narrower than `sema::typeRefEqual` (which compares a
    // Named ref by `declaration` alone, so every generic parameter and
    // builtin head compares equal): a primitive pair, or a non-generic
    // Named pair with the same resolved declaration, same nullability.
    // Anything else is "not provably exact" and waits for a later tier.
    auto exactType = [](const sema::TypeRef* a,
                        const sema::TypeRef* b) -> bool {
        if (!a || !b || a->kind != b->kind || a->nullable != b->nullable)
            return false;
        if (a->kind == sema::TypeRef::Kind::Primitive)
            return a->primitive != sema::PrimitiveType::None &&
                   a->primitive == b->primitive;
        if (a->kind == sema::TypeRef::Kind::Named)
            return a->declaration && a->declaration == b->declaration &&
                   a->genericArgs.empty() && b->genericArgs.empty();
        return false;
    };
    auto isNumericPrim = [](const sema::TypeRef* t) -> bool {
        if (!t || t->kind != sema::TypeRef::Kind::Primitive) return false;
        using P = sema::PrimitiveType;
        switch (t->primitive) {
        case P::SByte: case P::Byte: case P::Short: case P::UShort:
        case P::Int:   case P::UInt: case P::Long:  case P::ULong:
        case P::Char:  case P::Float: case P::Double: case P::Decimal:
            return true;
        default:
            return false;
        }
    };
    // §14.2 clause 5 / §5.1 / stdlib §9.1–§9.5 (v0.307): a primitive
    // value boxes into the builtin `IComparable<P>` / `IEquatable<P>` at
    // its own type exactly (non-nullable type argument; `bool` has
    // `IEquatable<bool>` only). The codegen spelling of sema's
    // `ExprTC::primitiveBoxesIntoBuiltinIface` (ExprTypecheck.cpp), which
    // is private to sema's typechecker.
    auto primitiveBoxesInto = [](const sema::TypeRef* from,
                                 const sema::TypeRef* to) -> bool {
        if (!from || !to || from->kind != sema::TypeRef::Kind::Primitive ||
            from->nullable || to->kind != sema::TypeRef::Kind::Named ||
            !to->declaration ||
            to->declaration->kind != ast::TypeDeclKind::Interface ||
            !to->declaration->isSynthesizedBuiltinInterface ||
            to->genericArgs.size() != 1 || !to->genericArgs[0])
            return false;
        const bool isCmp = to->declaration->name == "IComparable";
        const bool isEq = to->declaration->name == "IEquatable";
        if (!isCmp && !isEq) return false;
        if (from->primitive == sema::PrimitiveType::Object) return false;
        if (isCmp && from->primitive == sema::PrimitiveType::Bool)
            return false;
        const sema::TypeRef* targ = to->genericArgs[0];
        return targ->kind == sema::TypeRef::Kind::Primitive &&
               !targ->nullable && targ->primitive == from->primitive;
    };
    // Does argument expression `argExpr` type-match a slot of type
    // `paramTy`? Shared by the explicit-constructor slots
    // (`slotTypeMatches`) and the §22.10 primary-parameter slots
    // (`primaryStrictlyApplicable`, below).
    auto argMatchesParamType = [&](const ast::Expr* argExpr,
                                   const sema::TypeRef* paramTy) -> bool {
        if (!argExpr) return true;
        auto* argTy = ctx_.exprType(*argExpr);
        bool argIsNull =
            dynamic_cast<const ast::NullLiteralExpr*>(argExpr) != nullptr;
        // fix #4853: the `Exact` tier admits identity only (a `null`
        // literal is never exact — it converts).
        if (tier == Tier::Exact)
            return !argIsNull && exactType(argTy, paramTy);
        int paramCls = typeClassOf(paramTy);
        // fix #3760 follow-up: a `null` arg against a NULLABLE param is a
        // valid match — a `null` literal carries no typeClass information
        // of its own, so a bare class comparison would reject `new
        // B(null)` against `constructor(n: int?)` even though the
        // parameter clearly admits null.
        //
        // fix #4790 rework (§5.1 / §7, v0.307): `null` also converts to
        // every REFERENCE slot class (Named/function 3, `string` 4 — the
        // pre-rework verdict, unchanged) and to a TYPE-PARAMETER slot
        // (class -1: `T` is instantiated at a nullable type for sema to
        // have accepted the call — `new Box<string?>(null)`). The
        // pre-rework `argCls == paramCls` compared null's 3 against the
        // type parameter's -1 and rejected the only candidate. Only a
        // non-nullable value-primitive slot (bool/integral/floating)
        // rejects it.
        if (argIsNull) {
            if (paramTy && paramTy->nullable) return true;  // null -> nullable param
            return paramCls == 3 || paramCls == 4 || paramCls == -1;
        }
        int argCls = typeClassOf(argTy);
        // Relaxed pass only: the §5.1 / §14.2 clause 5 boxing conversion
        // the class proxy files under a mismatch (primitive 0/1/2/4 vs
        // interface 3).
        if (relaxedPass && primitiveBoxesInto(argTy, paramTy)) return true;
        if (argCls != -1 && paramCls != -1 && argCls != paramCls) {
            // fix #4046 (§5.1, v0.294): the §5.1 implicit-conversion
            // table admits `int` → `float`/`double`/`decimal` (and every
            // other integer-typed source → the same three floating-class
            // targets), so an integer-typed ARGUMENT against a
            // floating-typed PARAMETER is a legal source position; every
            // other class mismatch (including the reverse, decimal arg
            // against int param) is rejected.
            if (argCls == 1 && paramCls == 2) return true;
            return false;
        }
        // fix #4853 (§5.1, v0.307): the `NoNarrow` tier rejects a numeric
        // pair that is neither identity nor a §5.1 widening-table row.
        if (tier == Tier::NoNarrow && isNumericPrim(argTy) &&
            isNumericPrim(paramTy) &&
            argTy->primitive != paramTy->primitive &&
            !sema::primitiveImplicitlyWidens(argTy->primitive,
                                             paramTy->primitive))
            return false;
        return true;
    };
    // fix #5081 (§22.3 / §22.6, v0.307): scoped opt-in read by
    // `slotTypeMatches` below — when true, it enforces ref/out
    // applicability for a NEW-site call too, not only a chain call. Set
    // (and reset) only around the arity>1 arm further down; see the fix
    // #4924 comment just below for why the check exists at all, and the
    // fix #5081 comment at that arm for the scoping rationale.
    bool enforceRefOutAtNewSite = false;
    // fix #4924 (§22.3 / §22.6, v0.307): at a `this(...)` / `base(...)`
    // chain call (`chainCall`) the call-site `ref`/`out` modifier is part
    // of APPLICABILITY — a `ref` formal is filled only by a `ref`
    // argument, an `out` formal only by an `out`-family one, any other
    // formal only by an argument with neither. Without it, `this(n, 5)`
    // beside `(ref y: int, x: int)` and `(y: long, x: int)` took the FIRST
    // type-class match, the inapplicable `ref` overload (printed `R5,3`,
    // not `V5,3`). The predicate is sema's own (`callSiteRefOutMatches`,
    // the one #4905's chain-call check uses), so the pick is always a
    // candidate that check admits: it accepts a chain only when some
    // binding candidate, or the modifier-free primary list, matches.
    // Every return of `searchOnce` goes through this per-slot check.
    //
    // fix #5081 (§22.3 / §22.6, v0.307): a `new`-site call has the SAME
    // gap when TWO OR MORE explicit constructors share the call's arity
    // (`enforceRefOutAtNewSite`, applied at that arm below only) — such a
    // call reaches this proxy tier only when sema declined to resolve it
    // (a call-site `ref`/`out` modifier on one of its own arguments makes
    // `ExprTC::checkNewExprArgs` return early), so this ranking is the
    // ONLY thing that picks among the candidates. It is deliberately NOT
    // extended to the arity==1 arm just below it, or to the §22.10
    // primary-vs-explicit-ctor interaction (`primaryStrictlyApplicable`):
    // a combined-form record's single explicit constructor competing
    // with its auto-generated primary (#4805) turns on the still-open
    // §9.3 "same parameter list" ruling (#4775 Q1), and applying the
    // filter there would flip the pinned row
    // `rec_ref_ctor_4805.combined_form_literal_arg_rejects_clean_22_3`
    // from reject to accept — out of scope here; see #5081's issue text.
    auto slotTypeMatches = [&](sema::ConstructorSymbol* cs, std::size_t pi,
                               const ast::CallArgument& arg) -> bool {
        if ((chainCall || enforceRefOutAtNewSite) &&
            !sema::callSiteRefOutMatches(
                arg.modifier, sema::formalParamModifier(*cs, pi)))
            return false;
        return argMatchesParamType(arg.value.get(), paramTypeAt(cs, pi));
    };
    auto ctorTypeMatches = [&](sema::ConstructorSymbol* cs) -> bool {
        if (cs->params.size() != args.size()) return false;
        // fix #4722 (b) (§22.5 "Optional parameters and named arguments"
        // / §9.3 / §22.6, v0.307): compare each argument against the
        // parameter it BINDS to, not the parameter at its call-site
        // index. §22.5 binds a positional argument to the next
        // positional slot and a named argument to the parameter of that
        // name, "in any order after positional arguments". The pre-fix
        // check paired `args[i]` with `params[i]`, so `new P(n := 4,
        // label := "abc")` against `constructor(label: string, n: int)`
        // compared the int `4` with `label: string`, rejected the only
        // candidate sema had accepted, and the `new` failed to lower (or
        // — through `lowerLocalDecl`'s #2434 fallback — silently
        // zero-filled the record). A name that matches no parameter, or
        // a slot bound twice, makes the candidate inapplicable, the same
        // answer `argsCanFill`/`argsCanFillSymbolic` give.
        std::vector<std::size_t> boundParam(args.size());
        {
            std::vector<bool> filled(args.size(), false);
            std::size_t pos = 0;
            for (std::size_t ai = 0; ai < args.size(); ++ai) {
                std::size_t idx = args.size();
                if (args[ai].name.empty()) {
                    idx = pos++;
                } else {
                    for (std::size_t j = 0; j < args.size(); ++j)
                        if (sema::formalParamName(*cs, j) == args[ai].name) {
                            idx = j;
                            break;
                        }
                }
                if (idx >= args.size() || filled[idx]) return false;
                filled[idx] = true;
                boundParam[ai] = idx;
            }
        }
        // fix #4790: per-slot type check factored into `slotTypeMatches`
        // above (was inlined here; #3760 / #4046's rules unchanged).
        for (std::size_t pi = 0; pi < args.size(); ++pi) {
            if (!slotTypeMatches(cs, boundParam[pi], args[pi])) return false;
        }
        return true;
    };
    // fix #4790 (§22.5 stage 1 + §22.6 stage 3, v0.307): is `cs`
    // APPLICABLE to `args` when its arity may EXCEED `args.size()` (the
    // rest defaulted)? Every argument must bind to a distinct slot (the
    // same rule `argsCanFillSymbolic`/`argsCanFill` check), every unbound
    // slot must have a default, and every BOUND slot's argument must
    // type-match (`slotTypeMatches` above) — the rule sema's own
    // `bindArgsToParams` + `resolveOverload` pipeline applies
    // (ExprTypecheck_Calls.cpp). Before this fix the defaulted-candidate
    // search (the trailing loop below) checked binding only, so a
    // same-named, WRONG-typed candidate at a DIFFERENT arity could shadow
    // an applicable defaulted sibling (silent zero-fill, #4790 repro A:
    // `new C(x := 5)` against `constructor(x: string)` beside
    // `constructor(x: int, y: int := 0)`) or, with three equal-arity
    // siblings, get selected outright over the correct one (IR-verifier
    // failure, #4790 repro D).
    auto ctorApplicableWithDefaults =
            [&](sema::ConstructorSymbol* cs) -> bool {
        const std::size_t n = sema::formalParamCount(*cs);
        std::vector<int> argForSlot(n, -1);
        std::vector<bool> filled(n, false);
        std::size_t pos = 0;
        for (std::size_t ai = 0; ai < args.size(); ++ai) {
            std::size_t idx;
            if (args[ai].name.empty()) {
                if (pos >= n) return false;
                idx = pos++;
            } else {
                idx = n;
                for (std::size_t j = 0; j < n; ++j)
                    if (sema::formalParamName(*cs, j) == args[ai].name) {
                        idx = j;
                        break;
                    }
                if (idx >= n) return false;
            }
            if (filled[idx]) return false;
            filled[idx] = true;
            argForSlot[idx] = static_cast<int>(ai);
        }
        for (std::size_t j = 0; j < n; ++j)
            if (!filled[j] && !sema::formalParamHasDefault(*cs, j))
                return false;
        for (std::size_t j = 0; j < n; ++j) {
            if (argForSlot[j] < 0) continue;  // defaulted: nothing supplied
            if (!slotTypeMatches(
                    cs, j, args[static_cast<std::size_t>(argForSlot[j])]))
                return false;
        }
        return true;
    };
    // fix #4790 rework (§22.10 / §22.5, v0.307): is the §22.10 PRIMARY
    // constructor applicable to `args` at the strict tier? Bound like
    // `ctorApplicableWithDefaults` over the positional-field view
    // (`recordPositionalFieldSymbols`, both sources — a local `posParam`
    // or #2516's synthetic imported one), each bound slot type-checked
    // against `storageComponentType` (null → unknown → admitted).
    auto primaryStrictlyApplicable = [&]() -> bool {
        // fix #4924 (§22.3, v0.307): a primary parameter is never
        // `ref`/`out`, so under a chain call a `ref`/`out` argument makes
        // the primary inapplicable — the modifier-free primary list
        // #4905's sema check matches against. Checked over EVERY argument
        // up front: both bind-primary exits (the #4852 short-circuit in
        // `searchOnce` and the post-strict check below it) go through this
        // lambda, and with a defaulted tail on the explicit sibling
        // (`constructor(ref y: int, k: int := 7)` vs `class B(p: int)`) the
        // `ref` argument is otherwise bound to slot `p` and type-matches.
        if (chainCall)
            for (const ast::CallArgument& a : args)
                if (!sema::callSiteRefOutMatches(a.modifier, ""))
                    return false;
        const std::vector<const sema::Symbol*> pf =
            sema::recordPositionalFieldSymbols(cls);
        const std::size_t n = pf.size();
        auto paramOf = [&](std::size_t j) -> const ast::Param* {
            auto* fs = dynamic_cast<const sema::FieldSymbol*>(pf[j]);
            return fs ? fs->posParam : nullptr;
        };
        std::vector<int> argForSlot(n, -1);
        std::size_t pos = 0;
        for (std::size_t ai = 0; ai < args.size(); ++ai) {
            std::size_t idx = n;
            if (args[ai].name.empty()) {
                idx = pos++;
            } else {
                for (std::size_t j = 0; j < n; ++j)
                    if (pf[j] && pf[j]->name == args[ai].name) {
                        idx = j;
                        break;
                    }
            }
            if (idx >= n || argForSlot[idx] >= 0) return false;
            argForSlot[idx] = static_cast<int>(ai);
        }
        for (std::size_t j = 0; j < n; ++j) {
            if (argForSlot[j] >= 0) {
                const std::size_t ai = static_cast<std::size_t>(argForSlot[j]);
                if (!argMatchesParamType(
                        args[ai].value.get(),
                        pf[j] ? sema::storageComponentType(pf[j], ctx_)
                              : nullptr))
                    return false;
                continue;
            }
            const ast::Param* pp = paramOf(j);
            if (!pp || (!pp->defaultValue && pp->defaultText.empty()))
                return false;
        }
        return true;
    };
    // fix #4790 rework: ONE search, run up to twice (strict, then
    // relaxed — see `relaxedPass` above). Its three arms are unchanged.
    auto searchOnce = [&]() -> sema::ConstructorSymbol* {
        // If exactly one constructor matches by arity, use it directly —
        // but ONLY after the type check above confirms its params agree
        // with the call's args (the #3760 fix).
        //
        // fix #4779 (§22.5 "Optional parameters and named arguments" / §22.6
        // stage 1, v0.307): an equal-arity candidate is not thereby
        // applicable. A named argument that names none of its parameters
        // leaves it INAPPLICABLE — §22.5 binding precedes arity-equal type
        // matching — so resolution continues to the defaulted candidates in
        // the fill loop below.
        //
        // fix #4790 (§22.5 / §22.6 stages 1 + 3, v0.307): #4779 still kept
        // #3760's null for a candidate whose names DO bind but whose type
        // classes disagree, returning IMMEDIATELY instead of continuing —
        // which was wrong whenever a DEFAULTED sibling also binds these
        // names: `new C(x := 5)` against `constructor(x: string)` beside
        // `constructor(x: int, y: int := 0)` bound `x` to the arity-1
        // sibling's own `x` (names agree), failed the type check (int vs
        // string), and returned null right here — the `new` silently
        // zero-filled the object, never reaching the applicable defaulted
        // sibling below. A type mismatch now ALWAYS falls through, whether or
        // not the names bind, to the search below — which applies the
        // IDENTICAL type check (`ctorApplicableWithDefaults`) to every other
        // candidate, so the #3760 self-chain scenario (no OTHER candidate
        // applies either) still ends in null, exactly as before.
        if (ctorArityCount(cls, args.size(), exclude) == 1) {
            if (auto* exact = ctorByArity(cls, args.size(), exclude)) {
                if (ctorTypeMatches(exact)) return exact;
            }
        }
        // Multiple constructors with same arity: resolve by LLVM type
        // matching. Lower each arg, check if the lowered type matches
        // the constructor's parameter type. Use the sema type of each
        // arg (ptr for class/string, i32 for int, etc.) to discriminate.
        if (ctorArityCount(cls, args.size(), exclude) > 1) {
            // Collect candidate ctors with matching arity.
            std::vector<sema::ConstructorSymbol*> candidates;
            for (sema::Symbol* m : cls->members) {
                auto* cs = dynamic_cast<sema::ConstructorSymbol*>(m);
                if (!cs || cs->isStatic || cs == exclude) continue;
                if (cs->params.size() == args.size()) candidates.push_back(cs);
            }
            // For each candidate, check if positional arg sema types are
            // compatible with param sema types. The same `ctorTypeMatches`
            // helper the ==1 arm uses (#3760) — sharing keeps the two paths
            // from drifting on what "type match" means.
            //
            // fix #5081 (§22.3 / §22.6, v0.307): enforce ref/out
            // applicability here too (`enforceRefOutAtNewSite`, see the
            // declaration above) — a `new`-site call with 2+ same-arity
            // explicit candidates reaches this arm only when sema
            // declined to resolve it, so this loop is the only ranking
            // that ever runs for it. Pre-fix it ignored ref/out entirely,
            // so `new J(ref n, 6)` against `constructor(ref y: int, x:
            // int)` / `constructor(y: long, x: int)` picked whichever
            // candidate's TYPES matched first by declaration order
            // (`V6,3` with the value ctor declared first, `R6,3` with it
            // declared second) — silent wrong code, since only the `ref`
            // candidate is ever applicable to a `ref`-modified argument.
            enforceRefOutAtNewSite = true;
            sema::ConstructorSymbol* refOutRanked = nullptr;
            for (auto* cs : candidates) {
                if (ctorTypeMatches(cs)) { refOutRanked = cs; break; }
            }
            enforceRefOutAtNewSite = false;
            if (refOutRanked) return refOutRanked;
            // fix #4790 (§22.5 / §22.6 stage 3, v0.307): #4779's own
            // fallback here — "first candidate that binds by NAME" — is
            // REMOVED. It had the identical defect the ==1 arm had above:
            // binding without a type check. Three equal-arity siblings
            // `(z: int)`, `(x: string)`, and (at a DIFFERENT arity)
            // `(x: int, y: int := 0)`: `new C(x := 5)` fell through both
            // loops above (no perfect type match at arity 1) and this
            // fallback adopted `(x: string)` — binds `x` by name, but the
            // caller passed an `int` — which the caller then lowered as if
            // it were a `string` slot: `bezelc: codegen error: IR
            // verification failed` (repro D). No fallback belongs here at
            // all: resolution falls through to the defaulted-fill search
            // below, which performs the SAME name-binding test this fallback
            // did (`ctorApplicableWithDefaults`) PLUS the type check it
            // lacked.
        }
        // fix #4852 (§22.6 "defaulted-arity tie-break", v0.307): the loop
        // just below is the ONLY one of `searchOnce`'s three arms that can
        // select a candidate which fills one or more §22.5 defaults — the
        // ==1 and >1 arms above only ever return a candidate whose OWN
        // arity equals `args.size()` exactly, so they fill none. When the
        // class also has a §22.10 primary constructor whose own arity
        // equals `args.size()` exactly (so it fills no default either) and
        // which is strictly applicable, §22.6's tie-break prefers the
        // primary over anything this loop could only reach by filling a
        // default — it is trivially "better-or-equal at every
        // supplied-argument position" since it needs none of them
        // defaulted. Consulting `primaryStrictlyApplicable` only after
        // `searchOnce()` returns null (as the #4790 rework originally had
        // it, further down in `ctorForArgs`) never reaches this rule once
        // this loop already has a defaulted hit in hand: `class C(x:
        // int)` with `constructor(x: int, k: int := 7) this(x + 100);` —
        // `new C(5)` reached this loop, matched the sibling via
        // `ctorApplicableWithDefaults` (k defaulted), and returned it,
        // printing 105 where the primary's 5 is correct (#4852). This also
        // corrects the identical mis-selection when no OTHER sibling is
        // present (`ctorArityCount` never even reaches 1, so only this
        // loop ever runs) — a pre-existing instance of the same gap; see
        // #4838 (record primary vs. body ctor).
        if (cls->hasPositionalFields &&
            sema::recordPositionalFieldSymbols(cls).size() ==
                args.size() &&
            primaryStrictlyApplicable())
            return nullptr;
        for (sema::Symbol* m : cls->members) {
            auto* cs = dynamic_cast<sema::ConstructorSymbol*>(m);
            if (!cs || cs->isStatic || cs == exclude) continue;  // fix #3777
            // fix #3082 (§22.5 / §2.8.2, v0.244): the previous `dynamic_cast
            // <ast::ConstructorDecl*>` gate made this fallback unreachable for
            // every IMPORTED constructor (the #2374 shape — the dep never
            // ships the AST), so an imported constructor with a default
            // parameter, called with fewer arguments, returned null here and
            // the ctor-arg call was never emitted. Lift the gate: a local
            // ctor still uses the AST-level `argsCanFill` (its `cd->params`
            // carries the real `ast::Expr` defaults, which a `Param`-list
            // binder can reference); an imported ctor uses the
            // `ParameterSymbol`-level predicate `formalParamHasDefault` over
            // `argsCanFillSymbolic`, the per-slot counterpart that reads
            // `ParameterSymbol::hasDefault` (fix #3178 carried the predicate
            // off the wire). Both rules admit an omitted trailing default
            // and reject every other shape the same way the call site does.
            //
            // fix #4790 (§22.5 / §22.6 stage 3, v0.307): `argsCanFill`/
            // `argsCanFillSymbolic` alone answer only §22.5 binding —
            // whether names/positions fill every slot with the rest
            // defaulted. Neither ever checked whether a BOUND slot's
            // argument type-matches, so a same-named, wrong-typed candidate
            // passed this gate exactly like one that both binds AND
            // type-matches (#4790's repro A/D — see `ctorApplicableWithDefaults`
            // above). ANDing it in re-derives the identical §22.5 binding (so
            // this loop's verdict is unchanged for any candidate the bind
            // check alone already rejected) and adds the §22.6 stage-3 check
            // `ctorTypeMatches` already applies at exact arity.
            if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl)) {
                if (argsCanFill(cd->params, args) &&
                    ctorApplicableWithDefaults(cs))
                    return cs;
                continue;
            }
            if (argsCanFillSymbolic(*cs, args) &&
                ctorApplicableWithDefaults(cs))
                return cs;
        }
        return nullptr;
    };
    // fix #4853: the `Exact` and `NoNarrow` tiers are skipped for a `new`
    // site whose arguments carry a call-site `ref`/`out` (or a discard):
    // those modifiers are checked per slot only for a chain call
    // (`slotTypeMatches`, #4924; the `new`-site half awaits #4949), so a
    // tier that preferred a type-exact candidate could newly prefer one
    // whose modifiers do not match. Such a call keeps the pre-#4853 pick.
    bool anyModifier = false;
    for (const ast::CallArgument& a : args)
        if (!a.modifier.empty() || a.isDiscard) anyModifier = true;
    for (Tier t : {Tier::Exact, Tier::NoNarrow, Tier::Proxy}) {
        if (t != Tier::Proxy && anyModifier && !chainCall) continue;
        tier = t;
        if (sema::ConstructorSymbol* hit = searchOnce()) return hit;
        // fix #4790 rework (§22.10 / §22.6 stage 5, v0.307): for a class
        // with a §22.10 primary constructor a null result MEANS "the call
        // binds the primary" (`directPrimaryNew`, `emitChainCall`'s
        // primary arm) — the primary has no `ConstructorSymbol` of its
        // own. When the primary is applicable to these arguments at the
        // STRICT tier, it outranks any explicit constructor the relaxed
        // pass could only reach through a boxing conversion (§22.6 stage 5
        // exact-match preference), so the strict null stands. fix #4853:
        // the same holds tier by tier — a primary exact where every
        // explicit candidate converts wins at the `Exact` tier.
        if (cls->hasPositionalFields && primaryStrictlyApplicable())
            return nullptr;
    }
    tier = Tier::Proxy;
    relaxedPass = true;
    sema::ConstructorSymbol* relaxed = searchOnce();
    relaxedPass = false;
    return relaxed;
}

bool Emitter::hasEnsuresClause(const sema::MethodSymbol* ms) {
    // SEAM-DEBT: #5253 an imported callee has no decl; answers the conservative "yes" (no release)
    auto* md = ms ? dynamic_cast<const ast::MethodDecl*>(ms->decl) : nullptr;
    if (!md) return true;  // unknown: conservatively "yes" (no release)
    for (const auto& c : md->contractClauses)
        if (c.kind == ast::ContractClause::Kind::Ensures) return true;
    return false;
}

// fix #8764 (§28.9, v0.359): the constructor twin of the method overload
// above — §22.16 gives a constructor an `ensures` clause too ("`ensures`
// over a constructor evaluates at body completion"), and the COMPILER runs
// that epilogue AFTER the body's scope-end disposals (spec §22.16's
// normal-return-edge row and Appendix C.15 put it BEFORE — an observable
// divergence, held as an open spec-question), so a parameter it reads must
// keep its reference. Same conservative answer for an unknown callee.
//
// The parameter is the DECL, not the symbol: `emitConstructorBody` already
// holds the `ast::ConstructorDecl*` its `cs->decl` produced (and returns
// early when it is not a constructor decl), so the caller's `cd` IS this
// function's `cd` — the answer is unchanged. Taking the decl instead of
// the symbol keeps this file's class-3 imported-symbol read count where it
// was: a `Symbol::decl` is null for an IMPORTED symbol (#3152's ratchet,
// `scripts/check_imported_symbol_reads.py`), so reading it here would
// answer "unknown ⇒ conservatively yes" for an imported constructor and
// would add one more class-3 read to this file's baseline.
bool Emitter::hasEnsuresClause(const ast::ConstructorDecl* cd) {
    if (!cd) return true;  // unknown: conservatively "yes" (no release)
    for (const auto& c : cd->contractClauses)
        if (c.kind == ast::ContractClause::Kind::Ensures) return true;
    return false;
}

// fix #2963 (spec §21.7 / §4.7, v0.240): is an ARROW BODY (`=> expr`) that
// produced no lowered value legitimately valueless, rather than degraded?
//
// Exactly when BOTH hold: the callable declares no return type (§21.7 —
// "this callable has no return type — `return` may not carry a value" — so
// nothing demands a value here), AND the body is a call that an arm lowered
// with a unit result. `public static method Push(s: ChannelSender<int>) =>
// s.Send(42);` is that program: it compiles, the item really is buffered,
// and before this it printed `internal: return-value expression failed to
// lower to a value … — #2491` on a program with nothing wrong with it.
//
// The `dynamic_cast` is what makes `lastCallHandledWithoutValue_` EXACT
// here rather than merely recent: when the body IS an `ast::CallExpr`, the
// flag was assigned by the `lowerCall` that just lowered precisely it.
// ONE predicate, called from both arrow-body faces of the #2491 diagnostic
// — #2924's four-way-mirror finding is that this message is already
// hand-copied four times, and this must not make it five.
//
// fix #3434 (§4.7 / §21.7, v0.283): the first conjunct used to be the bare
// `!declRet` — a test on whether a return type was WRITTEN, not on what the
// callable returns. §4.7 makes the two spellings one type ("`()` is the
// type with exactly one value … It is the return type of methods declared
// without an explicit return type"), and the front end already agreed:
// §21.7 rejects `method Give(): () return C.Nothing(); end Give;` with
// "this callable has no return type — `return` may not carry a value",
// because sema's `returnsValue` treats a declared `: ()` as having none.
// §32.5 states the equivalence outright for the declarations it governs:
// "An FFI declaration with no `:` clause produces a unit-returning method;
// an explicit `: ()` is also accepted and means the same thing."
//
// So `method Push(s: ChannelSender<int>): () => s.Send(42);` drew the
// spurious `#2491` degrade note that #2963 exists to suppress, while the
// identical program with the ascription deleted did not. The gate is now
// the SEMANTIC one, asked of the shared authority sema's `returnsValue`
// asks (`sema::ascribedReturnTypeProducesValue`) rather than a second
// spelling of it — the #3419 shape. `resolveTypeParamRef` is applied first
// so a generic return type monomorphized to `()` (§7.10's `where T: value`
// admits the unit type) answers as the concrete type it is; it is a no-op
// for every other ref.
//
// An ascription that FAILED to resolve answers "produces a value", so the
// note still fires on a broken program rather than being suppressed by the
// absence of a type.
//
// fix #4665 (§17.11 *The `default` operator* + §4.7, v0.307): the
// ASCRIPTION test is asked FIRST, for any body shape. #3434 already made
// `: ()` answer "yields nothing" — but only along the CallExpr path, and
// the call-shape gate below short-circuits before the question is put, so
// the answer was unreachable for every other body. `=> default(())` is
// such a body: §17.11's unit row, which with the `DefaultExpr` arm fixed
// lowers correctly to nothing and then drew the very #2491 note #2963 and
// #3434 exist to keep off a working program (measured on the `DefaultExpr`
// fix alone: `public static method Give(): () => default(());` compiled,
// ran, and printed the internal note). The call-shape gate remains for the
// NO-ascription case, where `lastCallHandledWithoutValue_` is the only
// evidence available about whether anything was emitted.
//
// The widening is exactly "the ascription is the unit type", which §4.7
// makes the same contract as writing no ascription at all; `()?` answers
// "produces a value" (#3095's `!nullable` conjunct) and a value-typed or
// unresolved ascription answers the same as before, so
// tests/lit/call_lowered_as_unit_declared_return_still_warns_2963.bzl
// (`: int`) and tests/lit/arrow_body_nullable_unit_return_still_warns_3434.bzl
// (`: ()?`) keep their notes.
bool Emitter::arrowBodyLoweredAsUnit(const ast::Expr* body,
                                     const ast::Type* declRet) const {
    if (declRet)
        return !sema::ascribedReturnTypeProducesValue(
            resolveTypeParamRef(ctx_.resolvedType(*declRet)));
    if (!dynamic_cast<const ast::CallExpr*>(body)) return false;
    return lastCallHandledWithoutValue_;
}

}  // namespace bezel::codegen
