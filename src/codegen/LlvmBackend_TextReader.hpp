#pragma once

// fix #9199 (stdlib §7.4 / §2.1 / §4.6 / §28.3 / §28.9, v0.359): the ONE
// classifier for the built-in `TextReader` member calls.
//
// WHY THIS HEADER EXISTS. One question about the built-in reader's members
// is asked from TWO translation units, and the two answers must agree:
//
//   1. the LOWERING (LlvmBackend_Calls2.cpp): "is this call the built-in
//      `TextReader` member?" — the built-in `TextReader` carries NO
//      member surface in sema (it has no `TypeDecl`), so the ordinary member
//      dispatch cannot find the call and an arm must recognise it
//      STRUCTURALLY (fix #8383);
//
//   2. the CONSUMER-SIDE CLASSIFICATION (LlvmBackend_Setup.cpp's
//      `Emitter::isPlusOneStringProducer`): "does this call mint a FRESH
//      `string` the CALLER owns?" — the built-in reader's result is a fresh
//      production with `rc := 1` (`initStringRc`), so the caller holds
//      exactly ONE reference and must discharge it (fix #9199: without the
//      arm, the bound local never released it and the read text leaked once
//      per run).
//
// This header is the ONE place both read, so the two cannot drift — the same
// discipline `LlvmBackend_IndexerParams.hpp` states for the indexer's
// index-parameter shape.
//
// THE RECEIVER. stdlib §7.4 declares `ReadToEnd`, `ReadLine` and `Read` on
// the abstract `TextReader`, and §2.1 declares `Console.In` as its one
// instance. Two spellings reach the member:
//
//   * `Console.In.ReadToEnd()` — the receiver is the built-in `Console`
//     class's `In` PROPERTY read. The read itself is left UNTYPED by sema
//     (§2.1's rule, of which `Console.In` is an instance — the same
//     "syntactic receiver" treatment `Console.Out` / `Console.Error` get), so
//     the receiver is recognised SYNTACTICALLY, exactly as `tryLowerConsoleCall`
//     recognises `Console.Out.WriteLine(x)`.
//
//   * `r.ReadToEnd()` on a value of the built-in `TextReader` type — the
//     receiver is recognised by its TYPE (a declaration-less Named ref whose
//     head is `TextReader`), the same discriminator `isBuiltinTextWriterTypeRef`
//     uses for the `TextWriter` family.
//
// ⇒ A USER class of the same name is excluded: `TextReader` is a built-in
// class head, so a user declaration of that name has its OWN member surface
// and its own dispatch.
//
// ⇒ `Console.In` is the only `TextReader` instance stdlib §7.4 admits, so
// BOTH receivers denote the same reader — standard input.
//
// THE MEMBERS. §7.4 declares three, and each has its own classifier here so
// the lowering and the consumer-side classification can ask about ONE member
// each:
//
//   * `ReadToEnd(): string` — #8383's arm (the read-to-EOF member);
//   * `ReadLine(): string?` — #9260's arm (the line member, NULL at EOF);
//   * `Read(): int` — #9260's arm (the next-code-point member, -1 at EOF).
//
// ⇒ `Read()` and `ReadLine()` are the members #9260's issue names: they had
// NO lowering arm at all, so the calls degraded to a zero-initialised slot
// behind #2434's warning and read NOTHING.

#include <string_view>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeResolution.hpp"

namespace bezel::codegen {

// Which receiver the built-in `TextReader` member call has.
enum class TextReaderReceiverKind {
    None,       // not the built-in member — the ordinary dispatch owns it
    ConsoleIn,  // `Console.In.ReadToEnd()` — the syntactic receiver
    TypedValue, // `r.ReadToEnd()` on a value of the built-in `TextReader` type
};

// fix #10504 (stdlib §2.1 / §7.4, §7.5, v0.361): the ONE classifier for the
// SYNTACTIC built-in console READER receiver — the `Console.In` PROPERTY READ.
//
// WHY A SECOND CLASSIFIER. The one above classifies a member CALL of the
// built-in `Console` CLASS (`Console.ReadLine()`). This one classifies the
// console's standard-input PROPERTY READ — a DIFFERENT shape (a property
// read, not a call) — and the question is asked from TWO translation units
// that must agree:
//
//   1. the NULL-CONDITIONAL lowering (fix #10504, LlvmBackend_Calls2.cpp):
//      "is this `?.` receiver the syntactic console reader?", whose `.`
//      twin the `.` spelling's own reader lowering then serves; and
//
//   2. the CONSUMER-SIDE classification (LlvmBackend_Setup.cpp's
//      `Emitter::isPlusOneStringProducer`): "does this call mint a FRESH
//      `string` the CALLER owns?" — the `?.` spelling of §7.4's `ReadLine` /
//      `ReadToEnd` mints the same fresh rc := 1 production the `.` spelling
//      does, so the `?.` spelling's line must be released too.
//
// ⇒ ONE classifier, so the two spellings of ONE member (§7.5) cannot drift.
//
// THE RECEIVER. stdlib §2.1 (v0.361) declares, on the built-in `Console`,
//
//   public static readonly property In: TextReader;
//
// The read itself is left UNTYPED by sema outside a call-argument position
// (§2.1's rule — `consoleStreamArgumentType`), so the receiver is
// recognised SYNTACTICALLY, exactly as `tryLowerConsoleCall` recognises
// `Console.Out.WriteLine(x)`.
//
// ⇒ A VALUE named `Console` is member access, not the built-in class (fix
// #8126, §2.7 rule 1, v0.355): the receiver test asks sema whether the
// identifier may reach the built-in static arm.
//
// ⇒ A USER class named `Console` has its OWN member surface and its own
// dispatch: `receiverMayReachBuiltinStaticArm` is false for it.
//
// THE ANSWER. Whether the node IS the standard-input property read — the
// `Console.In` receiver of the `.` spelling's member access, and the
// `Console.In` receiver of the `?.` spelling's null-conditional member
// access (the two nodes differ in shape: the `.` spelling's receiver is the
// `Console.In` read's PARENT, the `?.` spelling's is the `Console.In` read
// itself).
inline bool syntacticConsoleReader(const sema::SemaContext& ctx,
                                   const ast::Expr* target) {
    // fix #10518 (spec §7.8 / §26.5 rule 2, stdlib §2.1 / §7.4, v0.361): the
    // POSTFIX-`!` WRAPPER IS TRANSPARENT.
    //
    // A.7's `PostfixBangExpr` is "`x!` is `x`'s own type" — §7.8 (v0.361):
    // "The result is the non-nullable form of the expression" — and §26.5
    // rule 2 (v0.361) reads the member of a postfix-`!` receiver "at its
    // underlying non-nullable type (§7.5, §7.8)". So `Console.In!.ReadLine()`
    // is the SAME access as `Console.In.ReadLine()`, and the receiver the
    // recognition looks at is the property read UNDER the wrapper.
    //
    // THE DEFECT (issue #10518, the READER half — the WRITER half is
    // `LlvmBackend_Console.hpp`'s `syntacticConsoleWriterFd`). Without the
    // unwrap the wrapper was the node the recognition saw, so the reader's
    // own lowering DECLINED the call and the READ NEVER HAPPENED, where the
    // `.` spelling read. MEASURED on the base (r30-c1 @ 7015bada8):
    // `Console.In!.ReadToEnd()` compiled, ran, exited 0 and read NOTHING over
    // the input "hello", where `Console.In.ReadToEnd()` printed `hello`.
    //
    // The unwrap is the house's own idiom (sema's `consoleStreamDeclaredType`
    // unwraps the same wrapper for the same reason,
    // `src/sema/ExprTypecheck_Exprs.cpp`), so the reader's recognition and
    // sema's own member-existence check cannot drift.
    //
    // §7.8's runtime assertion is VACUOUS here: the operand is stdlib §2.1's
    // `public static readonly property In: TextReader` — a NON-NULLABLE
    // static readonly property — so it is never null.
    while (const auto* pb =
               dynamic_cast<const ast::PostfixBangExpr*>(target))
        target = pb->operand.get();
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(target);
    if (!ma || !ma->target) return false;
    if (ma->member != "In") return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id || id->name != "Console") return false;
    // fix #8126 (§2.7 rule 1, v0.355): a VALUE named `Console` is member
    // access, not the built-in class.
    if (!sema::receiverMayReachBuiltinStaticArm(ctx.exprSymbol(*id)))
        return false;
    return true;
}

// The RECEIVER of a built-in `TextReader` member access (§7.4): the ONE
// recognition every member of the built-in reader shares.
//
// ⇒ The SYNTACTIC receiver `Console.In` — the built-in `Console` class's `In`
//   PROPERTY read. The read itself is left UNTYPED by sema (§2.1's rule, of
//   which `Console.In` is an instance — the same "syntactic receiver"
//   treatment `Console.Out` / `Console.Error` get), so the receiver is
//   recognised SYNTACTICALLY, exactly as `tryLowerConsoleCall` recognises
//   `Console.Out.WriteLine(x)`. A VALUE named `Console` is member access, not
//   the built-in class (fix #8126, §2.7 rule 1, v0.355).
//
// ⇒ The TYPED receiver `r` — a value of the built-in `TextReader` type,
//   recognised by its TYPE (a declaration-less Named ref whose head is
//   `TextReader`), the same discriminator `isBuiltinTextWriterTypeRef` uses
//   for the `TextWriter` family.
//
// ⇒ A USER class of the same name is excluded: `TextReader` is a built-in
//   class head, so a user declaration of that name has its OWN member surface
//   and its own dispatch.
//
// ⇒ `Console.In` is the only `TextReader` instance stdlib §7.4 admits, so
//   BOTH receivers denote the same reader — standard input.
inline TextReaderReceiverKind classifyTextReaderReceiver(
    const ast::MemberAccessExpr& ma, const sema::SemaContext& ctx) {
    if (!ma.target) return TextReaderReceiverKind::None;
    // (1) `Console.In.<member>()` — the syntactic receiver.
    if (syntacticConsoleReader(ctx, ma.target.get()))
        return TextReaderReceiverKind::ConsoleIn;
    // (2) a value of the built-in `TextReader` type.
    const sema::TypeRef* rt = ctx.exprType(*ma.target);
    if (rt && rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
        rt->headName() == "TextReader")
        return TextReaderReceiverKind::TypedValue;
    return TextReaderReceiverKind::None;
}

// The SHAPE every built-in `TextReader` member call shares (§7.4): a
// zero-argument member access on the built-in reader, whose callee sema did
// NOT resolve to a user-declared method.
//
// THE ARITY. §7.4 declares `Read()`, `ReadLine()` and `ReadToEnd()` with NO
// parameter, so only the zero-argument call is the built-in member.
//
// THE USER'S OWN MEMBER. A callee that resolves to a `MethodSymbol` is a
// user-declared member (stdlib §1's Extensibility — a user class may derive
// from `TextReader` and own its own `ReadLine`), so the ordinary dispatch
// owns it and this arm must not claim it.
inline TextReaderReceiverKind classifyTextReaderMember(
    const ast::CallExpr& call, const sema::SemaContext& ctx,
    std::string_view member) {
    if (!call.callee) return TextReaderReceiverKind::None;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return TextReaderReceiverKind::None;
    if (ma->member != member || !call.args.empty())
        return TextReaderReceiverKind::None;
    if (dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*call.callee)))
        return TextReaderReceiverKind::None;
    return classifyTextReaderReceiver(*ma, ctx);
}

// Is `call` the built-in `TextReader.ReadToEnd()` member call? (§7.4)
inline TextReaderReceiverKind classifyTextReaderReadToEnd(
    const ast::CallExpr& call, const sema::SemaContext& ctx) {
    return classifyTextReaderMember(call, ctx, "ReadToEnd");
}

// fix #9260 (stdlib §7.4, v0.359): is `call` the built-in
// `TextReader.ReadLine(): string?` member call?
//
// §7.4 declares `public abstract method ReadLine(): string?;  // null at EOF`
// on the abstract `TextReader`, and §2.1 declares `Console.In` as that
// class's ONE instance — so `Console.In.ReadLine()` and `r.ReadLine()` on a
// value of the built-in `TextReader` type are the SAME read of standard
// input, through the same arm (the §7.4 sibling of #8383's `ReadToEnd`).
inline TextReaderReceiverKind classifyTextReaderReadLine(
    const ast::CallExpr& call, const sema::SemaContext& ctx) {
    return classifyTextReaderMember(call, ctx, "ReadLine");
}

// fix #9260 (stdlib §7.4, v0.359): is `call` the built-in
// `TextReader.Read(): int` member call?
//
// §7.4 declares `public abstract method Read(): int;  // next char as int, or
// -1 at EOF` on the abstract `TextReader` — the §7.4 sibling of #8383's
// `ReadToEnd`.
inline TextReaderReceiverKind classifyTextReaderRead(
    const ast::CallExpr& call, const sema::SemaContext& ctx) {
    return classifyTextReaderMember(call, ctx, "Read");
}

}  // namespace bezel::codegen
