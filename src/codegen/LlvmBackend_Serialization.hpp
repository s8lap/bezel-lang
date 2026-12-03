#pragma once

// fix #10193 (stdlib §2.14 / §2.15 / §4.6 / §28.3 / §28.9, v0.361): the ONE
// classifier for the built-in deserializers' STRING-returning read members.
//
// WHY THIS HEADER EXISTS. One question about a built-in deserializer's read
// surface is asked from TWO translation units, and the two answers must agree:
//
//   1. the LOWERING (LlvmBackend_Serialization.cpp,
//      `Emitter::lowerDeserializerReadMethod`): "which runtime read does this
//      call name?" — the built-in deserializers carry NO member surface in
//      sema (their classes have a null `decl`), so the ordinary member
//      dispatch cannot find the call and the read surface is recognised
//      STRUCTURALLY, exactly as `tryLowerSerializationCall` recognises the
//      concrete format classes;
//
//   2. the CONSUMER-SIDE CLASSIFICATION (LlvmBackend_Setup.cpp's
//      `Emitter::isPlusOneStringProducer`): "does this call mint a FRESH
//      `string` the CALLER owns?" — `bz_binder_read_string` /
//      `bz_binder_read_field_name` each "return a newly-allocated
//      bz_string_struct* (caller owns)": a `malloc`'d header whose rc is set
//      to 1 (`bz_string_init_rc`), the producer's reference (§28.3's "Fresh
//      productions are owned", §28.9's "the implementation reclaims the
//      production", §4.6's "`string` is runtime-managed: its memory is
//      reclaimed automatically"). So the caller holds exactly ONE reference
//      and must discharge it.
//
// This header is the ONE place both read, so the two cannot drift — the same
// discipline `LlvmBackend_Console.hpp` states for the built-in console's
// `ReadLine`, `LlvmBackend_TextReader.hpp` for the §7.4 reader's members, and
// `LlvmBackend_IndexerParams.hpp` for the indexer's index-parameter shape.
//
// THE RECEIVER. stdlib §2.14 (v0.361) declares the vocabulary interface:
//
//   public interface IDeserializer
//     method ReadString(): string;
//     method ReadFieldName(): string;
//     …
//   end IDeserializer;
//
// and stdlib §2.15 declares the two concrete formats that implement it —
// `BinaryDeserializer` and `JsonDeserializer` — in `System.Serialization`.
// All THREE receivers denote the same read surface: the concrete object is
// always a `BinaryDeserializer*` / `JsonDeserializer*` at runtime and the read
// functions branch on the buffer's kind tag internally
// (`Emitter::lowerDeserializerReadMethod`'s own comment).
//
// The receiver is recognised by its TYPE — a declaration-less Named ref whose
// head is one of the three — the same discriminator `tryLowerSerializationCall`
// uses before it reaches its deserializer arms. ⇒ A USER class of the same
// name carries a real `declaration` and has its OWN member surface and its own
// dispatch, so it is NOT this builtin; a user type that merely spells
// `ReadString` is not this builtin either.
//
// THE MEMBERS. Two of the §2.14 read members return a `string` — `ReadString`
// and `ReadFieldName` — and both mint a fresh one. The other read members
// return a VALUE (`ReadInt`/`ReadUInt` → a `long`/`ulong`, `ReadFloat` → a
// `double`, `ReadDecimal` → a `decimal`, `ReadBool`/`TryReadNull`/
// `HasMoreElements` → a `bool`, `ReadChar` → a `char`, `BeginObject`/
// `BeginArray` → an `int`) and `SkipValue`/`EndObject`/`EndArray` return
// nothing: §28.9 covers the RUNTIME-MANAGED types, so a value-typed result
// mints no reference and there is nothing for the caller to discharge.
//
// THE ARITY. §2.14 declares every read member with NO parameter, so only the
// zero-argument call is the built-in member.

#include <string_view>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen {

// Which built-in deserializer a member access is on (§2.14 / §2.15).
enum class BuiltinDeserializerKind {
    None,       // not a built-in deserializer — the ordinary dispatch owns it
    Binary,     // `BinaryDeserializer` (stdlib §2.15)
    Json,       // `JsonDeserializer` (stdlib §2.15)
    Interface,  // `IDeserializer` (stdlib §2.14)
};

// The RECEIVER of a member access on a built-in deserializer: the ONE
// recognition the whole §2.14 read surface shares.
//
// ⇒ The TYPED receiver — a value of one of the three built-in deserializer
//   types, recognised by its TYPE (a declaration-less Named ref whose head is
//   `BinaryDeserializer` / `JsonDeserializer` / `IDeserializer`), the same
//   discriminator `tryLowerSerializationCall` uses before it reaches its
//   deserializer arms.
//
// ⇒ A USER class of the same name is excluded: it carries a real
//   `declaration`, so it has its OWN member surface and its own dispatch.
inline BuiltinDeserializerKind classifyBuiltinDeserializerReceiver(
    const ast::Expr& target, const sema::SemaContext& ctx) {
    const sema::TypeRef* rt = ctx.exprType(target);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return BuiltinDeserializerKind::None;
    // A USER type of the same name carries a real `declaration` — it is not
    // the built-in handle. (`tryLowerSerializationCall`'s own gate is the
    // same test.)
    if (rt->declaration) return BuiltinDeserializerKind::None;
    if (!rt->astNode || !rt->astNode->name ||
        rt->astNode->name->parts.empty())
        return BuiltinDeserializerKind::None;
    const std::string_view rcn = rt->headName();
    if (rcn == "BinaryDeserializer") return BuiltinDeserializerKind::Binary;
    if (rcn == "JsonDeserializer") return BuiltinDeserializerKind::Json;
    if (rcn == "IDeserializer") return BuiltinDeserializerKind::Interface;
    return BuiltinDeserializerKind::None;
}

// Which built-in deserializer STRING-returning read member a call names
// (§2.14).
enum class BuiltinDeserializerStringRead {
    None,          // not one — the ordinary dispatch owns it
    ReadString,    // `ReadString(): string`  → bz_binder_read_string
    ReadFieldName, // `ReadFieldName(): string` → bz_binder_read_field_name
};

// THE CORE — the ONE recognition: is `member`, called on the receiver
// `target`, one of the built-in deserializers' §2.14 string-returning reads?
//
// Both spellings of the call go through HERE, so the LOWERING and the
// CONSUMER-SIDE CLASSIFICATION cannot drift:
//
//   * the `.` spelling — `d.ReadString()` — the callee is an
//     `ast::MemberAccessExpr`;
//   * the `?.` spelling (§7.5) — `d?.ReadString()` on a NULLABLE
//     `IDeserializer?` — the callee is an `ast::NullCondMemberExpr`.
//
// The `?.` spelling is the SAME READ: §7.5 says "`x?.M` returns null if `x`
// is null; otherwise it performs the access", and the access performed is the
// member's own — so the non-null path mints the same fresh +1 string the `.`
// spelling mints. (The `?.` lowering runs the `.` twin — a synthetic
// `MemberAccessExpr` over a placeholder receiver — so the runtime read is
// literally the same `bz_binder_read_string` call; MEASURED: the `?.`
// spelling's IR contains `call ptr @bz_binder_read_string(ptr %19)` and the
// LSan site is the same `bz_binder_read_bz_string_raw`.)
inline BuiltinDeserializerStringRead classifyBuiltinDeserializerStringReadOf(
    std::string_view member, const ast::Expr& target,
    const sema::SemaContext& ctx) {
    if (classifyBuiltinDeserializerReceiver(target, ctx) ==
        BuiltinDeserializerKind::None)
        return BuiltinDeserializerStringRead::None;
    if (member == "ReadString") return BuiltinDeserializerStringRead::ReadString;
    if (member == "ReadFieldName")
        return BuiltinDeserializerStringRead::ReadFieldName;
    return BuiltinDeserializerStringRead::None;
}

// The `.` SPELLING — `d.ReadString()`. (§2.14)
//
// The LOWERING's question: "which runtime read does this call name?" The
// lowering reaches only the `.` spelling — the `?.` spelling lowers through
// the `.` twin (a synthetic `MemberAccessExpr`), so the LOWERING never sees a
// `NullCondMemberExpr` callee. This entry point says so EXPLICITLY, so the
// lowering can never mistake a `?.` call for a `.` one (a `?.` call reached
// the lowering directly would read through a null receiver).
inline BuiltinDeserializerStringRead classifyBuiltinDeserializerDotStringRead(
    const ast::CallExpr& call, const sema::SemaContext& ctx) {
    if (!call.callee || !call.args.empty())
        return BuiltinDeserializerStringRead::None;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return BuiltinDeserializerStringRead::None;
    return classifyBuiltinDeserializerStringReadOf(ma->member, *ma->target, ctx);
}

// EITHER SPELLING — the CONSUMER-SIDE question: "does this call mint a FRESH
// `string` the CALLER owns?" (§2.14 / §4.6 / §28.3 / §28.9)
//
// The `?.` spelling is admitted for the reason given above: on its non-null
// path it performs the SAME access and so mints the SAME fresh +1 string, and
// on its null path it yields a bare null (which carries no reference and is
// released by the null-safe release).
inline BuiltinDeserializerStringRead classifyBuiltinDeserializerStringRead(
    const ast::CallExpr& call, const sema::SemaContext& ctx) {
    if (!call.callee || !call.args.empty())
        return BuiltinDeserializerStringRead::None;
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get())) {
        if (!ma->target) return BuiltinDeserializerStringRead::None;
        return classifyBuiltinDeserializerStringReadOf(ma->member, *ma->target, ctx);
    }
    if (auto* ncm =
            dynamic_cast<const ast::NullCondMemberExpr*>(call.callee.get())) {
        if (!ncm->target) return BuiltinDeserializerStringRead::None;
        return classifyBuiltinDeserializerStringReadOf(ncm->member, *ncm->target,
                                                       ctx);
    }
    return BuiltinDeserializerStringRead::None;
}

}  // namespace bezel::codegen
