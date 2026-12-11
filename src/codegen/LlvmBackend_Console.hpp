#pragma once

// fix #9213 (stdlib §2.1 / §4.6 / §28.3 / §28.9, v0.359): the ONE classifier
// for the built-in `Console.ReadLine(): string?` call.
//
// WHY THIS HEADER EXISTS. One question about the built-in console's
// read-a-line member is asked from TWO translation units, and the two answers
// must agree:
//
//   1. the LOWERING (LlvmBackend_Calls2.cpp): "is this call the built-in
//      `Console.ReadLine()`?" — the built-in `Console` carries NO member
//      surface in sema (its members are matched structurally by the
//      lowerings, exactly as `tryLowerConsoleCall` matches
//      `Console.Out.WriteLine(x)`), so the ordinary member dispatch cannot
//      find the call and an arm must recognise it STRUCTURALLY;
//
//   2. the CONSUMER-SIDE CLASSIFICATION (LlvmBackend_Setup.cpp's
//      `Emitter::isPlusOneStringProducer`): "does this call mint a FRESH
//      `string` the CALLER owns?" — `emitConsoleReadLine` mints the result the
//      way every fresh string production is minted: a `malloc`'d `bz.string`
//      header whose rc is set to 1 (`initStringRc`), so the caller holds
//      exactly ONE reference and must discharge it (fix #9213: without the arm,
//      the bound local never released it and the read line leaked once per
//      read).
//
// This header is the ONE place both read, so the two cannot drift — the same
// discipline `LlvmBackend_TextReader.hpp` states for the §7.4 reader's own
// member, and `LlvmBackend_IndexerParams.hpp` for the indexer's index-
// parameter shape.
//
// THE RECEIVER. stdlib §2.1 (v0.359) declares, on the built-in `Console`,
//
//   public static method ReadLine(): string?;     // null at EOF
//
// The receiver is the built-in CLASS `Console` itself, read SYNTACTICALLY —
// the same "syntactic receiver" treatment `Console.In` / `Console.Out` /
// `Console.Error` get (§2.1's rule, of which the console's own properties are
// instances), and exactly as `tryLowerConsoleCall` recognises
// `Console.Out.WriteLine(x)`.
//
// ⇒ A VALUE named `Console` is member access, not the built-in class (fix
// #8126, §2.7 rule 1, v0.355): the receiver test asks sema whether the
// identifier may reach the built-in static arm.
//
// ⇒ A USER class named `Console` has its OWN member surface and its own
// dispatch: `receiverMayReachBuiltinStaticArm` is false for it, so the
// classifier declines it.
//
// THE NULL AT EOF. The result is `string?` and is NULL at end of input. The
// classifier says only WHETHER the call mints a fresh production — never
// whether this particular run produced a value. A NULL result carries no
// reference, and the runtime's string release is null-safe, so the
// consumer-side release needs no extra guard.
//
// fix #9255 (stdlib §2.1 / §7.4, §7.5, v0.361): the ONE classifier for the
// SYNTACTIC built-in console WRITER receiver — the `Console.Out` /
// `Console.Error` PROPERTY READS.
//
// WHY A SECOND CLASSIFIER. The one above classifies a member CALL of the
// built-in `Console` CLASS (`Console.ReadLine()`). This one classifies the
// console's STREAM PROPERTY READS — a DIFFERENT shape (a property read, not
// a call) — and the question is asked from TWO translation units that must
// agree:
//
//   1. the LOWERING (`tryLowerConsoleCall`, LlvmBackend_Calls.cpp): "is this
//      receiver the standard output, or the standard error?"; and
//
//   2. the NULL-CONDITIONAL lowering (fix #9255, LlvmBackend_Calls2.cpp):
//      "is this `?.` receiver the syntactic console writer?", whose `.`
//      twin the `.` spelling's own console lowering then serves.
//
// ⇒ ONE classifier, so the two spellings of ONE member (§7.5) cannot drift.
//
// THE RECEIVER. stdlib §2.1 (v0.361) declares, on the built-in `Console`,
//
//   public static readonly property In: TextReader;
//   public static readonly property Out: TextWriter;
//   public static readonly property Error: TextWriter;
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
// THE ANSWER. The standard stream's file descriptor — 1 for `Console.Out`,
// 2 for `Console.Error` — or 0 when the receiver is not one of the two. The
// descriptor is the console lowering's own: `Console.Out` lowers to 1 and
// `Console.Error` to 2 (fix #7792, LlvmBackend_Exprs.cpp).

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"

namespace bezel::codegen {

// Is `call` the built-in `Console.ReadLine(): string?` member call? (§2.1)
inline bool isBuiltinConsoleReadLine(const ast::CallExpr& call,
                                     const sema::SemaContext& ctx) {
    if (!call.callee) return false;
    // §2.1: `ReadLine()` takes no argument.
    if (!call.args.empty()) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return false;
    if (ma->member != "ReadLine") return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id || id->name != "Console") return false;
    // fix #8126 (§2.7 rule 1, v0.355): a VALUE named `Console` is member
    // access, not the built-in class.
    return sema::receiverMayReachBuiltinStaticArm(ctx.exprSymbol(*id));
}

// fix #9255 (stdlib §2.1 / §7.4, §7.5, v0.361): the standard stream a
// SYNTACTIC console writer receiver denotes — 1 for `Console.Out`, 2 for
// `Console.Error`, 0 when the receiver is not one of the two.
//
// The classifier is SYNTACTIC because sema leaves the built-in console
// stream property read UNTYPED outside a call-argument position (§2.1's
// rule — `consoleStreamArgumentType`), exactly as `tryLowerConsoleCall`
// recognises `Console.Out.WriteLine(x)`.
inline int syntacticConsoleWriterFd(const sema::SemaContext& ctx,
                                     const ast::Expr* target) {
    if (!target) return 0;
    // fix #10518 (spec §7.8 / §26.5 rule 2, stdlib §2.1 / §7.4, v0.361): the
    // POSTFIX-`!` WRAPPER IS TRANSPARENT.
    //
    // A.7's `PostfixBangExpr` is "`x!` is `x`'s own type" — §7.8 (v0.361):
    // "`x!` asserts non-nullness … The result is the non-nullable form of the
    // expression" — and §26.5 rule 2 (v0.361) reads the member of a
    // postfix-`!` receiver "at its underlying non-nullable type (§7.5,
    // §7.8)". So `Console.Out!.WriteLine(x)` is the SAME access as
    // `Console.Out.WriteLine(x)`, and the receiver the recognition looks at is
    // the property read UNDER the wrapper.
    //
    // THE DEFECT (issue #10518). Without the unwrap the wrapper was the node
    // the recognition saw, so it was not the syntactic console receiver, and
    // the `.` spelling's own console lowering
    // (`Emitter::tryLowerConsoleCall`) DECLINED the call: the write was
    // silently DROPPED, where the `.` spelling writes it. MEASURED on the
    // base (r30-c1 @ 7015bada8): `Console.Out!.WriteLine("D")` compiled, ran,
    // exited 0 and printed only `after` — the `D` line was NEVER written.
    //
    // THE WRAPPER IS UNWRAPPED HERE, so the ONE lowering serves the `.` and
    // the `!` spellings alike — and the `?.` spelling is served by the SAME
    // lowering too (fix #9255), so the three spellings of ONE member cannot
    // drift about which stream they write to.
    //
    // §7.8's runtime assertion is VACUOUS here: the operand is stdlib §2.1's
    // `public static readonly property Out: TextWriter` — a NON-NULLABLE
    // static readonly property — so it is never null and the assertion can
    // never raise its `NullReferenceException`.
    while (const auto* pb =
               dynamic_cast<const ast::PostfixBangExpr*>(target))
        target = pb->operand.get();
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(target);
    if (!ma || !ma->target) return 0;
    if (ma->member != "Out" && ma->member != "Error") return 0;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id || id->name != "Console") return 0;
    // fix #8126 (§2.7 rule 1, v0.355): a VALUE named `Console` is member
    // access, not the built-in class.
    if (!sema::receiverMayReachBuiltinStaticArm(ctx.exprSymbol(*id))) return 0;
    return ma->member == "Error" ? 2 : 1;
}

// fix #10608 (§8.1 / §8.6, stdlib §2.1 / §7.4, v0.361): the built-in
// console-stream PROPERTY READS, as (descriptor, is-reader) pairs.
//
//   `Console.Out`   → (1, false)   — the standard output, a `TextWriter`
//   `Console.Error` → (2, false)   — the standard error,   a `TextWriter`
//   `Console.In`    → (0, true)    — the standard input,   a `TextReader`
//
// WHY A SECOND CLASSIFIER, beside `syntacticConsoleWriterFd` above. That one
// answers only "which WRITER stream does this receiver denote", and its `0`
// means "NOT a writer" — the SAME value as `Console.In`'s descriptor (0 =
// standard input). The console stream's `Object` view has to tell the two
// apart: the runtime's object is the READER's singleton for `Console.In` and
// a WRITER's for the other two, so the `kind` argument of
// `bz_console_stream_object` differs. One classifier, so the two answers
// about the same read cannot drift.
//
// THE RECEIVER. stdlib §2.1 (v0.361) declares the three standard-stream
// properties on the built-in `Console`:
//
//   public static readonly property In: TextReader;
//   public static readonly property Out: TextWriter;
//   public static readonly property Error: TextWriter;
//
// The read is left UNTYPED by sema outside a call-argument position (§2.1's
// rule — `consoleStreamArgumentType`), so the receiver is recognised
// SYNTACTICALLY, exactly as `syntacticConsoleWriterFd` recognises
// `Console.Out`.
//
// ⇒ A VALUE named `Console` is member access, not the built-in class (fix
// #8126, §2.7 rule 1, v0.355): the receiver test asks sema whether the
// identifier may reach the built-in static arm.
//
// ⇒ A USER class named `Console` has its OWN member surface and its own
// dispatch: `receiverMayReachBuiltinStaticArm` is false for it, so the
// classifier declines it.
struct ConsoleStreamRef {
    // The standard-stream descriptor: 0 = standard input, 1 = standard
    // output, 2 = standard error; -1 when the expression is NOT one of the
    // three built-in console-stream property reads.
    int fd = -1;
    // True for `Console.In` — the one `TextReader` stdlib §2.1 declares.
    bool reader = false;
};

inline ConsoleStreamRef syntacticConsoleStreamRef(const sema::SemaContext& ctx,
                                                   const ast::Expr* e) {
    ConsoleStreamRef r;
    if (!e) return r;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e);
    if (!ma || !ma->target) return r;
    if (ma->member != "Out" && ma->member != "Error" && ma->member != "In")
        return r;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id || id->name != "Console") return r;
    // fix #8126 (§2.7 rule 1, v0.355): a VALUE named `Console` is member
    // access, not the built-in class.
    if (!sema::receiverMayReachBuiltinStaticArm(ctx.exprSymbol(*id))) return r;
    if (ma->member == "In") {
        r.fd = 0;
        r.reader = true;
        return r;
    }
    r.fd = (ma->member == "Out") ? 1 : 2;
    return r;
}

}  // namespace bezel::codegen
