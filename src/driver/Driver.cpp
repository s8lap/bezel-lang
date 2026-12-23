#include "driver/Driver.hpp"

#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <cstdlib>

#include "ast/Node.hpp"
#include "codegen/CodeGen.hpp"
#include "codegen/LlvmBackend.hpp"
#include "driver/ScopedAwaitBind.hpp"
#include "lexer/Lexer.hpp"
#include "module/ModuleLoader.hpp"
#include "module/ModuleMetadataBuilder.hpp"
#include "ownership/Ownership.hpp"
#include "ownership/OwnershipChecker.hpp"
#include "ownership/TerminalAccessorProvenance.hpp"
#include "parser/Parser.hpp"
#include "sema/CircularInheritance.hpp"  // §12.10 — the fatal inheritance-cycle refusal (#10593)
#include "sema/DefiniteAssignment.hpp"
#include "sema/EntryPoint.hpp"
#include "sema/IfaceBound.hpp"
#include "sema/PureChecker.hpp"
#include "sema/RefParamStoreSummary.hpp"
#include "sema/ScopedReceiverRequirement.hpp"
#include "sema/StaticInitCycles.hpp"
#include "sema/ExprTypecheck.hpp"
#include "sema/SemaContext.hpp"
#include "sema/SymbolCollection.hpp"
#include "sema/TypeChecker.hpp"
#include "sema/TypeResolution.hpp"
#include "support/Diagnostic.hpp"

#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/Program.h"

#include "runtime/bezel_thread_stack.h"

namespace bezel {

// Renders a single diagnostic to stderr in the canonical
// "path:line:col: <severity-prefix?> message" form. Warnings carry the
// "warning: " prefix so the conformance runner's `\bwarn(?:ing)?\b` regex
// (tests/conformance/rules/runner.py) matches spec-required warnings — the
// warn tier under #4626 — without per-site emission edits. Errors and notes
// remain unprefixed so their text reads as the prose it was authored as.
// (Fix for #4626; see docs/Bezel_Language_Spec.md §Diagnostic identity,
// which leaves the byte format implementation-defined.)
static void renderDiagnostic(const std::string& path,
                             const Diagnostic& diag) {
    const char* sevPrefix = (diag.severity == Severity::Warning)
                                ? "warning: " : "";
    std::cerr << path << ":" << diag.location.line << ":"
              << diag.location.column << ": " << sevPrefix << diag.message
              << "\n";
}

namespace {

// Reads an entire file into `out`. Returns false if the file cannot be opened.
bool readFile(const std::string& path, std::string& out) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    out = buffer.str();
    return true;
}

// stdlib §2.20 (v0.200, #2047): the auto-imported `Result<T, E>` choice. The
// stdlib ships exactly this one choice (per §35); it is a pure Bezel choice with
// no compiler intrinsic, so it is made available by SYNTHESIZING its declaration
// from the verbatim stdlib §2.20 source and injecting it as a top-level decl into
// every compilation unit. The full choice machinery — §35.4 per-instantiation
// classification, construction, match, §35.4 disposal, §35.7 equality/hash —
// then applies to it exactly as to a user-declared choice. Choices are not
// embedded in module metadata, so the injected `public` decl never collides
// across a module import boundary.
const char kResultPreludeSource[] =
    "module __bezel_prelude_result__;\n"
    "public choice Result<T, E>\n"
    "  Ok(owned value: T),\n"
    "  Error(owned error: E);\n"
    "\n"
    "  public method IsOk(): bool => (case this of\n"
    "    Ok(_)    => true,\n"
    "    Error(_) => false);\n"
    "\n"
    "  public method IsError(): bool => not IsOk();\n"
    "end Result;\n";

// stdlib §7.1 / §7.2 (issue #645): the System.IO enums. Like `Result` above,
// these are pure Bezel declarations with no compiler intrinsic — every rule
// that applies to a user enum (§10.2 auto-increment values, §10.6 `case`
// matching with prefix omission, §19.6 exhaustiveness, the underlying-type
// casts of §5.2) applies to them unchanged — so they are made available by
// injecting their VERBATIM stdlib source rather than by hand-registering a
// builtin. The declaration order fixes the ordinals the FileStream runtime
// consumes (FileMode.CreateNew = 0 … Append = 5, etc.), so this source and
// bz_fs_open_flags in bezel_runtime_fileio.cpp must stay in step.
//
// The enums are always available rather than gated on `import System.IO;` —
// the same stance the compiler already takes for the other §7 types
// (File/Directory/Path resolve without the import today; import-gating is a
// separate, uniform piece of work).
const char kIoPreludeSource[] =
    "module __bezel_prelude_io__;\n"
    "public enum SeekOrigin: byte\n"
    "  Begin, Current, End;\n"
    "end SeekOrigin;\n"
    "\n"
    "public enum FileMode: byte\n"
    "  CreateNew, Create, Open, OpenOrCreate, Truncate, Append;\n"
    "end FileMode;\n"
    "\n"
    "public enum FileAccess: byte\n"
    "  Read, Write, ReadWrite;\n"
    "end FileAccess;\n";

// stdlib §2.5 (v0.350, issue #7536): the System.DateTime enums. Same mechanism
// as the System.IO enums above: pure Bezel declarations spelled VERBATIM from
// stdlib §2.5, so every user-enum rule applies unchanged and a user top-level
// type of the same name shadows them (injectOnePrelude). Declaration order
// fixes the ordinals: DayOfWeek Sunday = 0 ... Saturday = 6 (the value
// bz_datetime_day_of_week returns) and DateTimeKind Unspecified = 0, Utc = 1,
// Local = 2.
const char kTimePreludeSource[] =
    "module __bezel_prelude_time__;\n"
    "public enum DayOfWeek: byte\n"
    "  Sunday, Monday, Tuesday, Wednesday, Thursday, Friday, Saturday;\n"
    "end DayOfWeek;\n"
    "\n"
    "public enum DateTimeKind: byte\n"
    "  Unspecified, Utc, Local;\n"
    "end DateTimeKind;\n";

// stdlib §2.15 (v0.360, #2349): the one-shot serialization facades `Json` and
// `Binary`, "two static classes, declared in System.Serialization beside the
// agents they wrap". Each member is DEFINED as its agent sequence ("Each member
// constructs its format's agent with the identically-spelled arguments,
// invokes `value.Serialize(s)` or the recognized `T.Deserialize(d)` factory —
// a read then asserting document exhaustion — and returns the agent's
// corresponding result accessor"), so the facades are injected as exactly that
// Bezel source, and the agents' lowering, faults and output are the facades'
// by construction (byte-identical output, the same fault surface).
//
// The write family is "ordinary generic code" (stdlib §2.15; §2.14): `value.Serialize
// (s)` reaches ISerializable's member through the `where T: ISerializable`
// bound (#9511). The read family is "compiler-known": `T.Deserialize(d)` is
// admitted through an IDeserializable bound ONLY inside this prelude
// (ExprTC's §11.8 arm, keyed on isSynthesizedPrelude), and
// `__bezel_assert_exhausted` is the document-exhaustion assertion, which no
// §2.14 vocabulary member spells (lowered by
// Emitter::lowerFacadeExhaustionAssert to bz_binder_assert_exhausted). The
// value-target `Parse` bodies also spell `__bezel_begin_document` first, which
// arms the runtime to raise that same fault when the root object/array closes
// (bz_binder_begin_document): a bound record result has no unwind release, so
// the fault must reach the synthesized Deserialize while it can still reclaim
// what it read. `ParseOwned`'s class result is an owned local and is disposed
// on the unwind instead.
//
// One spelling differs from the stdlib's declaration block, and only in how
// a stated rule is enforced: `Parse<T>` carries `where T: value, ...`, since
// stdlib §2.15 (§2.14) says `Parse<T>` "requires an IDeserializable-conforming
// value-type target" and "rejects a class-typed T at compile time with a
// diagnostic directing to ParseOwned<T>". The ParseOwned direction is the
// call-site diagnostic in checkMethodGenericConstraints. The `T` return of
// `Parse` stays unmarked, as the stdlib spells it.
//
// Injected only into a unit that writes `import System.Serialization;` (the
// facades are declared in that namespace and are not auto-imported, stdlib
// §2.15), and shadowed by a user type of the same name like every prelude
// (injectOnePrelude).
const char kSerializationFacadePreludeSource[] = R"BZ(module __bezel_prelude_serialization__;
public static class Json
  public static method ToText<T>(value: T): string where T: ISerializable
    using var s := new JsonSerializer();
    value.Serialize(s);
    return s.ToString();
  end ToText;
  public static method ToText<T>(value: T, options: JsonOptions): string where T: ISerializable
    using var s := new JsonSerializer(options);
    value.Serialize(s);
    return s.ToString();
  end ToText;
  public static method ToBytes<T>(value: T): owned OwningBuffer<byte> where T: ISerializable
    using var s := new JsonSerializer();
    value.Serialize(s);
    return s.ToBytes();
  end ToBytes;
  public static method ToBytes<T>(value: T, options: JsonOptions): owned OwningBuffer<byte> where T: ISerializable
    using var s := new JsonSerializer(options);
    value.Serialize(s);
    return s.ToBytes();
  end ToBytes;
  public static method Parse<T>(text: string): T where T: value, IDeserializable
    using var d := new JsonDeserializer(text);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method Parse<T>(text: string, options: JsonOptions): T where T: value, IDeserializable
    using var d := new JsonDeserializer(text, options);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method Parse<T>(input: ReadOnlySpan<byte>): T where T: value, IDeserializable
    using var d := new JsonDeserializer(input);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method Parse<T>(input: ReadOnlySpan<byte>, options: JsonOptions): T where T: value, IDeserializable
    using var d := new JsonDeserializer(input, options);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method Parse<T>(input: ReadOnlyArraySpan<byte>): T where T: value, IDeserializable
    using var d := new JsonDeserializer(input);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method Parse<T>(input: ReadOnlyArraySpan<byte>, options: JsonOptions): T where T: value, IDeserializable
    using var d := new JsonDeserializer(input, options);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method ParseOwned<T>(text: string): owned T where T: class, IDeserializable
    using var d := new JsonDeserializer(text);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
  public static method ParseOwned<T>(text: string, options: JsonOptions): owned T where T: class, IDeserializable
    using var d := new JsonDeserializer(text, options);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
  public static method ParseOwned<T>(input: ReadOnlySpan<byte>): owned T where T: class, IDeserializable
    using var d := new JsonDeserializer(input);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
  public static method ParseOwned<T>(input: ReadOnlySpan<byte>, options: JsonOptions): owned T where T: class, IDeserializable
    using var d := new JsonDeserializer(input, options);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
  public static method ParseOwned<T>(input: ReadOnlyArraySpan<byte>): owned T where T: class, IDeserializable
    using var d := new JsonDeserializer(input);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
  public static method ParseOwned<T>(input: ReadOnlyArraySpan<byte>, options: JsonOptions): owned T where T: class, IDeserializable
    using var d := new JsonDeserializer(input, options);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
end Json;

public static class Binary
  public static method ToBytes<T>(value: T): owned OwningBuffer<byte> where T: ISerializable
    using var s := new BinarySerializer();
    value.Serialize(s);
    return s.ToBytes();
  end ToBytes;
  public static method Parse<T>(input: ReadOnlySpan<byte>, ignoreUnknownFields: bool := false): T where T: value, IDeserializable
    using var d := new BinaryDeserializer(input, ignoreUnknownFields);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method Parse<T>(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false): T where T: value, IDeserializable
    using var d := new BinaryDeserializer(input, ignoreUnknownFields);
    d.__bezel_begin_document();
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end Parse;
  public static method ParseOwned<T>(input: ReadOnlySpan<byte>, ignoreUnknownFields: bool := false): owned T where T: class, IDeserializable
    using var d := new BinaryDeserializer(input, ignoreUnknownFields);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
  public static method ParseOwned<T>(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false): owned T where T: class, IDeserializable
    using var d := new BinaryDeserializer(input, ignoreUnknownFields);
    var v := T.Deserialize(d);
    d.__bezel_assert_exhausted();
    return v;
  end ParseOwned;
end Binary;
)BZ";

// stdlib §2.15 (v0.360, #2349): the built-in types the System.Serialization
// facade prelude's signatures and bodies spell. The prelude is prepended into
// the USER's unit, so a bare name in it would resolve in the user's module
// scope, where a user declaration of the same name wins (§2.2: "imports make
// names visible, locals win") — a user `record JsonOptions` or `class
// JsonDeserializer` then captured the facade bodies and broke a program that
// never names the facade. Each such spelling is stamped
// `aliasQualifiedBuiltin` (fix #4698's mark: "the type then always names the
// BUILT-IN: scope lookup ... must not capture it"), so the prelude binds the
// standard library's types in its own scope whatever the user declares.
const std::unordered_set<std::string_view>& serializationFacadeBuiltinNames() {
    static const std::unordered_set<std::string_view> kNames = {
        "JsonSerializer",   "JsonDeserializer",   "JsonOptions",
        "BinarySerializer", "BinaryDeserializer", "OwningBuffer",
        "ReadOnlySpan",     "ReadOnlyArraySpan",
        // The facade methods' `where T: ISerializable` / `where T:
        // IDeserializable` bounds (§9.8): §2.3 lets a user declaration shadow
        // these always-available names too, and a user `interface
        // ISerializable` must not become the prelude's bound.
        "ISerializable",    "IDeserializable",
    };
    return kNames;
}

void pinPreludeBuiltinType(ast::Type* t,
                           const std::unordered_set<std::string_view>& names) {
    if (!t) return;
    if (t->kind == ast::TypeKind::Named && t->name &&
        t->name->parts.size() == 1 && names.count(t->name->parts.front()))
        t->aliasQualifiedBuiltin = true;
    for (auto& ga : t->genericArgs) pinPreludeBuiltinType(ga.get(), names);
}

void pinPreludeBuiltinExpr(ast::Expr* e,
                           const std::unordered_set<std::string_view>& names) {
    if (!e) return;
    if (auto* ne = dynamic_cast<ast::NewExpr*>(e)) {
        pinPreludeBuiltinType(ne->type.get(), names);
        for (auto& a : ne->args) pinPreludeBuiltinExpr(a.value.get(), names);
    } else if (auto* ce = dynamic_cast<ast::CallExpr*>(e)) {
        pinPreludeBuiltinExpr(ce->callee.get(), names);
        for (auto& a : ce->args) pinPreludeBuiltinExpr(a.value.get(), names);
    } else if (auto* ma = dynamic_cast<ast::MemberAccessExpr*>(e)) {
        pinPreludeBuiltinExpr(ma->target.get(), names);
    }
}

// The facade prelude's signature shapes (parameter and return types, the
// `where` bounds) and statement shapes: `using var` / `var` / `const` locals
// (§21.1), expression statements and `return`.
void pinPreludeBuiltinNames(ast::SourceFile& prelude,
                            const std::unordered_set<std::string_view>& names) {
    for (auto& td : prelude.topDecls) {
        auto* decl = dynamic_cast<ast::TypeDecl*>(td.get());
        if (!decl) continue;
        for (auto& m : decl->members) {
            auto* md = dynamic_cast<ast::MethodDecl*>(m.get());
            if (!md) continue;
            for (auto& p : md->params) pinPreludeBuiltinType(p.type.get(), names);
            pinPreludeBuiltinType(md->returnType.get(), names);
            for (auto& gc : md->genericConstraints)
                for (auto& item : gc.items)
                    pinPreludeBuiltinType(item.typeArg.get(), names);
            pinPreludeBuiltinExpr(md->exprBody.get(), names);
            for (auto& st : md->stmts) {
                if (auto* ld = dynamic_cast<ast::LocalDecl*>(st.get())) {
                    pinPreludeBuiltinType(ld->type.get(), names);
                    pinPreludeBuiltinExpr(ld->initializer.get(), names);
                } else if (auto* lc =
                               dynamic_cast<ast::LocalConstDecl*>(st.get())) {
                    pinPreludeBuiltinType(lc->type.get(), names);
                    pinPreludeBuiltinExpr(lc->value.get(), names);
                } else if (auto* es =
                               dynamic_cast<ast::ExpressionStmt*>(st.get())) {
                    pinPreludeBuiltinExpr(es->expr.get(), names);
                } else if (auto* rs = dynamic_cast<ast::ReturnStmt*>(st.get())) {
                    pinPreludeBuiltinExpr(rs->value.get(), names);
                }
            }
        }
    }
}

// fix #7578 (§2.2 / §2.3 / §2.8.3 rule 3, v0.361): the key a prelude type
// and a user type are compared by — the type's NAME together with its
// GENERIC ARITY, which §2.8.3 rule 3 makes part of a type's identity ("its
// declaring module name, its qualified type name ..., and its generic arity")
// and §2.2's collision rule and §2.3's shadowing rule compare names by
// ("names are compared together with their generic arity"). The spelling is
// the same one `sema::TypeSymbol::arityKeyFor` builds ("Box" for arity 0,
// "Box.1" for arity 1) — a type name is an identifier, so a trailing
// ".<digits>" can only be the arity.
static std::string preludeTypeKey(std::string_view name, std::size_t arity) {
    std::string key(name);
    key += '.';
    key += std::to_string(arity);
    return key;
}

// Parse ONE auto-imported stdlib prelude source and PREPEND its top-level
// declarations to `unit`. The prelude sources are program-lifetime constants,
// so the AST string_views into them stay valid for the whole compilation;
// ownership of the parsed nodes transfers into `unit->topDecls`. A private
// diagnostics sink absorbs any prelude parse diagnostic (the prelude is
// known-valid — a diagnostic here would be an internal compiler defect, never
// the user's fault).
void injectOnePrelude(
        ast::SourceFile& unit, const std::string& preludeSrc,
        const std::unordered_set<std::string_view>* pinnedBuiltins = nullptr) {
    DiagnosticEngine preludeDiags;
    Lexer preludeLexer(preludeSrc, preludeDiags);
    Parser preludeParser(preludeLexer, preludeDiags);
    std::unique_ptr<ast::SourceFile> preludeUnit =
        preludeParser.parseCompilationUnit();
    if (!preludeUnit || preludeDiags.hasErrors()) return;  // defensive: no-op
    if (pinnedBuiltins) pinPreludeBuiltinNames(*preludeUnit, *pinnedBuiltins);
    // #2047 follow-up 2 / #2131 / §2.3 v0.226: an auto-imported prelude type
    // is SHADOWED by a user top-level declaration of the same name (standard
    // auto-import shadowing — §2.3's paragraph "the other always-available
    // names... may be shadowed by local declarations under the normal
    // name-resolution rules"). Inject a prelude decl ONLY when the user
    // declares no type of that name. Without this, a program that declares its
    // own `Result` (the corpus does — e.g. a `closed class Result<T>`
    // hierarchy) collides with the injected `Result<T, E>` choice: two
    // same-named top-level types corrupt name resolution and
    // per-monomorphization descriptor emission for the WHOLE module (an
    // unrelated `is Box<string>` then mis-resolves). The user's type wins; the
    // stdlib `Result` is simply unavailable in that module. Pinned by
    // tests/codegen/result_stdlib_2047_test.cpp (spec_2_20_user_result_type_*).
    //
    // fix #7578 (§2.2 / §2.3 / §2.8.3 rule 3, v0.361): the shadowing is
    // decided BY ARITY, not by name alone. §2.2's collision rule and §2.3's
    // shadowing rule compare names "together with their generic arity, the
    // component §2.8.3 rule 3 adds to a type's identifier": "a non-generic
    // `Counter` and the always-available `Counter<K>` are two names, neither
    // colliding with nor shadowing the other". §2.8.3 rule 3 makes the arity
    // part of a type's IDENTITY ("its declaring module name, its qualified
    // type name ..., and its generic arity"), so a user `class DayOfWeek<T>`
    // (arity 1) and the prelude's `enum DayOfWeek` (arity 0) are TWO types:
    // the user's declaration shadows the prelude's only at arity 1, and the
    // prelude's arity-0 name stays available — before this fix the key was
    // the bare name, so the user's generic declaration suppressed the
    // prelude's non-generic type and the bare `DayOfWeek` then failed with
    // "generic-argument count does not match type's generic-parameter
    // count". The key is (name, arity) on BOTH sides: the user's declared
    // arity and the prelude declaration's own.
    std::unordered_set<std::string> userTypeKeys;
    for (const auto& td : unit.topDecls)
        if (auto* decl = dynamic_cast<const ast::TypeDecl*>(td.get()))
            userTypeKeys.insert(preludeTypeKey(decl->name,
                                               decl->genericParams.size()));
    std::vector<std::unique_ptr<ast::TopDecl>> toInject;
    for (auto& td : preludeUnit->topDecls) {
        auto* decl = dynamic_cast<ast::TypeDecl*>(td.get());
        if (!decl) continue;
        // The user shadows the prelude only at the SAME arity (§2.2 / §2.3).
        if (userTypeKeys.count(preludeTypeKey(decl->name,
                                              decl->genericParams.size())))
            continue;
        // Mark each injected type decl as synthesized so codegen emits its
        // functions with INTERNAL linkage — every module gets a private copy, so
        // external linkage would collide when two modules link.
        decl->isSynthesizedPrelude = true;
        toInject.push_back(std::move(td));
    }
    // Prepend so the choice precedes any user decl (declaration order is not
    // significant for type resolution, but this keeps a user forward-reference
    // to `Result` unambiguous). Move each surviving TopDecl's ownership into
    // `unit`.
    unit.topDecls.insert(
        unit.topDecls.begin(),
        std::make_move_iterator(toInject.begin()),
        std::make_move_iterator(toInject.end()));
}

// Inject every auto-imported stdlib prelude source into `unit`.
void injectStdlibPrelude(ast::SourceFile& unit) {
    static const std::string resultSrc(kResultPreludeSource);
    static const std::string ioSrc(kIoPreludeSource);
    injectOnePrelude(unit, resultSrc);   // stdlib §2.20 Result<T, E>
    injectOnePrelude(unit, ioSrc);       // stdlib §7.1/§7.2 System.IO enums
    static const std::string timeSrc(kTimePreludeSource);
    injectOnePrelude(unit, timeSrc);     // stdlib §2.5 DayOfWeek / DateTimeKind
    // stdlib §2.15 (#2349): the Json / Binary facades, gated on the import
    // that declares them (System.Serialization is not auto-imported).
    bool importsSerialization = false;
    for (const auto& imp : unit.imports) {
        // An aliased import imports the bare names too (§2.2: an alias is
        // "an additional *qualifier*, not a rename").
        if (!imp || !imp->name) continue;
        const auto& parts = imp->name->parts;
        if (parts.size() == 2 && parts[0] == "System" &&
            parts[1] == "Serialization")
            importsSerialization = true;
    }
    if (importsSerialization) {
        static const std::string facadeSrc(kSerializationFacadePreludeSource);
        injectOnePrelude(unit, facadeSrc, &serializationFacadeBuiltinNames());
    }
}

// fix #7680 (stdlib §2.5 / §7.1-§7.2, spec §2.8.3 rule 3, v0.355): make the
// auto-imported stdlib prelude ENUMS one type across modules.
//
// fix #10514 (stdlib §2.20 / §9 / §19, v0.361): the same for the auto-imported
// stdlib prelude CHOICE (`Result<T, E>`) — see the choice paragraph below.
//
// WHY. The driver injects the stdlib prelude declarations into EVERY
// compilation unit (`injectStdlibPrelude` above), so every module parses its
// own copy of `DayOfWeek` / `DateTimeKind` (stdlib §2.5) and of
// `SeekOrigin` / `FileMode` / `FileAccess` (stdlib §7.1-§7.2). Each copy is
// declared in the USER's module — `SymbolCollection::collectTypeDecl` reads
// the enclosing module — so under spec §2.8.3 rule 3 ("a type is identified
// program-wide by its declaring module name, its qualified type name ... and
// its generic arity") the copies are DIFFERENT types, although the stdlib
// declares exactly one of each (stdlib §2, the auto-imported `System`).
//
// The consequence at a module boundary: the exporter does not export the
// prelude decl (`ModuleMetadataBuilder` skips an `isSynthesizedPrelude` type —
// every importer injects its own copy), so the importer's `Loader::convert`
// finds no exported type named "DayOfWeek" and the imported reference arrives
// with `declaration == nullptr`. An unbound Named reference is an OPAQUE type
// to the importer: it lowers to the i32 placeholder (so the value read back
// from the exporter's byte-wide enum return slot was garbage), and the §8.4
// enum-equality rule rejects a comparison of it with the importing module's
// own `DayOfWeek` ("operator `=` compares enum `DayOfWeek` with a non-enum
// operand").
//
// WHAT. Bind such an IMPORTED reference to the importing module's OWN copy of
// the prelude enum — the very symbol its own `DayOfWeek.Friday` resolves to —
// so the two are ONE type: the comparison is admitted, the imported value
// carries the enum's own storage width (byte, per stdlib §2.5), and the §8.5
// ToString renders the stdlib module's qualified name ("System.DayOfWeek")
// exactly as the same-module spelling does.
//
// ONLY a reference the loader left UNBOUND is bound, and it is bound by NAME
// against the prelude decls THIS module actually carries:
//   - a reference that already bound to a real exported type keeps that
//     binding, so a dependency that exports its OWN `DayOfWeek` is never
//     silently re-typed as the stdlib enum (§2.8.3 rule 3);
//   - a module that declares its own top-level `DayOfWeek` shadows the
//     prelude (§2.3), so it has no prelude enum to bind to and the §8.4
//     rejection of a comparison against the user's own enum stands.
//
// THE LIMIT THIS SEAM CANNOT CROSS (measured; reported, not fixed here).
// The artifact interface carries a type by its QUALIFIED NAME only
// (`ModuleMetadataBuilder::convertType` writes `declaration->qualifiedTypeName()`),
// so a dependency that declares its OWN non-exported type of a prelude's name
// and exposes it in a public signature is indistinguishable on the wire from
// the dependency's own prelude copy — the name is the same string. This
// binding then re-types that reference as the stdlib enum, where the
// pre-fix compiler left it opaque (and the §8.4 comparison rejected).
// Closing that needs the exporter's interface to SAY that the name is the
// stdlib type (`src/module/ModuleMetadataBuilder.cpp`'s `convertType` plus
// `src/module/ModuleLoader.cpp`'s `Loader::convert`), which is outside this
// lane's grant; the shape is measured as row r15 in the handback.
//
// The prelude CHOICE (`Result<T, E>`, stdlib §2.20) IS bound here, and for
// the SAME reason the ENUMS are (#10514, §2.20 / §9 / §19, v0.361).
//
// THE DEFECT #10514 MEASURED. `module Lib; public record RS(r: Result<int,
// string>)` exported to an importer left the imported `Result<int, string>`
// reference UNBOUND: the loader cannot find "Result" (the
// prelude decl is not exported — `ModuleMetadataBuilder` skips an
// `isSynthesizedPrelude` type), so the reference arrives with
// `declaration == nullptr` and `importedName == "Result"`, and
// `Emitter::lowerTypeRef` has no arm for it: it falls through every one to
// the `i32` placeholder. The importer therefore laid the imported record's
// component out in FOUR bytes where the exporter's concrete generic choice
// `Result<int, string>` is SIXTEEN (`{i32 tag, {i32} ok, {ptr} error}`), and
// the importer's own 16-byte store of the `Result<int, string>.Ok(i)` argument
// overflowed its own 4-byte slot — ASan: "stack-buffer-overflow WRITE of size
// 16" at the importer's construction site, in a program whose single-module
// twin is clean.
//
// THE FIX. Bind the imported reference to the importing module's OWN copy of
// the prelude choice — the very symbol its own `Result<int, string>.Ok(1)`
// resolves to — so the two are ONE type (§2.8.3 rule 3, and stdlib §2.20's
// ONE `Result<T, E>`): the importer's layout is then the exporter's layout,
// byte for byte, because both are the same declaration lowered under the same
// substitution.
//
// The ARITY is checked, because the prelude choice is GENERIC: a reference
// that fixes a different number of type arguments is not this choice (and an
// ill-formed one is the exporting module's to report — Appendix C.1).
//
// THE LIMIT THIS SEAM CANNOT CROSS is the one above, unchanged: the artifact
// interface carries a type by its QUALIFIED NAME only, so a dependency that
// declares its OWN non-exported type named `Result` is indistinguishable on
// the wire from the dependency's own prelude copy. This binding then re-types
// that reference as the stdlib choice, where the pre-fix compiler left it
// opaque.
void bindImportedPreludeTypes(sema::SemaContext& ctx) {
    sema::ModuleSymbol* mod = ctx.module();
    if (!mod) return;
    // The imported symbols, once. `hasImports()` is NOT the gate: a dependency
    // that exports only extension blocks never populates `importedByModule_`,
    // yet its extension members' signatures carry types too.
    std::vector<sema::Symbol*> imported = ctx.importedSymbols();
    if (imported.empty()) return;
    // The prelude types THIS module carries. `isSynthesizedPrelude` is the
    // marker (the same one `ExprTypecheck_Calls.cpp`'s DateTime property and
    // `LlvmBackend_impl.hpp`'s §8.5 rendering read), so a USER type of the
    // same name is never mistaken for the stdlib one.
    std::unordered_map<std::string_view, sema::TypeSymbol*> preludeEnums;
    // The prelude CHOICE (`Result<T, E>`, stdlib §2.20) — #10514's half of
    // the same seam (see the declaration comment).
    std::unordered_map<std::string_view, sema::TypeSymbol*> preludeChoices;
    for (sema::Symbol* child : mod->children) {
        auto* ts = dynamic_cast<sema::TypeSymbol*>(child);
        if (!ts || !ts->isSynthesizedPrelude) continue;
        if (ts->kind == ast::TypeDeclKind::Enum)
            preludeEnums.emplace(ts->name, ts);
        else if (ts->kind == ast::TypeDeclKind::Choice)
            preludeChoices.emplace(ts->name, ts);
    }
    if (preludeEnums.empty() && preludeChoices.empty()) return;

    // Every type an IMPORTED signature carries: a method's return type, a
    // member's type, a formal's type, a choice payload's type and a base
    // type's refs (each is a `TypeRef` the loader reconstructed from the
    // dependency's metadata).
    std::vector<sema::TypeRef*> pending;
    auto add = [&pending](sema::TypeRef* t) {
        if (t) pending.push_back(t);
    };
    for (sema::Symbol* sym : imported) {
        if (auto* p = dynamic_cast<sema::ParameterSymbol*>(sym)) {
            add(p->resolvedDeclType);
        } else if (auto* m = dynamic_cast<sema::MethodSymbol*>(sym)) {
            add(ctx.importedReturnType(m));
        } else if (auto* f = dynamic_cast<sema::FieldSymbol*>(sym)) {
            add(ctx.importedMemberType(f));
        } else if (auto* p = dynamic_cast<sema::PropertySymbol*>(sym)) {
            add(ctx.importedMemberType(p));
        } else if (auto* e = dynamic_cast<sema::EventSymbol*>(sym)) {
            add(ctx.importedMemberType(e));
        } else if (auto* c = dynamic_cast<sema::ConstMemberSymbol*>(sym)) {
            add(ctx.importedMemberType(c));
        } else if (auto* cs = dynamic_cast<sema::ChoiceCaseSymbol*>(sym)) {
            // A choice payload's type rides the reconstructed `ast::Param`'s
            // type NODE (the loader publishes it with `setResolvedType`), not
            // the `importedMemberType` side table.
            if (cs->caseDecl)
                for (const ast::Param& pf : cs->caseDecl->payload)
                    if (pf.type) add(ctx.resolvedType(*pf.type));
        } else if (auto* t = dynamic_cast<sema::TypeSymbol*>(sym)) {
            for (sema::TypeRef* base : t->baseTypeRefs) add(base);
        } else if (auto* n = dynamic_cast<sema::NestedTypeSymbol*>(sym)) {
            if (n->type)
                for (sema::TypeRef* base : n->type->baseTypeRefs) add(base);
        }
    }

    // Bind, walking into the type arguments and function types a reference
    // carries, so a prelude enum nested in a generic argument is bound too.
    while (!pending.empty()) {
        sema::TypeRef* t = pending.back();
        pending.pop_back();
        if (!t) continue;
        if (t->kind == sema::TypeRef::Kind::Named) {
            // A type parameter may be spelled like a prelude type (§14.1).
            if (!t->declaration && !t->importedName.empty() &&
                !t->isResolvedTypeParam()) {
                auto it = preludeEnums.find(t->importedName);
                if (it != preludeEnums.end()) {
                    t->declaration = it->second;
                    // The loader clears `importedName` on a successful
                    // by-name bind (`Loader::resolvePendingNamed`), so the
                    // reference becomes indistinguishable from one bound
                    // eagerly: every reader that prefers `declaration` and
                    // falls back to `importedName` sees one consistent state.
                    t->importedName = std::string_view{};
                } else {
                    // #10514: the prelude CHOICE, bound the same way. The
                    // ARITY must match: the prelude choice is generic, so a
                    // reference that fixes a different number of type
                    // arguments is not this choice.
                    auto cit = preludeChoices.find(t->importedName);
                    if (cit != preludeChoices.end() &&
                        t->genericArgs.size() == cit->second->genericArity) {
                        t->declaration = cit->second;
                        t->importedName = std::string_view{};
                    }
                }
            }
            for (sema::TypeRef* arg : t->genericArgs) pending.push_back(arg);
        } else if (t->kind == sema::TypeRef::Kind::InlineArray) {
            pending.push_back(t->arrayElement);
        } else if (t->kind == sema::TypeRef::Kind::Function) {
            for (const sema::TypeRef::FuncParam& fp : t->funcParams)
                pending.push_back(fp.type);
            pending.push_back(t->funcReturn);
        }
    }
}

// Proposal 0082 §3 stage-1 PROTOTYPE (#3048), reached only when
// `CodegenOptions::scopedAwaitBind` is set — off by default, so with the flag
// off not one instruction of this runs and the pipeline below is bit-for-bit
// what it was.
//
// Collect the sites the scoped await-bind would desugar. The set is NOT
// computed by any new classification: it is exactly the set of `await`
// locations at which the UNMODIFIED ownership pass reports the §30.5 Pattern A
// consumer-side rejection. The front-end is therefore run once over a
// THROWAWAY DiagnosticEngine (nothing is printed and nothing is kept but the
// locations); the real compilation then proceeds over the rewritten AST with
// its own engine, so a program's diagnostics are unaffected by this pass ever
// having run. See src/driver/ScopedAwaitBind.hpp for why the prototype is
// shaped this way (it is the C3 evidence).
//
// The phase sequence below mirrors compileExecutableObject's verbatim, so the
// classification run cannot diverge from the run whose diagnostic it reads.
std::vector<SourceLocation> collectScopedAwaitBindSites(
    const std::string& source, const std::vector<Dependency>& deps) {
    std::vector<SourceLocation> sites;

    DiagnosticEngine scratch;
    Lexer lexer(source, scratch);
    Parser parser(lexer, scratch);
    std::unique_ptr<ast::SourceFile> unit = parser.parseCompilationUnit();
    if (!unit || scratch.hasErrors()) return sites;   // parse gates the front-end

    injectStdlibPrelude(*unit);
    sema::SemaContext ctx(scratch);
    sema::collectSymbols(*unit, ctx);
    {
        std::vector<std::string> depMetaPaths;
        depMetaPaths.reserve(deps.size());
        for (const Dependency& dep : deps)
            if (!dep.metadataPath.empty())
                depMetaPaths.push_back(dep.metadataPath);
        std::string depErr, failedPath;
        // Use the FULL dotted name — ctx.module()->name is the leaf.
        std::string rootDottedName;
        if (unit->module && unit->module->name) {
            for (std::size_t i = 0; i < unit->module->name->parts.size(); ++i) {
                if (i != 0) rootDottedName += '.';
                rootDottedName += std::string(unit->module->name->parts[i]);
            }
        }
        std::string_view rootName = rootDottedName;
        if (!depMetaPaths.empty() &&
            !bezel::module::loadDependencies(depMetaPaths, ctx, &depErr,
                                             &failedPath, rootName))
            return sites;   // the real run reports it; stay silent here
    }
    // fix #7680 (stdlib §2.5 / §7.1-§7.2, spec §2.8.3 rule 3, v0.355) and
    // fix #10514 (stdlib §2.20 / §9 / §19, v0.361): the stdlib prelude types
    // are ONE type program-wide, so an imported reference to one binds to
    // this module's own copy of it. After the loader (which is what leaves
    // such a reference unbound), before type resolution (which is what reads
    // the bound symbol). This scratch run mirrors
    // compileExecutableObject's phase sequence verbatim, so the bind belongs
    // here too.
    bindImportedPreludeTypes(ctx);
    sema::resolveTypes(*unit, ctx);
    // fix #10593 (§12.10 / §2.6, v0.361): the §12.10 circular-inheritance
    // refusal is FATAL — see the comment at compileExecutableObject's own
    // gate (below), which this scratch run mirrors verbatim.
    if (!sema::refusedCircularInheritance(scratch)) {
        sema::typecheckExpressions(*unit, ctx);
        sema::checkPureBodies(*unit, ctx);
        sema::checkDefiniteAssignment(*unit, ctx);
        sema::checkStaticInitCycles(*unit, ctx);
        ownership::checkOwnership(*unit, ctx);
    }

    for (const Diagnostic& d : scratch.diagnostics()) {
        if (d.severity != Severity::Error) continue;
        if (d.message.rfind(proto::kPatternARejectPrefix, 0) == 0)
            sites.push_back(d.location);
    }
    return sites;
}

// The prototype's single entry point into the real pipeline: rewrite `unit` in
// place when the flag is on. A no-op — not even a parse — when it is off.
void maybeDesugarScopedAwaitBinds(bool enabled, const std::string& source,
                                  const std::vector<Dependency>& deps,
                                  ast::SourceFile& unit) {
    if (!enabled) return;
    proto::rewriteScopedAwaitBinds(unit,
                                   collectScopedAwaitBindSites(source, deps));
}

} // namespace

// Every auto-imported stdlib prelude source, concatenated — exactly the text
// injectStdlibPrelude parses into EVERY compilation unit.
//
// Exposed for the AOT object cache's key. The prelude is an INPUT to codegen:
// the same user source compiled against two different preludes can produce two
// different objects, so a cache that did not key on it could serve an object
// built against a stale prelude — a wrong binary reported as a pass. Today
// these sources are `const char[]` compiled into bezel_core, so the compiler-
// archive identity already covers them; but that is an incidental property of
// where the text happens to LIVE, and a refactor that loaded the stdlib from
// disk (a plausible direction) would silently remove the coverage while every
// test kept passing. Keying on the text itself makes the guarantee local,
// permanent, and testable instead of incidental.
//
// The NUL separator keeps the concatenation unambiguous: no shuffling of text
// between two adjacent preludes can produce the same fingerprint.
std::string Driver::preludeSourceFingerprint() {
    std::string s;
    s += kResultPreludeSource;   // stdlib §2.20 Result<T, E>
    s += '\0';
    s += kIoPreludeSource;       // stdlib §7.1/§7.2 System.IO enums
    s += '\0';
    s += kTimePreludeSource;     // stdlib §2.5 DayOfWeek / DateTimeKind
    return s;
}

// The on-disk Bezel runtime archive the link consumes, or "" when CMake did not
// inject a path. Exposed so a caller that must reason about the link's INPUTS
// (the AOT test harness's link cache) reads the same value the link itself uses,
// rather than guessing.
std::string Driver::runtimeLibraryPath() {
#ifdef BEZEL_RUNTIME_LIB_PATH
    return BEZEL_RUNTIME_LIB_PATH;
#elif defined(BEZEL_RUNTIME_LIB_EXE_RELATIVE)
    // Static release build (CMake BEZEL_STATIC_RELEASE): the archive ships
    // next to the executable, at a path relative to bezelc's own directory, so
    // an extracted release tarball works wherever it is unpacked.
    static int anchor;
    const std::string exe = llvm::sys::fs::getMainExecutable(
        nullptr, reinterpret_cast<void*>(&anchor));
    if (exe.empty()) return {};
    llvm::SmallString<256> p(llvm::sys::path::parent_path(exe));
    llvm::sys::path::append(p, BEZEL_RUNTIME_LIB_EXE_RELATIVE);
    llvm::sys::path::remove_dots(p, /*remove_dot_dot=*/true);
    return std::string(p);
#else
    return {};
#endif
}

// The linker `linkCommandLine` passes as `-fuse-ld=`, or "" for clang's
// default. Configured by CMake (BEZEL_PROGRAM_LINKER), scoped to this TU.
std::string Driver::programLinker() {
#ifdef BEZEL_PROGRAM_LINKER
    return BEZEL_PROGRAM_LINKER;
#else
    return {};
#endif
}

// The EXACT clang command `linkExecutableObject` runs. Factored out (rather than
// built inline in the link) so the recipe has exactly ONE definition: a caller
// that needs to know what the link depends on — the AOT test harness, which
// hashes the recipe into its link-cache key — derives it from this function, so
// any future edit to a flag, a library, or their order is picked up
// automatically and cannot drift from what actually runs.
std::string Driver::linkCommandLine(const std::string& objectPath,
                                    const std::string& exePath,
                                    const std::vector<std::string>& extraObjects,
                                    bool sanitizeAddress,
                                    const std::string& runtimeLibPath) {
    // Link with libc, libm, libpthread, and the Bezel runtime library.
    std::string cmd = "clang " + objectPath;
    for (const std::string& obj : extraObjects) cmd += " " + obj;
    cmd += " -o " + exePath + " -lm -lpthread";
    const std::string linker = programLinker();
    if (!linker.empty()) {
        // The linker chosen at configure time (CMakeLists.txt,
        // BEZEL_PROGRAM_LINKER). Single-threaded: a generated program is a
        // tiny link, and the test gate runs ~a dozen of them at once on a
        // saturated box, where a linker's thread pool costs CPU and buys no
        // wall. mold additionally gets --no-fork so its work is done (and
        // accounted) in the process clang waits for. No fallback: a linker
        // missing at run time fails the link loudly.
        cmd += " -fuse-ld=" + linker + " -Wl,--threads=1";
        if (linker == "mold") cmd += " -Wl,--no-fork";
    }
    if (sanitizeAddress) {
        // JIT→AOT test-harness migration §2 (memory net): link the ASan runtime
        // (defines __asan_report_* / asan.module_ctor referenced by the
        // AddressSanitizer-instrumented object) and keep debug info so reports
        // symbolise to source locations. Only added when the object was emitted
        // with --sanitize=address; the default link line is unchanged.
        cmd += " -fsanitize=address -g";
    }
#ifdef BEZEL_LINK_COMPRESS_DEBUG
    // #5062: keep the runtime archive's (already -gz compressed) debug
    // sections compressed in the linked program, instead of letting the
    // linker inflate them. ~60% of every AOT test executable was DWARF, and
    // each one is written to the bincache. Symbolizers read the compressed
    // sections, so ASan reports still resolve runtime frames to file:line.
    // Injected by CMake only when the default linker accepts the flag.
    cmd += " " BEZEL_LINK_COMPRESS_DEBUG;
#endif
    if (!runtimeLibPath.empty()) {
        // Static-link the Bezel runtime (path injected at compile time by CMake).
        cmd += " ";
        cmd += runtimeLibPath;
    }
    cmd += " -lstdc++";  // runtime uses C++ std (std::mutex, std::thread, etc.)
    return cmd;
}

// ---- the self-contained link (#6654) ---------------------------------------
//
// A release tarball ships, next to bin/bezelc, a toolchain bundle that links a
// FULLY STATIC executable with no host compiler and no -dev packages:
//
//   lib/bezel/x86_64-linux-musl/
//     bin/ld.lld                       a static ld.lld (no dynamic deps)
//     crt1.o crti.o crtn.o libc.a      musl
//     libc++.a libc++abi.a libunwind.a LLVM's C++ runtime
//     libclang_rt.builtins-x86_64.a    compiler-rt builtins
//     libpthread.a librt.a libdl.a libm.a  musl's empty stubs, which the
//                                      archives' dependent-library hints name
//     libbezel_runtime.a               the runtime built against all of the above
//
// scripts/release_static.sh assembles it. The recipe is the one the #6654 spike
// measured: there is no compiler driver, hence no crtbegin/crtend (musl and
// lld need neither: init_array, and lld defines __dso_handle).
namespace {
constexpr const char* kSelfContainedTriple = "x86_64-linux-musl";
}  // namespace

std::string Driver::selfContainedBundleDir() {
    // The same anchor-and-real-path lookup as the release build's
    // runtimeLibraryPath, so a symlink to bin/bezelc on PATH still finds it.
    static int anchor;
    const std::string exe = llvm::sys::fs::getMainExecutable(
        nullptr, reinterpret_cast<void*>(&anchor));
    if (exe.empty()) return {};
    llvm::SmallString<256> p(llvm::sys::path::parent_path(exe));
    llvm::sys::path::append(p, "..", "lib", "bezel", kSelfContainedTriple);
    llvm::sys::path::remove_dots(p, /*remove_dot_dot=*/true);
    return std::string(p);
}

bool Driver::selfContainedBundlePresent() {
    const std::string dir = selfContainedBundleDir();
    return !dir.empty() && llvm::sys::fs::is_directory(dir);
}

std::vector<std::string> Driver::selfContainedLinkArgs(
    const std::string& objectPath, const std::string& exePath,
    const std::vector<std::string>& extraObjects, const std::string& bundleDir) {
    auto in = [&bundleDir](const char* name) {
        llvm::SmallString<256> p(bundleDir);
        llvm::sys::path::append(p, name);
        return std::string(p);
    };
    std::vector<std::string> args = {
        in("bin/ld.lld"),
        "-static",
        // The static archives carry dependent-library hints (pthread, rt, dl)
        // that musl satisfies with the bundle's empty archives.
        "-L" + bundleDir,
        // musl takes a thread's DEFAULT stack size from PT_GNU_STACK; this
        // covers threads the runtime does not create itself (the ones it does
        // create already ask for BZ_THREAD_STACK_SIZE, #6695).
        "-z", "stack-size=" + std::to_string(BZ_THREAD_STACK_SIZE),
        "--eh-frame-hdr",  // libunwind finds the unwind tables through it
        "-z", "noexecstack",
        "-o", exePath,
        in("crt1.o"),
        in("crti.o"),
        objectPath,
    };
    for (const std::string& obj : extraObjects) args.push_back(obj);
    for (const char* lib : {"libbezel_runtime.a", "libc++.a", "libc++abi.a",
                            "libunwind.a", "libc.a",
                            "libclang_rt.builtins-x86_64.a", "crtn.o"})
        args.push_back(in(lib));
    return args;
}

// A path-independent fingerprint of the link recipe, for cache keying. It is the
// real command line with its three PATH inputs replaced by placeholders:
//   * the object and executable paths are per-invocation temporaries — the
//     linked bytes do not depend on them, and keying on them would defeat any
//     cache outright;
//   * the runtime archive's PATH is abstracted because a caller keys on the
//     archive's CONTENT (its hash) instead — that is the load-bearing input, and
//     abstracting the path lets two checkouts with byte-identical runtimes share
//     entries. Whether a runtime is linked AT ALL is still visible (the
//     placeholder is absent when no path was injected).
// Everything else — the compiler name, every flag, every library, and their
// ORDER — appears verbatim, so any recipe change changes this string.
std::string Driver::linkRecipeSignature(bool sanitizeAddress) {
    const std::string rt = runtimeLibraryPath();
    return linkCommandLine("<OBJ>", "<EXE>", /*extraObjects=*/{}, sanitizeAddress,
                           rt.empty() ? std::string() : std::string("<RUNTIME>"));
}

// Link a native object (plus any §2.5 dependency objects) into an executable
// using clang (the project's toolchain). Returns true on success. The
// dependency objects supply the definitions of the imported symbols the
// importer's object references as externals (issue #328 inc 3).
bool Driver::linkExecutableObject(const std::string& objectPath,
                                  const std::string& exePath,
                                  const std::vector<Dependency>& deps,
                                  const codegen::CodegenOptions& opts) {
    std::vector<std::string> depObjects;
    for (const Dependency& dep : deps)
        if (!dep.objectPath.empty()) depObjects.push_back(dep.objectPath);
    if (linkMode_ == LinkMode::SelfContained) {
        // #6654: run the bundle's ld.lld directly, from an argv vector rather
        // than a shell line, so an install path with spaces or shell
        // metacharacters links too. main.cpp has already rejected
        // --sanitize=address in this mode (ASan does not support musl).
        const std::vector<std::string> args =
            selfContainedLinkArgs(objectPath, exePath, depObjects, bundleDir_);
        std::vector<llvm::StringRef> argv(args.begin(), args.end());
        std::string why;
        const int rc = llvm::sys::ExecuteAndWait(args.front(), argv,
                                                 /*Env=*/std::nullopt,
                                                 /*Redirects=*/{},
                                                 /*SecondsToWait=*/0,
                                                 /*MemoryLimit=*/0, &why);
        if (rc == 0) return true;
        std::cerr << "bezelc: link error";
        if (!why.empty()) std::cerr << ": " << why;
        std::cerr << "\n";
        return false;
    }
    const std::string cmd = linkCommandLine(objectPath, exePath, depObjects,
                                            opts.sanitizeAddress,
                                            runtimeLibraryPath());
    if (std::system(cmd.c_str()) == 0) return true;
    std::cerr << "bezelc: link error\n";
    return false;
}

CompileResult Driver::compileFile(const std::string& path,
                                  const std::string& outputPath) {
    // The no-dependency call is single-module compilation, unchanged.
    return compileFile(path, outputPath, /*deps=*/{});
}

CompileResult Driver::compileFile(const std::string& path,
                                  const std::string& outputPath,
                                  const std::vector<Dependency>& deps) {
    return compileFile(path, outputPath, deps, codegen::CodegenOptions{});
}

// compileFile is EXACTLY the composition of its two halves — compile the
// executable-mode object, then link it — so the shipping AOT path and the split
// entry points can never drift: there is one front-end (compileExecutableObject)
// and one link recipe (linkExecutableObject), and this is their only caller
// ordering. The object is a build temporary here, removed on both exits, so a
// bezelc invocation is byte-for-byte what it was when the two halves were one
// function.
//
// The one observable difference from the pre-split code is on the LINK-FAILURE
// path: warnings recorded by a clean front-end are now printed (by
// compileExecutableObject) BEFORE "bezelc: link error", where previously the
// early return skipped them. A failing link is an infrastructure failure, not a
// language-level outcome, and no caller inspects that ordering.
CompileResult Driver::compileFile(const std::string& path,
                                  const std::string& outputPath,
                                  const std::vector<Dependency>& deps,
                                  const codegen::CodegenOptions& opts) {
    // An empty outputPath is the front-end-only call (no codegen, no §33.5
    // entry-point check): compileExecutableObject with no object to write.
    if (outputPath.empty())
        return compileExecutableObject(path, /*objectPath=*/"", deps, opts);

    const std::string objectPath = outputPath + ".o";
    // §2.8.1 rule 3 (#1729, v0.188): the loader's metadata-side dedup
    // collapses bit-identical duplicates of one moduleName (the diamond-
    // assembly shape). The link step still sees every dependency object
    // unless we filter the `deps` to the dedup'd set — otherwise the
    // dedupped second copy is double-linked and fails with "multiple
    // definition of …". Compile-time only; the surviving paths are
    // thrown away after the link.
    std::vector<std::string> survivingDepPaths;
    CompileResult cc = compileExecutableObject(path, objectPath, deps, opts,
                                               &survivingDepPaths);
    if (!cc.success) return cc;
    // Build the filtered-deps list: keep only deps whose metadataPath
    // survived the loader's dedup, AND dedup by metadataPath so two deps
    // pointing at the same metadata (which is also the typical diamond
    // shape — App.bzl imports Base twice, once via LibA and once via LibB)
    // link only the canonical copy. An empty `survivingDepPaths` means
    // the caller did not opt in to the dedup reporting (older test
    // harnesses, the front-end-only path); fall back to the original
    // deps — the dedup simply cannot reach the link in that case, which
    // matches the pre-#1729 behavior.
    std::vector<Dependency> linkDeps;
    if (!survivingDepPaths.empty()) {
        std::unordered_set<std::string> survivors(survivingDepPaths.begin(),
                                                  survivingDepPaths.end());
        std::unordered_set<std::string> seenMeta;
        linkDeps.reserve(deps.size());
        for (const Dependency& dep : deps) {
            // Empty metadataPath = no loader work; pass the dep through.
            // (Such deps have no module to dedup; they typically carry an
            // object-only entry to link against.)
            if (dep.metadataPath.empty()) {
                linkDeps.push_back(dep);
                continue;
            }
            if (!survivors.count(dep.metadataPath)) continue;
            // Among the surviving deps, dedup by metadataPath so a diamond
            // that names the same metadata file twice links only once.
            if (!seenMeta.insert(dep.metadataPath).second) continue;
            linkDeps.push_back(dep);
        }
    }
    if (!linkExecutableObject(objectPath, outputPath,
                              linkDeps.empty() ? deps : linkDeps, opts)) {
        std::remove(objectPath.c_str());
        return CompileResult{false, cc.errorCount + 1};
    }
    std::remove(objectPath.c_str());
    return cc;
}

// The FRONT-END half of the executable build: everything compileFile does up to
// and including `emitObjectFile`, leaving the native object at `objectPath` and
// performing NO link. An empty `objectPath` runs the front-end only (no codegen,
// no §33.5 entry-point check) — the historical `compileFile(path, "")` shape.
//
// Split out for the AOT test harness's two-level cache: the emitted object is a
// pure function of (this compiler's code, `opts`, the source text) — codegen
// includes no runtime header and never reads the runtime archive; the runtime is
// consumed by the LINK alone (linkCommandLine). Keying the two halves separately
// therefore lets a runtime-only rebuild keep cached objects valid, and a
// codegen-only rebuild keep cached LINK products valid for every object that
// came out unchanged.
CompileResult Driver::compileExecutableObject(
    const std::string& path, const std::string& objectPath,
    const std::vector<Dependency>& deps, const codegen::CodegenOptions& opts,
    std::vector<std::string>* survivingDepPaths) {
    std::string source;
    if (!readFile(path, source)) {
        std::cerr << "bezelc: error: cannot open '" << path << "'\n";
        return CompileResult{false, 1};
    }

    DiagnosticEngine diagnostics;

    // Phase pipeline (§2, §33). Each phase is a stub today; this establishes
    // the order in which the milestones will fill them in.
    Lexer lexer(source, diagnostics);
    Parser parser(lexer, diagnostics);
    auto unit = parser.parseCompilationUnit();

    // §2.6 (build phases): parse must complete cleanly before the later
    // phases (type resolution, type-check, ownership) run. The parser returns
    // an error-recovery AST even after queueing parse diagnostics, and the
    // front-end passes unconditionally deref AST children that the grammar
    // guarantees non-null but a partial recovery leaves null (e.g. a `const`
    // whose initializer is the malformed `1 + ;` leaves a `BinaryExpr` with a
    // null right operand). Running those passes on such a tree crashed the
    // compiler — a `unique_ptr::operator*()` abort — before the already-queued
    // parse diagnostic was ever printed (#1622; #1615 was one such deref).
    // Gate the whole front-end on a clean parse, exactly as the entry-point
    // check and codegen below already gate on a clean front-end. Valid programs
    // (no parse errors) are unaffected: the block runs precisely as before.
    if (unit && !diagnostics.hasErrors()) {
        // Proposal 0082 §3 stage-1 PROTOTYPE (#3048), OFF BY DEFAULT: rewrite
        // `var x := await <fresh Task<T> producer>;` into the two-line form
        // `using var $t := <producer>; var x := await $t;` — a source-level
        // macro expansion into today's language, so every pass below runs
        // UNMODIFIED over an ordinary `using var` (§28.10). With the flag off
        // this call returns immediately and the pipeline is unchanged.
        maybeDesugarScopedAwaitBinds(opts.scopedAwaitBind, source, deps, *unit);
        // stdlib §2.20 (#2047): make the auto-imported `Result<T, E>` choice
        // available by injecting its synthesized declaration before symbol
        // collection, so user references to `Result<T, E>` resolve.
        injectStdlibPrelude(*unit);
        // Sema milestone — runs in pass order: symbol collection,
        // type resolution, expression typecheck. Each pass annotates
        // the AST via side-tables on SemaContext.
        sema::SemaContext semaCtx(diagnostics);
        // fix-forward #9457 (second): one compilation's ref-store masks only.
        refstore::reset();
        // fix #9293 fix-forward 2: one compilation's §28.14 receiver-capture
        // requirements only (sema/ScopedReceiverRequirement.hpp).
        scopedreq::reset();
        // fix #10112 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361):
        // one compilation's §14.2 bound bindings only
        // (sema/IfaceBound.hpp). The table is keyed by an AST node's ADDRESS,
        // and that address belongs to ONE compilation's AST: a stale entry
        // read after the AST is freed is a dangling pointer, not merely a
        // stale value.
        sema::clearIfaceBounds();
        // §28.3 *Diagnostics* trust-admission report mode (v0.307, #4605).
        // Off by default; set before any pass runs so every admission site in
        // the ownership pass can consult it.
        semaCtx.setReportTrustAdmissions(opts.reportTrustAdmissions);
        sema::collectSymbols(*unit, semaCtx);
        // §2.8.1 rule 5 (#1729, v0.188): the root compilation's module name
        // must not collide with an implementation-provided stdlib module.
        // Detected here (after symbol collection, where the ModuleDecl's
        // name is attached to the SemaContext) and BEFORE the loader runs so
        // the diagnostic names the user's own source. §2.8.1 rules 3+5:
        // stdlib modules cannot be re-declared by user code.
        //
        // The SemaContext's ModuleSymbol carries the LEAF name only (the
        // short identifier, not the dotted form — moduleSymbolName in
        // SymbolCollection.cpp takes parts.back()); the impl-provided set
        // uses the full dotted form, so we must reconstruct the full name
        // from the AST's QualifiedName. Mirrors the §2.8.1 rule 4 self-
        // import reconstruction in TypeResolution.cpp's sourceImports loop.
        std::string rootDottedName;
        if (unit->module && unit->module->name) {
            for (std::size_t i = 0; i < unit->module->name->parts.size(); ++i) {
                if (i != 0) rootDottedName += '.';
                rootDottedName += std::string(unit->module->name->parts[i]);
            }
        }
        if (!rootDottedName.empty() &&
            bezel::module::isImplProvidedModuleName(rootDottedName)) {
            std::cerr << "bezelc: error: source file '" << path
                      << "' declares module '" << rootDottedName
                      << "', which is an implementation-provided module name "
                         "(§2.8.1 rules 3+5); stdlib modules cannot be "
                         "re-declared by user code\n";
            return CompileResult{false, 1};
        }
        // §2.5 / §2.6 step 2 (issue #328 inc 3): load each dependency's
        // public-interface metadata into the cross-module symbol table BEFORE
        // type resolution, so the importer's `import`s and cross-module
        // references bind (§2.2) and type-check (§2.6 step 3) against the
        // imported signatures. Symbol collection runs first (it establishes
        // THIS module's symbols); the loader adds imported types as a separate,
        // import-gated set. With no dependencies this loop is a no-op and the
        // pipeline is byte-for-byte the single-module path.
        // §2.5 / #1487: load ALL dependencies in two global passes (all exported
        // type shells registered, then all members filled) so a Named reference
        // in one dependency to a user type declared in ANOTHER binds by name
        // regardless of the order the `--import`s are listed. The old per-dep loop
        // resolved artifact N's references before artifact N+1 loaded, silently
        // degrading a forward reference to a garbage-valued TypeRef.
        //
        // §2.8.1 rules 3+5 (#1729, v0.188): the loader receives the root's
        // module name so it can reject a dep that re-declares it (rule 3's
        // "dep declaring a name the root also declares") or one of the
        // stdlib's impl-provided names (rule 5). `survivingDepPaths` collects
        // the dedup'd set so compileFile can pass exactly those to the link
        // step (otherwise a diamond-assembly duplicate fails the link).
        {
            std::vector<std::string> depMetaPaths;
            depMetaPaths.reserve(deps.size());
            for (const Dependency& dep : deps)
                if (!dep.metadataPath.empty())
                    depMetaPaths.push_back(dep.metadataPath);
            // §2.8.4 rule 4 (#1733): loadDependencies sets `depErr` when it
            // rejects an executable artifact presented as a dependency; print that
            // (it names the artifact + its kind) instead of the generic message.
            std::string depErr, failedPath;
            std::vector<std::string> depSurvivors;
            // Use the full dotted root name (not the leaf on semaCtx.module()
            // — see the impl-provided check above for why) so the loader
            // rejects a dep whose moduleName equals the root's FULL name
            // and so the impl-provided-name comparison in loadDependencies
            // sees the dotted form.
            std::string_view rootName = rootDottedName;
            if (!depMetaPaths.empty() &&
                !bezel::module::loadDependencies(
                    depMetaPaths, semaCtx, &depErr, &failedPath, rootName,
                    survivingDepPaths ? survivingDepPaths : &depSurvivors)) {
                if (!depErr.empty())
                    std::cerr << "bezelc: error: " << depErr << "\n";
                else
                    std::cerr
                        << "bezelc: error: cannot load module metadata from '"
                        << failedPath << "'\n";
                return CompileResult{false, 1};
            }
        }
        // fix #7680 (stdlib §2.5 / §7.1-§7.2, spec §2.8.3 rule 3, v0.355) and
        // fix #10514 (stdlib §2.20 / §9 / §19, v0.361): the stdlib prelude
        // types are ONE type program-wide, so an imported reference to one
        // binds to this module's own copy of it. After the loader (which is
        // what leaves such a reference unbound), before type resolution (which
        // is what reads the bound symbol).
        bindImportedPreludeTypes(semaCtx);
        sema::resolveTypes(*unit, semaCtx);
        // fix #10593 (§12.10 / §2.6, v0.361): the §12.10 circular-inheritance
        // refusal is FATAL, and the front-end STOPS at it.
        //
        // §12.10 (v0.361) "Inheritance cycles": "An inheritance cycle is a
        // compile error. … The compiler detects the cycle and reports an
        // error naming the participating types; the cycle is never silently
        // broken or otherwise tolerated." The program is therefore REFUSED
        // here, and the phases below must not run on it: they walk the
        // base-type graph the refusal just declared ILL-FORMED, and the
        // expression phase's base-chain walks (`ExprTC::lookupMember`, §26.5's
        // `extensionFindMatchingAncestor`) had no cycle guard, so they
        // followed the cycle without end — MEASURED on this tree's base
        // (r30-c1): the compile never returns (unbounded growth in
        // `lookupMember`'s BFS frontier, then an OOM kill). The same run also
        // reported a SECOND, unrelated diagnostic for a program already
        // refused (a §5.1 argument conversion) — noise the §12.10 refusal
        // makes unnecessary, because the program is ill-formed for the cycle
        // alone.
        //
        // A phase that runs on a program an earlier phase has already refused
        // is a phase that must defend itself against a graph the earlier
        // phase declared ill-formed; gating the expression phase on the
        // refusal makes the whole family unreachable instead of guarding one
        // walk at a time. The phases that follow the expression phase are
        // gated with it because they CONSUME its output (the pure-body check
        // needs resolved call targets, the definite-assignment check needs
        // the scope structure ExprTypecheck built, the ownership pass needs
        // resolved local symbols + producer info): without the expression
        // phase they have nothing to read.
        if (!sema::refusedCircularInheritance(diagnostics)) {
            sema::typecheckExpressions(*unit, semaCtx);
            // §22.15 (v0.202, #2052): enforce the pure-body rule set on every
            // pure member. Runs after typecheck so resolved call targets and
            // expression types are available.
            sema::checkPureBodies(*unit, semaCtx);
            // Definite-assignment runs after expression typecheck so it
            // can see the same scope structure ExprTypecheck built.
            sema::checkDefiniteAssignment(*unit, semaCtx);
            // §2.5 / §22.13 (#797): reject circular static-initialization
            // dependencies — runs after typecheck so static-member references are
            // resolved.
            sema::checkStaticInitCycles(*unit, semaCtx);
            // fix #4865 / §17.14 / §22.12: reject cyclic class-level const
            // initializers (e.g. `K1 := K2; K2 := K1`) — without detection
            // codegen's `constMemberValue` re-lowers the referenced const and
            // recurses unboundedly into the same pair (SIGSEGV). Runs after
            // typecheck, alongside the cross-type static-init cycle pass.
            sema::checkConstInitCycles(*unit, semaCtx);

            // Ownership milestone — runs after sema since it needs
            // resolved local symbols + producer info.
            ownership::checkOwnership(*unit, semaCtx);
            // fix #3302 / #8496 (§29.11, v0.360): the terminal-accessor
            // provenance warning — a Warning only, so it changes no acceptance.
            ownership::checkTerminalAccessorProvenance(*unit, semaCtx);
        }

        // Stub passes kept around so the milestone scaffolding doesn't
        // bit-rot — they no-op until their own sub-milestones land.
        TypeChecker typeChecker(diagnostics);
        typeChecker.check(*unit);

        OwnershipChecker ownershipChecker(diagnostics);
        ownershipChecker.check(*unit);

        // §33.5: an executable build requires exactly one qualifying `Main`.
        // Scoped to the executable path (non-empty objectPath) so library
        // compilation and the sema/JIT test harnesses — which run the shared
        // front-end on snippets that legitimately omit `Main` (§33.6) — are
        // not failed by this requirement. Only run when the front-end is
        // otherwise clean, to avoid cascading on already-broken programs.
        if (!objectPath.empty() && !diagnostics.hasErrors()) {
            sema::checkEntryPoint(*unit, semaCtx);
        }

        // Codegen: when an object path is requested and the front-end is
        // clean, lower to LLVM and emit a native object. (The link is the
        // caller's step — compileFile's second half.)
        if (!objectPath.empty() && !diagnostics.hasErrors()) {
            llvm::LLVMContext llvmCtx;
            auto module = codegen::emitModule(*unit, semaCtx, llvmCtx, opts);
            // §2.6 step 4: embed the module's public-interface metadata in a
            // dedicated `.bezel.meta` object section so downstream `import`
            // resolution (§2.5) can read this module's interface without its
            // sources. Single call into the builder/emit helper (#328 inc 2).
            if (module) {
                // §14 / #662c: pass `source` so ctor/dtor bodies for generic
                // classes are span-extracted into the metadata (Foundation C).
                // §2.8.4 rule 1 (#1733): this is the EXECUTABLE build path
                // (non-empty objectPath, entry-point-checked above) — record
                // the artifact as executable-kind so an importer rejects it as a
                // dependency (§2.8.4 rule 4).
                bezel::module::embedModuleMetadata(*module, semaCtx, source,
                                                   /*isExecutable=*/true, path);
            }
            std::string err;
            if (!module || !codegen::emitObjectFile(*module, objectPath, err,
                                                    opts.sanitizeAddress)) {
                // Print any diagnostics recorded during codegen (e.g. "not yet
                // implemented") before reporting the codegen failure (#628 pt 1).
                for (const Diagnostic& diag : diagnostics.diagnostics()) {
                    renderDiagnostic(path, diag);
                }
                if (!err.empty())
                    std::cerr << "bezelc: codegen error: " << err << "\n";
                return CompileResult{false, diagnostics.errorCount() + 1};
            }
        }
    }

    for (const Diagnostic& diag : diagnostics.diagnostics()) {
        renderDiagnostic(path, diag);
    }

    CompileResult result;
    result.errorCount = diagnostics.errorCount();
    result.success = !diagnostics.hasErrors();
    return result;
}

CompileResult Driver::compileObject(const std::string& path,
                                    const std::string& objectPath,
                                    const std::vector<Dependency>& deps,
                                    const codegen::CodegenOptions& opts) {
    std::string source;
    if (!readFile(path, source)) {
        std::cerr << "bezelc: error: cannot open '" << path << "'\n";
        return CompileResult{false, 1};
    }

    DiagnosticEngine diagnostics;
    Lexer lexer(source, diagnostics);
    Parser parser(lexer, diagnostics);
    auto unit = parser.parseCompilationUnit();

    // §2.6 (build phases) / #1622: do not run the front-end on an error-
    // recovery AST. See compileFile for the full rationale — the same parse-
    // gates-the-front-end rule applies to this library/object path.
    if (unit && !diagnostics.hasErrors()) {
        // Proposal 0082 §3 stage-1 PROTOTYPE (#3048), OFF BY DEFAULT — the
        // library/object path mirrors compileExecutableObject. (#4488: `opts`
        // is no longer read for this ONE bit only — see the `libOpts` block
        // below, which now DERIVES the library build's codegen options from
        // the caller's rather than default-constructing them.)
        maybeDesugarScopedAwaitBinds(opts.scopedAwaitBind, source, deps, *unit);
        // stdlib §2.20 (#2047): inject the auto-imported `Result<T, E>` choice
        // (the library/object path mirrors compileFile).
        injectStdlibPrelude(*unit);
        sema::SemaContext semaCtx(diagnostics);
        // fix-forward #9457 (second): one compilation's ref-store masks only.
        refstore::reset();
        // fix #9293 fix-forward 2: one compilation's §28.14 receiver-capture
        // requirements only (sema/ScopedReceiverRequirement.hpp).
        scopedreq::reset();
        // fix #10112 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361):
        // one compilation's §14.2 bound bindings only
        // (sema/IfaceBound.hpp). The table is keyed by an AST node's ADDRESS,
        // and that address belongs to ONE compilation's AST: a stale entry
        // read after the AST is freed is a dangling pointer, not merely a
        // stale value.
        sema::clearIfaceBounds();
        // §28.3 *Diagnostics* trust-admission report mode (v0.307, #4605).
        // Off by default; set before any pass runs so every admission site in
        // the ownership pass can consult it.
        semaCtx.setReportTrustAdmissions(opts.reportTrustAdmissions);
        sema::collectSymbols(*unit, semaCtx);
        // §2.8.1 rule 5 (#1729, v0.188): impl-provided-name check (mirrors
        // compileExecutableObject). The SemaContext's ModuleSymbol carries
        // the leaf only — reconstruct the full dotted name from the AST.
        std::string rootDottedName;
        if (unit->module && unit->module->name) {
            for (std::size_t i = 0; i < unit->module->name->parts.size(); ++i) {
                if (i != 0) rootDottedName += '.';
                rootDottedName += std::string(unit->module->name->parts[i]);
            }
        }
        if (!rootDottedName.empty() &&
            bezel::module::isImplProvidedModuleName(rootDottedName)) {
            std::cerr << "bezelc: error: source file '" << path
                      << "' declares module '" << rootDottedName
                      << "', which is an implementation-provided module name "
                         "(§2.8.1 rules 3+5); stdlib modules cannot be "
                         "re-declared by user code\n";
            return CompileResult{false, 1};
        }
        // §2.5: a library may itself import dependencies (acyclic). #1487: load
        // them in two global passes (see the compileFile path) so cross-artifact
        // Named references resolve independently of the `--import` order.
        // §2.8.1 rules 3+5 (#1729, v0.188): pass the root name so the loader
        // can reject a dep that re-declares it or declares an impl-provided
        // name. compileObject does no linking, so no survivingPaths needed.
        {
            std::vector<std::string> depMetaPaths;
            depMetaPaths.reserve(deps.size());
            for (const Dependency& dep : deps)
                if (!dep.metadataPath.empty())
                    depMetaPaths.push_back(dep.metadataPath);
            // §2.8.4 rule 4 (#1733): reject an executable artifact presented as
            // a dependency — see the compileFile path above for the rationale.
            std::string depErr, failedPath;
            std::string_view rootName = rootDottedName;
            if (!depMetaPaths.empty() &&
                !bezel::module::loadDependencies(depMetaPaths, semaCtx, &depErr,
                                                 &failedPath, rootName)) {
                if (!depErr.empty())
                    std::cerr << "bezelc: error: " << depErr << "\n";
                else
                    std::cerr
                        << "bezelc: error: cannot load module metadata from '"
                        << failedPath << "'\n";
                return CompileResult{false, 1};
            }
        }
        // fix #7680 (stdlib §2.5 / §7.1-§7.2, spec §2.8.3 rule 3, v0.355) and
        // fix #10514 (stdlib §2.20 / §9 / §19, v0.361): the stdlib prelude
        // types are ONE type program-wide, so an imported reference to one
        // binds to this module's own copy of it. After the loader (which is
        // what leaves such a reference unbound), before type resolution (which
        // is what reads the bound symbol).
        bindImportedPreludeTypes(semaCtx);
        sema::resolveTypes(*unit, semaCtx);
        // fix #10593 (§12.10 / §2.6, v0.361): the §12.10 circular-inheritance
        // refusal is FATAL and the front-end STOPS at it — see
        // compileExecutableObject's own gate for the full rationale. This is
        // the `bezelc -c` path, so it is the one the lit track runs.
        if (!sema::refusedCircularInheritance(diagnostics)) {
            sema::typecheckExpressions(*unit, semaCtx);
            // §22.15 (v0.202, #2052): enforce the pure-body rule set on every
            // pure member. Runs after typecheck so resolved call targets and
            // expression types are available.
            sema::checkPureBodies(*unit, semaCtx);
            sema::checkDefiniteAssignment(*unit, semaCtx);
            sema::checkStaticInitCycles(*unit, semaCtx);  // §2.5 / #797
            // fix #4865 / §17.14 / §22.12: cyclic class-level const initializer
            // detection — codegen's constMemberValue recurses unboundedly on a
            // cycle (SIGSEGV), so the rejection must happen in sema.
            sema::checkConstInitCycles(*unit, semaCtx);
            ownership::checkOwnership(*unit, semaCtx);
            // fix #3302 / #8496 (§29.11, v0.360): see compileExecutableObject.
            ownership::checkTerminalAccessorProvenance(*unit, semaCtx);
        }

        TypeChecker typeChecker(diagnostics);
        typeChecker.check(*unit);
        OwnershipChecker ownershipChecker(diagnostics);
        ownershipChecker.check(*unit);

        // §33.6: a library has no `Main` requirement — the entry-point check is
        // intentionally NOT run here (that is the executable path's concern).
        if (!diagnostics.hasErrors()) {
            llvm::LLVMContext llvmCtx;
            // per §33.1/§2.4/§33.6 (#1563): this artifact is a library, never
            // the executable's main module (it is either compiled standalone
            // as a library or loaded elsewhere as a dependency, §2.5) — a
            // qualifying `Main` here is an ordinary method, not the native
            // process entry point. Without this, a class's qualifying `Main`
            // was unconditionally lowered to the native `main` symbol even in
            // a library build, so importing this artifact into an executable
            // that has its own `Main` failed to link with a duplicate
            // definition of `main`.
            //
            // fix #4488, per §28.2 and §22.16 (v0.306): DERIVE the library
            // build's options from the caller's rather than default-
            // constructing them. Both checked modes are, in the spec's own
            // words, "a per-build choice between two conformance modes"
            // (§28.2 "Use after disposal; checked disposal mode"; §22.16
            // "`ensures` and `invariant` run under checked-contracts mode")
            // — a *build*, not a translation unit. Their instrumentation is
            // EMITTED into the code (the §28.2 disposed-flag entry guard and
            // the §22.7 watermark guard; the §22.16 clause evaluations), so a
            // dependency compiled without it simply has no checks and nothing
            // at link time can add them back. Default-constructing `libOpts`
            // therefore silently downgraded every `-c` artifact to unchecked,
            // and a program built `--checked-disposal` ran its imported code
            // unchecked while appearing to be in checked mode.
            //
            // Deriving (rather than copying field-by-field) is the point: a
            // field added to CodegenOptions later is carried onto this path by
            // default, so the next emitted flag cannot be forgotten here. Only
            // the fields whose meaning is specific to the library artifact are
            // overridden below, each with its reason.
            codegen::CodegenOptions libOpts = opts;
            // per §33.1/§2.4/§33.6 (#1563), as above: a library artifact is
            // never the executable's main module.
            libOpts.isMainModule = false;
            // NOT forwarded, deliberately (#4488): --sanitize=address is an
            // *executable-build* option, not an emitted-semantics one. It
            // requires the final link to pull in the ASan runtime that defines
            // `__asan_report_*` / `asan.module_ctor`, and this path performs no
            // link (main.cpp rejects `-c --sanitize=address` outright for that
            // reason). Dropping it costs only redzone instrumentation inside
            // the dependency: the executable's ASan runtime interposes malloc
            // process-wide, so the dependency's allocations are still covered
            // by leak/double-free detection — the fallback checkedDisposal and
            // checkedContracts do not have.
            libOpts.sanitizeAddress = false;
            auto module = codegen::emitModule(*unit, semaCtx, llvmCtx, libOpts);
            // §2.6 step 4: embed the public-interface metadata so an importer's
            // loader can read this object's interface (issue #328 inc 1/2/3).
            // §14 / #662c: pass `source` for ctor/dtor body export.
            if (module)
                bezel::module::embedModuleMetadata(*module, semaCtx, source,
                                                   /*isExecutable=*/false, path);
            std::string err;
            if (!module || !codegen::emitObjectFile(*module, objectPath, err)) {
                // Print codegen diagnostics (e.g. "not yet implemented") before
                // failing (#628 pt 1).
                for (const Diagnostic& diag : diagnostics.diagnostics()) {
                    renderDiagnostic(path, diag);
                }
                if (!err.empty())
                    std::cerr << "bezelc: codegen error: " << err << "\n";
                return CompileResult{false, diagnostics.errorCount() + 1};
            }
        }
    }

    for (const Diagnostic& diag : diagnostics.diagnostics()) {
        renderDiagnostic(path, diag);
    }

    CompileResult result;
    result.errorCount = diagnostics.errorCount();
    result.success = !diagnostics.hasErrors();
    return result;
}

} // namespace bezel
