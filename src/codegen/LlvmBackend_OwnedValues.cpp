// Emitter: which expressions hand over an owned value, and storing owned values.
// Belongs here: the isPlusOne... and ...ReturnCall producer predicates, stores into
// owning fields and locals, and the pins that keep a value alive across a statement.

#include "codegen/TypeInstantiator.hpp"
#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/OwningReturnFaces.hpp"
#include "codegen/BuiltinExceptionReceiver.hpp"  // fix #8415: the READ-site built-in exception receiver recognizer
#include "codegen/ManagedValueDefect.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/ExprQueries.hpp"
#include "codegen/TypeIdentity.hpp"
#include "codegen/WitnessResolver.hpp"
#include "codegen/LlvmBackend_Console.hpp"  // fix #9213: the ONE built-in `Console.ReadLine()` classifier (lowering + consumer-side classification)
#include "codegen/LlvmBackend_Serialization.hpp"  // fix #10193: the ONE built-in deserializer string-read classifier (lowering + consumer-side classification)
#include "codegen/LlvmBackend_TextReader.hpp"  // fix #9199: the ONE built-in `TextReader.ReadToEnd()` classifier (lowering + consumer-side classification)
#include "codegen/LlvmBackend_NullCondMRef.hpp"  // fix #10431: the ONE `?.` §27.6 method-reference receiver gate (formation + producer admission)
#include "sema/GenericParams.hpp"  // fix #3143: the ONE both-sources generic-param walk (§14.1/§12.9/§2.5)
#include "sema/WithFamily.hpp"  // fix #11371 (round 3): isBuiltinRecordWithComponents — §8.5/§9.1 the built-in record family

#include "common/OwnershipFacts.hpp"  // #1414 stage 4: shared ownership-facts core

namespace bezel::codegen {

// fix #7747 (§7.5, stdlib §9.6, §28.9, v0.355): the §9.6 string INSTANCE
// methods that transform `self` into a FRESH heap `bz.string` at rc := 1 —
// the ONE list the producer recognizer reads.
//
// The list was written out inline for the `.` spelling alone (the #2199 arm
// below). fix #7747 admits the `?.` spelling of the same members (§7.5), and
// the `?.` lowering mints the SAME fresh rc := 1 string on its non-null path
// (it runs the `.` twin's own lowering). So the recognizer must answer the
// SAME question for both spellings — hence ONE list, read twice, instead of a
// second copy that could drift.
//
// The member set and the arities are the §9.6 declarations, transcribed: the
// §9.6 "Modification" group (Trim / TrimStart / TrimEnd / ToUpper / ToLower /
// Replace / PadLeft / PadRight / PadCenter / Insert / Remove) and the
// "Substring" group. The bool/int members (Contains, StartsWith, EndsWith,
// Equals, CompareTo, IndexOf, LastIndexOf, GetHashCode) do NOT mint a string
// and are not here; `Split` / `ToCharArray` mint an owned ARRAY, not a string;
// `AsSpan` mints a view.
//
// fix #7133 / §9.6 / §28.9 (v0.343): `PadCenter` is the THIRD member of the
// same Pad family and mints through the SAME helper (bz_str_pad, whose
// `align` byte selects the centered layout) — the runtime ends it in
// `bz_string_init_rc`, so it hands the consumer a fresh +1 producer exactly
// like its two siblings. Without this arm a consumer (a bound local, a
// WriteLine argument, a `+` operand, …) would classify the result as a
// BORROW, RETAIN it on top of the producer's +1, and the producer's
// reference would never be dropped — the same leak #7119 measured for
// Repeat/GetField.
static bool stringInstanceMethodMintsFreshString(std::string_view m,
                                                  std::size_t argc) {
    // §9.6 ToUpper/ToLower: no args. Inline malloc + initStringRc.
    if ((m == "ToUpper" || m == "ToLower") && argc == 0) return true;
    // §9.6 Trim: 0 args (ASCII whitespace) or 1 arg
    // (chars: IEnumerable<char> → bz_str_trim_chars).
    if (m == "Trim" && (argc == 0 || argc == 1)) return true;
    // §9.6 TrimStart/TrimEnd: no args.
    if ((m == "TrimStart" || m == "TrimEnd") && argc == 0) return true;
    // §9.6 Substring(start[, length]) → bz_str_substring.
    if (m == "Substring" && (argc == 1 || argc == 2)) return true;
    // §9.6 Replace(oldChar, newChar) and Replace(oldValue, newValue): both
    // 2-arg forms, both rc=1.
    if (m == "Replace" && argc == 2) return true;
    // §9.6 PadLeft/PadRight/PadCenter(totalWidth[, paddingChar]) → bz_str_pad.
    if ((m == "PadLeft" || m == "PadRight" || m == "PadCenter") &&
        (argc == 1 || argc == 2))
        return true;
    // §9.6 Insert(startIndex, value) → inline mint.
    if (m == "Insert" && argc == 2) return true;
    // §9.6 Remove(startIndex[, count]) → inline mint.
    if (m == "Remove" && (argc == 1 || argc == 2)) return true;
    return false;
}

// #422 / §4.6 / §28.9: is `init` a codegen-internal +1 string producer?
// A string `+` BinaryExpr or an InterpolatedStringExpr — both lower to a fresh
// malloc'd rc=1 header that codegen owns end-to-end. Binding such a result to a
// local consumes its single reference. A string-returning CALL is deliberately
// NOT included: the callee may return a borrow (a string field, a parameter)
// without handing off a +1, so caller-side release of a call result could free a
// value the callee still references (UAF). Restricting to `+`/interpolation
// keeps the producer/consumer balance entirely inside codegen.
bool Emitter::isPlusOneStringProducer(const ast::Expr* init) const {
    if (!init) return false;
    // fix #5321 / §23.3 / §28.9, widened by #6449: sentinel returned by
    // inlinedGetterBody for a MULTI-STATEMENT block-bodied `string` getter.
    // #5321 returned it only when ALL return statements were +1 string
    // producers; #6449 returns it for such a getter UNCONDITIONALLY, because
    // that getter now normalizes every exit to +1 (the mint in `lowerReturn`)
    // and "sometimes +1, sometimes a borrow" is not an answer this predicate
    // could have given either way. The sentinel is a non-null,
    // non-dereferenceable pointer (reinterpret_cast<const Expr*>(1)) that
    // signals "treat this as a producer" without needing to return a real
    // Expr*.
    static const ast::Expr* const kMultiStmtProducerSentinel =
        reinterpret_cast<const ast::Expr*>(1);
    if (init == kMultiStmtProducerSentinel) return true;
    // #9543 (§41.1, v0.375): the read of a slot of an inline array of
    // strings is "reference out" — it takes a reference for its reader
    // (`inlineArrayValueLeaving`), so no borrow of the slot's string
    // outlives a later store to the slot.
    if (readsStringSlot(init)) return true;
    // fix #9871 / #8734 (§7.8, §28.9, v0.360): postfix `!` yields its
    // operand's value itself once the null check passes (lowerExprInner's
    // CG23 arm; a null raises and carries no reference), so `Get(i)!` over
    // a +1 `string?` producer is the SAME +1 string. Without looking
    // through it every consumer took the `!` for a borrow: MEASURED on
    // r30-c1, `Get(i)!.Length`, `var t := h.MintQ()!`, an argument, an
    // interpolation hole, a comparison, a `for` source and a `return` of it
    // each leaked one string per evaluation. Only a `string` operand is a
    // candidate (a nullable value type yields its unwrapped payload), and a
    // named `s!` stays a borrow because `s` is not a producer.
    if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(init)) {
        if (!pb->operand) return false;
        const sema::TypeRef* ot = ctx_.exprType(*pb->operand);
        return ot && ot->kind == sema::TypeRef::Kind::Primitive &&
               ot->primitive == sema::PrimitiveType::String &&
               isPlusOneStringProducer(pb->operand.get());
    }
    if (dynamic_cast<const ast::InterpolatedStringExpr*>(init)) return true;
    // fix #7728 / §28.3 K8.1 (v0.350): `MkH().S` takes the string's +1 before
    // it disposes the temporary `MkH()` -- see the field-read arm of
    // lowerExprInner.
    if (isFreshTempStringFieldRead(init)) return true;
    // fix #1934 / §19.2 / §28.3 (producers arm-meet, v0.184) / §28.9: an
    // expression-position `case`/`when` whose result is a non-nullable owned
    // `string` is a single +1 producer. lowerCaseExpr normalizes every arm to
    // own exactly +1 (a producer arm transfers its reference; a borrow arm is
    // retained), so the case-expression result carries exactly one reference —
    // the consumer (return / assign / bind) must TRANSFER it, not mint a second
    // borrow-retain. Without recognizing it here, the consumer's borrow-retain
    // double-counted the arm's +1 and the arm's original reference leaked
    // (#1934). Recognized for the same non-nullable `string` result the per-arm
    // mint in lowerCaseExpr is keyed on, so the two decisions stay in lockstep.
    // fix #1934 / §19.2 / §28.3 (producers arm-meet, v0.184; v0.220) / §28.9: an
    // expression-position `case`/`when` result. A NON-NULLABLE owned `string`
    // result is always a +1 producer — lowerCaseExpr normalizes each arm to +1
    // (a producer arm transfers, a borrow arm is retained) and the non-nullable
    // consumer (return / bind) discharges it once.
    //
    // fix #1952 (rework) guarded the NULLABLE sibling: a `string?` result was
    // recognized only when every arm was ALREADY +1-or-null without a per-arm
    // retain, because the nullable return path was not refcounted (#2196).
    // fix #5290 (§18.5 / §28.3 / §28.9, v0.313): #2200 then made
    // lowerCaseExpr / lowerConditional normalize EVERY arm of a `string?`
    // result to +1 too (a borrow arm is retained, bz_string_retain is
    // null-safe), so the guard no longer matched what the lowering returns: a
    // `string?` arm-meet WITH a borrow arm carried +1 that every consumer
    // took for a borrow (a bind retained on top of it and leaked, #5302; a
    // `string?` interpolation hole leaked it, #5290). The result is a +1
    // producer for the nullable spelling exactly as for the non-nullable one.
    if (auto* ce = dynamic_cast<const ast::CaseExpr*>(init)) {
        // fix-forward #10459 (§14.1, §19.2, §28.3, v0.361): see the definition.
        if (typeParamStringArmMeet(*ce)) return true;
        const sema::TypeRef* rt = ctx_.exprType(*ce);
        return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
               rt->primitive == sema::PrimitiveType::String;
    }
    // fix #1948 / §20 / §28.3 (producers arm-meet, v0.184; v0.220) / §28.9: an
    // if-expression `(if c then v1 else v2)` whose result is an owned `string` —
    // §28.3's row makes it the arm-meet of the branches "identically to the `a ??
    // b` row" (v0.184). lowerConditional normalizes each branch to +1, for a
    // `string?` result as well (#2200; see the case/when arm above, #5290).
    if (auto* cond = dynamic_cast<const ast::ConditionalExpr*>(init)) {
        // fix-forward #10459 (§14.1, §20, §28.3, v0.361): see the definition.
        if (typeParamStringArmMeet(*cond)) return true;
        const sema::TypeRef* rt = ctx_.exprType(*cond);
        return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
               rt->primitive == sema::PrimitiveType::String;
    }
    if (auto* bin = dynamic_cast<const ast::BinaryExpr*>(init)) {
        // fix #8255 / #11318 (§25 / §25.1 / §37.8, v0.377): a user OPERATOR
        // is a `public static` method (§25), so its result is read by the SAME
        // rule that reads a method call's result — `isUserMethodStringReturnCall`
        // below, asked with the operator's MethodSymbol. The operator's body
        // mints the +1 exactly as a method's ReturnStmt does (the arrow body's
        // `currentReturnTypeNode_` is the operator's declared return type), so
        // the caller owns that one reference and must release it.
        //
        // Without this the operator's result was read as a BORROW: the consumer
        // retained on top of the callee's +1 and released only its own, and the
        // callee's reference was never released — one leaked string per
        // evaluation. MEASURED (base dfeb43c72, ASan/LSan): `var m := b - i;`
        // with `operator -(a: Bag, n: int): string` leaked
        // `7290 byte(s) in 400 allocation(s)` over 200 evaluations, while the
        // same body as a static method (`Bag.Sub(b, i)`) was clean.
        //
        // The arm is asked for EVERY operator token, not just `+`: the answer
        // is the callee's DECLARED result type, so a comparison operator
        // (whose result is `bool`) answers false by itself.
        if (sema::userOperatorSymbol(ctx_, init))
            return isUserMethodStringReturnCall(init);
        // fix #1948 / §7.7 / §28.3 (producers arm-meet, v0.184; v0.220) / §28.9:
        // a null-coalescing `a ?? b` whose result is a (NON-NULLABLE) owned
        // `string`. §28.3's `a ?? b` producers row is "the meet … owned ⊓ owned
        // = owned (exactly one of the two owned values is produced at runtime and
        // is discharged once)". lowerCoalesce normalizes each arm to +1 (a
        // producer arm transfers; the LHS / a borrow arm is retained), so the
        // consumer TRANSFERS the single reference. fix #5290 (§7.7 / §28.3 /
        // §28.9, v0.313): a `string?` result too. The #1952 rework confined
        // both halves to the non-nullable result because the nullable return
        // path was not refcounted (#2196, since fixed); the un-normalized
        // `string?` `??` then yielded a PATH-DEPENDENT reference (+1 when a
        // producer arm was taken, +0 for a borrow arm) that no consumer could
        // discharge: `{(Fresh(i) ?? p)}` leaked or over-released depending on
        // the arm. lowerCoalesce now normalizes the `string?` result as well.
        if (bin->op == "??") {
            auto* rt = ctx_.exprType(*init);
            return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
                   rt->primitive == sema::PrimitiveType::String;
        }
        if (bin->op != "+") return false;
        auto* rt = ctx_.exprType(*init);
        return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
               rt->primitive == sema::PrimitiveType::String;
    }
    // fix #8255 / #11318 (§25 / §37.8, v0.377): the UNARY twin of the
    // operator arm above — `-v` / `+v` / `~v` over a type that declares the
    // operator. §25.1's overloadable unary set is `+`, `-`, `~`, and the
    // operand is a user type, so the result is the operator's DECLARED result
    // and the SAME rule answers for it.
    if (auto* un = dynamic_cast<const ast::UnaryExpr*>(init)) {
        if (sema::userOperatorSymbol(ctx_, un))
            return isUserMethodStringReturnCall(init);
    }
    // §3.4 / §4.6 / issue #474: a string Range slice `s[a..b]` is a fresh +1
    // runtime-managed string (emitStringRangeSlice allocates with rc := 1), so a
    // `var sub := s[a..b]` local owns the producer reference and must release it
    // at scope end. Recognize it by the IndexExpr's target being a string and
    // the index being a RangeExpr (the same shape codegen lowers to a slice).
    //
    // fix #7119 / §4.6 / stdlib §9.6 (v0.343): the same slice has a SECOND
    // spelling — `s[r]` where `r` is a Range-typed VALUE (a variable, a call
    // result) rather than a RangeExpr literal. The indexer lowering
    // (LlvmBackend_Exprs.cpp) recognizes both spellings and funnels them
    // through emitStringSliceBytes, which mints the same rc := 1 production
    // (LlvmBackend_String.cpp), but the recognizer matched only the literal ⇒
    // the consumer treated the slice as a BORROW, retained on top of the
    // producer's +1, and the producer's reference was never dropped (MEASURED:
    // 36 B in 2 allocations for one slice). §4.6: "`s[r]` for a `Range<int>`
    // value `r` returns the substring spanning `r` ... The result is a fresh
    // `string`" — the property stdlib §9.6 declares as
    // `public pure readonly property [r: Range<int>]: string;`.
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(init)) {
        if (ix->target && !ix->indices.empty() && ix->indices[0].value) {
            // The index is a range in one of two spellings: a RangeExpr
            // literal (`s[0..2]`) or a Range-typed value (`s[r]`) — exactly
            // the two shapes the indexer lowering recognizes, and both mint
            // the same rc := 1 production.
            bool isRangeIndex =
                dynamic_cast<const ast::RangeExpr*>(ix->indices[0].value.get())
                    != nullptr;
            if (!isRangeIndex) {
                if (const sema::TypeRef* idxTy =
                        ctx_.exprType(*ix->indices[0].value))
                    isRangeIndex = isRangeType(idxTy);
            }
            if (isRangeIndex) {
                auto* tt = ctx_.exprType(*ix->target);
                return tt && tt->kind == sema::TypeRef::Kind::Primitive &&
                       tt->primitive == sema::PrimitiveType::String;
            }
            // fix #10459: a USER indexer whose body yields a +1
            // `string` at this instantiation (see the definition).
            if (userIndexerReadIsPlusOneString(*ix)) return true;
        }
    }
    // #429 (OPERATOR-OPERAND category) / §4.6 / §28.9: a CALL to the inline
    // CG27c ToString() path on a NUMERIC or CHAR primitive (emitPrimitiveToString
    // allocates a fresh heap string with rc := 1). Recognised by a CallExpr with
    // an empty argument list, member == "ToString", and a numeric/char/decimal
    // receiver type. Bool.ToString() is EXCLUDED (returns a "True"/"False"
    // sentinel with the immortal rc — not heap-allocated); String.ToString() is
    // EXCLUDED (identity, no allocation); Object.ToString() is EXCLUDED (goes
    // through lowerObjectToString which may or may not allocate — excluded for
    // safety). This recognition makes releaseConcatIntermediate release the
    // emitPrimitiveToString result when it feeds directly into a `+` operand,
    // comparison, or other consumer — fixing the `"ab" + i.ToString()` shape.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        // fix #6680 (§7.5, §4.6, §28.9, v0.339): the `?.` spelling of the same
        // numeric/char/decimal `ToString()` (`x?.ToString()`, x: int/double/...,
        // possibly nullable). lowerNullCondBuiltinCall / lowerNullCondValueSemCall
        // run the `.` form's emitPrimitiveToString on the non-null path, so the
        // result is the same fresh rc=1 string (a bare null on the null path,
        // which every release tolerates). Bool (sentinel), String (identity) and
        // Object (receiver-shape dependent) stay excluded, as for the `.` form.
        // fix #10033 (§14.1 / §28.9, v0.361): the `?.` spelling over a
        // receiver whose CONCRETE type this instantiation binds to a primitive
        // is the SAME shape as the concrete spelling — the `?.` lowering runs
        // the `.` twin's own dispatch, and that dispatch resolves the
        // receiver's STATIC type through the active monomorphization (§14.1),
        // so it mints the same fresh rc := 1 string.
        //
        // BEFORE, this arm read the receiver's SPELLED type: a receiver
        // spelled `T` is a bare type parameter (a Named type with no
        // declaration), so the arm did not recognize a producer while the
        // lowering minted one — and every consumer took the minted string for
        // a BORROW and stranded the producer's +1 (the leak #10033 measured:
        // 200 calls = 200 leaked strings, for `e?.ToString("D3")` and
        // `e?.ToString()` alike).
        //
        // The ARITY is decided INSIDE the one receiver-type test (the #7312
        // shape), and the ONE-ARGUMENT (format) spelling is admitted ONLY
        // where the lowering actually mints it: a CONCRETE receiver's
        // `x?.ToString(format)` DEGRADES (it renders nothing — #7332, still
        // open), so claiming it a producer would hand the consumer a +1 that
        // was never minted. A receiver whose CONCRETE type the active
        // substitution resolved (a receiver spelled with a bare type parameter)
        // takes the `.` twin's dispatch and mints the string, so it is a
        // producer for both spellings.
        if (call->args.size() <= 1 && call->callee) {
            if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(
                    call->callee.get())) {
                if (ncm->member == "ToString" && ncm->target &&
                    ncm->typeArgs.empty() && !expr_queries::calleeResolvedBySema(*call, ctx_)) {
                    const sema::TypeRef* spelled = ctx_.exprType(*ncm->target);
                    // fix #10033 (§14.1 / §28.9, v0.361): the receiver's
                    // CONCRETE type under the active monomorphization — the
                    // SAME resolution the lowering uses (the `#730`
                    // substitution in LlvmBackend_Exprs.cpp for the `.`
                    // spelling, the `?.` lowering's own receiver resolution
                    // in LlvmBackend_Calls2.cpp for `?.`), so the recognizer
                    // and the lowering cannot disagree about what the
                    // receiver IS. A CONCRETE receiver resolves to ITSELF, so
                    // the concrete-receiver arms are unchanged.
                    const sema::TypeRef* tt = resolveTypeParamRef(spelled);
                    // The resolution CHANGED the receiver's type exactly when
                    // the receiver was spelled with a bare type parameter and
                    // this instantiation binds it (§14.1).
                    const bool viaTypeParam = spelled && tt && spelled != tt;
                    if (tt && tt->kind == sema::TypeRef::Kind::Primitive) {
                        using P = sema::PrimitiveType;
                        switch (tt->primitive) {
                            case P::Int: case P::Long: case P::Short:
                            case P::Byte: case P::SByte: case P::UInt:
                            case P::ULong: case P::UShort:
                            case P::Float: case P::Double: case P::Decimal:
                            case P::Char:
                                // The NO-ARGUMENT spelling:
                                // emitPrimitiveToString → rc=1 heap string, for
                                // every receiver in the family (concrete or
                                // substituted).
                                if (call->args.empty())
                                    return true;
                                // The ONE-ARGUMENT (format) spelling: minted
                                // only for a receiver whose concrete type the
                                // substitution resolved (#7332 for the rest).
                                if (viaTypeParam)
                                    return true;
                                break;
                            default:
                                break;
                        }
                    }
                }
            }
        }
        // fix #7953 (§7.5, §28.9, stdlib §2.5 / §2.6, v0.350): the `?.`
        // spelling of the SAME value-builtin `ToString()` the `.` arms below
        // already recognize. `g?.ToString()` on a `Guid?` lowers through
        // `lowerNullCondValueSemCall` to the SAME `emitValueToString` the `.`
        // form uses, so the result is the SAME fresh rc := 1 heap string (a
        // bare null on the null path, which every release tolerates). The `.`
        // arms (#1982 Guid, #1988 DateTime/TimeSpan/DateOnly/TimeOnly, #1989
        // Guid.ToString(format), #1637 StringBuilder) read the `.` spelling
        // ONLY, so the `?.` spelling fell through to the BORROW reading: the
        // bind retained the string (rc 1 -> 2) and the scope-end release
        // dropped the borrow (rc 2 -> 1), never dropping the producer's
        // original +1 ⇒ the 32-byte header + the data buffer leaked per call.
        // MEASURED on this fix's parent (ASan/LSan): a 200-iteration
        // `var g: Guid? := Guid.Empty; var s: string? := g?.ToString();` loop
        // leaked 6400 B in 200 objects (+ 7400 B indirect), while the
        // byte-identical `.` spelling (`var s: string? := g.ToString();`) was
        // clean; the `?.` FORMAT spelling leaked the same way (1600 B in 50
        // objects for `g?.ToString("N")`).
        //
        // The gate is the SAME receiver-type test the `.` arms use (the
        // builtin head name), so the two decisions stay in lockstep: a
        // receiver this arm admits is exactly a receiver the `.` arm already
        // calls a +1 producer. The ARITY follows the `.` arms too: no argument
        // for every head in the family, one argument (the format specifier)
        // only for the heads that declare a `ToString(format)` overload
        // (Guid / DateTime / TimeSpan / DateOnly / TimeOnly — the last two
        // since fix #2240, stdlib §2.5 v0.357).
        if (call->callee) {
            if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(
                    call->callee.get())) {
                if (ncm->member == "ToString" && ncm->target &&
                    ncm->typeArgs.empty() && !expr_queries::calleeResolvedBySema(*call, ctx_)) {
                    // fix #10492 (§14.1 / §28.9, v0.361): the receiver's
                    // CONCRETE type under the active monomorphization, as the
                    // primitive arms above read it. A receiver spelled `T`
                    // (bound `IFormattable`) and instantiated at Guid /
                    // TimeSpan / DateTime lowers through the value-builtin
                    // dispatch and mints a fresh rc := 1 string; the SPELLED
                    // type is a bare type parameter whose builtin head name
                    // is not in the family, so the consumer took the minted
                    // string for a borrow and stranded the +1.
                    auto* tt = resolveTypeParamRef(ctx_.exprType(*ncm->target));
                    if (tt && tt->kind == sema::TypeRef::Kind::Named) {
                        std::string_view bn = builtinTypeName(tt);
                        if (call->args.empty() &&
                            (bn == "Guid" || bn == "DateTime" ||
                             bn == "TimeSpan" || bn == "DateOnly" ||
                             bn == "TimeOnly" || bn == "StringBuilder"))
                            return true;
                        if (call->args.size() == 1 &&
                            (bn == "Guid" || bn == "DateTime" ||
                             bn == "TimeSpan" || bn == "DateOnly" ||
                             bn == "TimeOnly"))
                            return true;
                    }
                }
            }
        }
        // fix #7312 (stdlib §9.1 / §2.18, v0.344): the ONE-ARGUMENT `ToString`
        // OVERLOADS — `ToString(format: string)` and `ToString(radix: int)` —
        // are recognized by the SAME receiver-type test as the no-argument
        // spelling, so the primitive ToString family has ONE recognition site
        // (the `check_nullable_string_producer_guard` ratchet counts them).
        // The gate is therefore `args.size() <= 1`, not `args.empty()`, and
        // each arity is decided INSIDE the one receiver-type test.
        if (call->args.size() <= 1 && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    // fix #10033 (§14.1 / §28.9, v0.361): the receiver's
                    // CONCRETE type under the active monomorphization. The
                    // `.` spelling's dispatch resolves the receiver's STATIC
                    // type through the active substitution (the `#730` block
                    // in LlvmBackend_Exprs.cpp), so a receiver spelled `T`
                    // mints the same fresh rc := 1 string a concrete `int`
                    // receiver mints. Reading the SPELLED type instead left
                    // the recognizer saying "not a producer" while the
                    // lowering minted one — the consumer then took it for a
                    // borrow and stranded the producer's +1 (the leak #10033
                    // measured on the `.` spelling too: 200 calls = 200
                    // leaked strings). A CONCRETE receiver resolves to itself,
                    // so that arm's behaviour is unchanged.
                    const sema::TypeRef* tt =
                        resolveTypeParamRef(ctx_.exprType(*ma->target));
                    if (tt && tt->kind == sema::TypeRef::Kind::Primitive) {
                        using P = sema::PrimitiveType;
                        switch (tt->primitive) {
                            case P::Int: case P::Long: case P::Short:
                            case P::Byte: case P::SByte: case P::UInt:
                            case P::ULong: case P::UShort:
                            case P::Float: case P::Double: case P::Decimal:
                            case P::Char:
                                // The NO-ARGUMENT spelling: emitPrimitiveToString
                                // → rc=1 heap string.
                                if (call->args.empty())
                                    return true;
                                // fix #7312 (stdlib §9.1 / §2.18, v0.344): the
                                // ONE-ARGUMENT overloads mint a fresh +1 string
                                // exactly as the no-argument one does. The
                                // member-call arm that lowers them
                                // (LlvmBackend_Exprs.cpp) builds the result the
                                // same way: an inline `malloc` +
                                // `initStringRc` (rc := 1) for the
                                // literal-format path, the runtime's
                                // `bz_double_to_string_r` /
                                // `bz_decimal_to_string_fmt` /
                                // `bz_char_to_string` (each a header at rc := 1)
                                // for the rest, and `emitPrimitiveToString`
                                // (rc := 1) for a specifier the arm does not
                                // render itself.
                                //
                                // WHY THIS WAS NEEDED. With the one-argument
                                // shape unclassified, every consumer of the
                                // result treated it as a BORROW: a local bind
                                // retained it ON TOP of the producer's own +1
                                // and released only its own retain at scope
                                // end, and the other consumers (a call
                                // argument, a field store, a `return`, a concat
                                // operand, an interpolation hole) released
                                // nothing at all. The producer's +1 was
                                // stranded and the string was never reclaimed.
                                // MEASURED (#7312): 39 bytes in 2 allocations per
                                // call, unbounded in a loop (200 iterations:
                                // 7800 bytes in 400 allocations — one
                                // allocation pair per call).
                                //
                                // THE CALLEE MUST NOT BE A SEMA-RESOLVED USER
                                // METHOD. A primitive receiver cannot carry a
                                // user member — but the gate keeps the
                                // classification to the BUILTIN overloads, the
                                // same `calleeResolvedBySema` test the `?.` arm
                                // above uses, and keeps this arm DISJOINT from
                                // `isUserMethodStringReturnCall` (which admits a
                                // user method's `string` return and would
                                // otherwise release the same reference a second
                                // time).
                                //
                                // THE RECEIVER'S NULLABILITY IS NOT CONSULTED,
                                // and must not be: §7.4 (v0.343) rejects every
                                // member access on an un-narrowed nullable
                                // receiver, so a nullable receiver that reaches
                                // codegen has been narrowed, and §7.11
                                // (v0.343) says a narrowed operand IS a
                                // non-nullable operand. This is #7139's
                                // invariant, and it is why the ratchet
                                // `check_nullable_string_producer_guard` counts
                                // the receiver-type tests here.
                                if (!expr_queries::calleeResolvedBySema(*call, ctx_))
                                    return true;
                                break;
                            case P::Object:
                                // fix #2846 (§8.5 "ToString" / §8.6 "Boxing" /
                                // §28.9, v0.240): `o.ToString()` on an
                                // OBJECT-typed receiver. Previously excluded
                                // here as "may or may not allocate", which left
                                // its result treated as a BORROW: the consumer
                                // retained on top of the value's own reference
                                // and the producer's +1 was never dropped —
                                // ONE leaked string PER CALL, unboundedly in a
                                // loop (LSan on the issue's repro: 913 bytes /
                                // 38 allocations for 20 iterations, from
                                // `bz$boxtostr$Pt`; the same for
                                // `bz$primtostr$int` and, contrary to the
                                // issue's "the class path is correct", for a
                                // class whose `override ToString()` MINTS —
                                // `bz$App.KMint$ToString`, 711 bytes / 40
                                // allocations. The class default does not leak
                                // only because §8.5 makes it "the type's
                                // qualified name", an immortal literal).
                                //
                                // The exclusion is no longer needed because the
                                // path IS now uniformly +1-or-sentinel.
                                // `lowerObjectToString` (LlvmBackend_String.cpp)
                                // is the sole lowering for this shape and has
                                // exactly three arms: a `null` receiver renders
                                // the literal "null" (an immortal sentinel —
                                // release is a no-op); a `string` receiver
                                // returns itself, now RETAINED (the companion
                                // half of this fix, which also closes a live
                                // heap-use-after-free on the consumers that
                                // already transferred); and a class/box
                                // receiver dispatches vtable[kToStringSlot],
                                // whose every filler hands back +1 or a
                                // sentinel — `classToStringThunk` calls the
                                // user override, whose §28.3 ReturnStmt
                                // lowering mints +1 for a `string` return
                                // (LlvmBackend_Stmts.cpp) and otherwise returns
                                // the class-name literal;
                                // (fix #2910: this cited §22.9, which is
                                // "Owned fields and exception safety" and says
                                // nothing about a `string` return handing the
                                // caller a reference. The rule invoked here is
                                // §28.3 "Local variables, ownership, and
                                // borrows" — the same authority the `??` /
                                // conditional producer arms just above already
                                // cite for this family.)
                                // `boxToStringThunk`/`primBoxToStringThunk`/
                                // `valueBuiltinBoxToStringThunk` likewise mint
                                // (`emitRecordToString`, `emitPrimitiveToString`)
                                // or return a literal.
                                //
                                // §28.9 leaves the mechanism open — "The
                                // implementation of runtime-managed types'
                                // lifecycle (reference counting, region
                                // allocation, or other) is not part of this
                                // specification" — but the value must be
                                // reclaimed, and §8.6 makes both the box and
                                // the string it produces runtime-managed.
                                //
                                // The receiver-shape gate is the one
                                // `lowerObjectToString`'s call site uses (see
                                // the Named-receiver block just below for the
                                // other three spellings of the same shape), and
                                // the `!ms` condition mirrors it verbatim:
                                // LlvmBackend_Calls2.cpp only takes the
                                // `lowerObjectToString` branch under
                                // `if (!ms)`. With a resolved MethodSymbol the
                                // call is an ordinary method call and
                                // `isUserMethodStringReturnCall` (below) is the
                                // arm that decides.
                                if (call->args.empty() &&
                                    !dynamic_cast<sema::MethodSymbol*>(
                                        ctx_.exprSymbol(*call->callee)))
                                    return true;
                                break;
                            case P::String:
                                // fix-forward #10459 (§28.9, §14.1,
                                // stdlib §9.6, v0.361): `string.ToString()` is
                                // the IDENTITY — the lowering hands back the
                                // receiver's own pointer and mints nothing
                                // (`emitPrimitiveToString`'s `P::String` arm).
                                // So the call's ownership is its RECEIVER's: a
                                // borrow over a borrow, and the receiver's +1
                                // over a +1 producer. Answering "borrow" for
                                // both stranded a producer receiver's
                                // reference — nobody else can name it —
                                // MEASURED on r30-c1: `(s + "x").ToString()`
                                // leaks 7490 B in 400 allocations over 200
                                // calls; and since the #10459 read face makes
                                // `b.Get()` over a `B<string>` a +1,
                                // `b.Get().ToString()` joined it (clean on
                                // r30-c1, 7290 B / 400 allocations on
                                // 196c5853d).
                                if (call->args.empty() &&
                                    !expr_queries::calleeResolvedBySema(*call, ctx_))
                                    return isPlusOneStringProducer(
                                        ma->target.get());
                                break;
                            default:
                                break;  // Bool → sentinel
                        }
                    }
                    // fix #7312 (stdlib §9.1 / §2.18, v0.344): the Named and
                    // builtin-exception spellings below are the NO-ARGUMENT
                    // `ToString()` shape's. stdlib §9.1 declares a
                    // one-argument `ToString` only on the numeric and char
                    // primitives, so a one-argument call on a class, an
                    // interface or a builtin exception is not that overload.
                    // fix #2846 (§8.5 / §8.6 / §28.9, v0.240) — the NAMED
                    // spellings of the same `lowerObjectToString` shape the
                    // `P::Object` case above covers. `Object` is not always the
                    // `P::Object` primitive: in a module that IMPORTS another,
                    // `var o: Object := …` resolves to a Named TypeRef carrying
                    // the loaded `Object` TypeSymbol, which is why the
                    // primitive-only gate left the CROSS-MODULE boxed-record
                    // shape leaking (MEASURED: `bezelc -c lib.bzl` then
                    // `--import lib.o app.bzl`, 962 bytes / 40 allocations from
                    // `bz$boxtostr$Pt` over 20 iterations, while the identical
                    // single-module program was clean). The remaining two
                    // spellings — an INTERFACE-typed receiver, and a
                    // class-typed receiver whose `ToString` resolves to no
                    // MethodSymbol (i.e. the class has no override, so §8.5's
                    // "the type's qualified name" literal is the answer) —
                    // reach the same lowering through the same `if (!ms)` gate
                    // and are included for the same reason.
                    //
                    // This mirrors LlvmBackend_Calls2.cpp's own gate
                    // (`isIfaceRecv || isNamedClassRecv`) rather than
                    // re-deriving it.
                    if (call->args.empty() &&
                        tt && tt->kind == sema::TypeRef::Kind::Named &&
                        tt->declaration &&
                        (tt->declaration->kind == ast::TypeDeclKind::Interface ||
                         tt->declaration->kind == ast::TypeDeclKind::Class) &&
                        !dynamic_cast<sema::MethodSymbol*>(
                            ctx_.exprSymbol(*call->callee)))
                        return true;
                    // fix #2867 (§8.5 / §8.6 / §28.9 / §31.4, v0.240): the
                    // FOURTH spelling of the same shape — a BUILTIN-EXCEPTION
                    // receiver (`isBuiltinExRecv` at the call site, the same
                    // `isBuiltinExceptionTypeRef` name-check, under the same
                    // `if (!ms)`). #2846 left this arm out because it had not
                    // audited what fills such a vtable's slot 3; that audit is
                    // this fix, and the answer is +1-or-sentinel like every
                    // other arm:
                    //   • a genuine built-in instance carries `bvt$<name>`,
                    //     whose slot 3 is `bz$extostr$<name>` — a thunk that
                    //     returns `lowerStringLiteral("\"<name>\"")`, i.e.
                    //     §8.5's "for classes: the type's qualified name" as an
                    //     immortal constant global (setupBuiltinExceptions,
                    //     this file). Retain/release on it are no-ops;
                    //   • a USER class deriving from a built-in exception
                    //     (§31.1 admits any class; `class MyEx: Exception`)
                    //     carries its OWN class vtable, so slot 3 is
                    //     `classToStringThunk(ts)` — exactly the filler the
                    //     `isNamedClassRecv` arm just above already relies on:
                    //     the user `override ToString()`, whose ReturnStmt
                    //     lowering (LlvmBackend_Stmts.cpp) mints +1 for a
                    //     `string` return per §28.3's classification of an
                    //     announced return as a transfer to the caller, else
                    //     the class-name literal. That is the shape that LEAKED
                    //     (MEASURED, 20 iterations: 711 bytes / 40 allocations
                    //     from `bz$App.MyEx$ToString` via `bz$tostr$MyEx`);
                    //   • the `null` and `string` arms of `lowerObjectToString`
                    //     are unreachable for this receiver at runtime (an
                    //     exception object's word 0 is one of the vtables
                    //     `bz_obj_is_string` scans, so it answers "not a
                    //     string") and are +1-or-sentinel regardless.
                    if (call->args.empty() &&
                        isBuiltinExceptionReceiver(tt, builtinVtable_) &&
                        !dynamic_cast<sema::MethodSymbol*>(
                            ctx_.exprSymbol(*call->callee)))
                        return true;
                    // fix #9775 (§8.1 / §8.5 / §28.9, v0.360): the FIFTH spelling
                    // of the same shape: the builtin serialization interface
                    // heads `ISerializer` / `IDeserializer` (stdlib §2.14),
                    // which carry no declaration. `x.ToString()` on one lowers
                    // (tryLowerSerializationCall) to `lowerObjectToString`
                    // over the handle's vtable, whose slot 3 mints a fresh +1
                    // string (`bz_binser_obj_tostring` / `bz_binder_obj_tostring`)
                    // or a user class's `classToStringThunk`: +1-or-sentinel,
                    // as at every arm above.
                    if (call->args.empty() && tt &&
                        tt->kind == sema::TypeRef::Kind::Named &&
                        !tt->declaration &&
                        (tt->headName() == "ISerializer" ||
                         tt->headName() == "IDeserializer") &&
                        !dynamic_cast<sema::MethodSymbol*>(
                            ctx_.exprSymbol(*call->callee)))
                        return true;
                }
            }
        }
    }
    // #2475 / §4.6 / §14.1 / §28.9: `val.ToString()` where `val`'s SEMA type is
    // a bare, unconstrained generic type parameter `T` (Named, no declaration —
    // the numeric-ToString block above never matches it, since `tt->kind` is
    // `Named`, not `Primitive`, regardless of what T is concretely bound to).
    // At codegen, the active monomorphization (`subst_.semaTypes()`) resolves
    // T to a concrete type whose ToString call (LlvmBackend_Calls2.cpp: #903's
    // `emitPrimitiveToString` redirect for a value-primitive T, or #2469's
    // `emitRecordToString` redirect for a Record T) mints a fresh rc=1 heap
    // string — the SAME shape as the numeric-ToString block above, just
    // reached through one extra layer of indirection this recognizer could not
    // see through. Without this, `return val.ToString();` (or `var s :=
    // val.ToString();`) treated the result as a BORROW and retained it, never
    // dropping the producer's original +1 — a bounded per-call leak (LSan-
    // confirmed: 34 bytes for T=int, 47 bytes for T=a positional record,
    // isolated by elimination to exactly this shape — a string LITERAL return,
    // a `+`-concatenation return, and ToString on a concrete-typed LOCAL
    // inside the same generic body all correctly avoided the extra retain
    // already, via the recognizers above/below; only the bare-T RECEIVER
    // shape was unrecognized).
    //
    // Scoped to exactly the concrete-type kinds #903/#2469/#2479 mint a fresh
    // rc=1 string for: a value primitive (mirrors the switch above verbatim),
    // a Record (positional or body-form — `emitRecordToString` is the same
    // function for both, and mints exactly one final rc=1 accumulator
    // regardless of field-declaration style, confirmed by tracing its field
    // loop, LlvmBackend_String.cpp), and (#2479) an auto-hashable
    // Choice (`emitChoiceToString`, LlvmBackend_String.cpp — the SAME
    // per-case-mints-a-fresh-accumulator shape, and the SAME "a sentinel-
    // literal payload-free case is still safe to recognize as a producer"
    // reasoning as the concrete-receiver Choice recognizer just above).
    // Enum is DELIBERATELY excluded: its ToString is a compile-time string
    // LITERAL (the type's qualified name, §8.5) — an immortal sentinel, not
    // a heap allocation — confirmed empirically to NOT leak either way
    // (retaining a sentinel and releasing it once is a no-op, so recognizing
    // it here would change nothing; omitted rather than adding an untested
    // branch). Class/Interface were excluded too, on the premise that the
    // substitution "dispatches through `lowerObjectToString`, which may or may
    // not allocate" — fix #2867 (v0.240) lifts that exclusion, because the
    // premise stopped being true when #2846 made every arm of that lowering
    // +1-or-sentinel; see the Class/Interface branch below. A non-auto-equality-
    // bearing Choice substitution is excluded: it is rejected at compile
    // time by lowerValueSemMethodOn's own diagnostic (#2479's undecided
    // classification) before this could ever matter.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee && !subst_.semaTypes().empty()) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    auto* tt = ctx_.exprType(*ma->target);
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        !tt->declaration && tt->astNode && tt->astNode->name &&
                        tt->astNode->name->parts.size() == 1) {
                        auto sit = substSemaFind(tt);
                        if (sit != subst_.semaTypes().end() && sit->second) {
                            const sema::TypeRef* concrete = sit->second;
                            using K = sema::TypeRef::Kind;
                            using P = sema::PrimitiveType;
                            if (concrete->kind == K::Primitive) {
                                switch (concrete->primitive) {
                                    case P::Int: case P::Long: case P::Short:
                                    case P::Byte: case P::SByte: case P::UInt:
                                    case P::ULong: case P::UShort:
                                    case P::Float: case P::Double:
                                    case P::Decimal: case P::Char:
                                        return true;
                                    default:
                                        break;
                                }
                            } else if (concrete->kind == K::Named &&
                                       concrete->declaration &&
                                       concrete->declaration->kind ==
                                           ast::TypeDeclKind::Record) {
                                return true;
                            } else if (sema::isBuiltinRecordWithComponents(
                                           concrete)) {
                                // fix #11371 (round 3) (§8.5 / §9.1 / §14.1 /
                                // §14.2 / §31.4 / stdlib §4.8 / stdlib §2.15,
                                // v0.376): the BUILT-IN RECORD family joins
                                // the Record disjunct above — the records the
                                // spec / stdlib declare as `public record` and
                                // this compiler models WITHOUT a user
                                // `ast::TypeDecl`, so the
                                // `concrete->declaration->kind == Record` test
                                // above never saw them.
                                //
                                // THE LOCKSTEP (the same contract the concrete
                                // arm spells out): the lowering side answers
                                // the same question with the SAME predicate —
                                // `sema::isBuiltinRecordWithComponents` — and
                                // lowers the built-in record's §8.5 rendering
                                // (`emitBuiltinRecordToString` →
                                // `emitComponentListToString` →
                                // `emitStringConcat`), whose FINAL
                                // concatenation mints a fresh heap `bz.string`
                                // at rc := 1. So the result IS the producer's
                                // +1 and the consumer owes it exactly one
                                // release.
                                //
                                // MEASURED (this lane's own ASan leg): without
                                // this arm, an arrow-bodied generic method
                                // `static method Show<T>(v: T): string =>
                                // v.ToString();` called with a built-in record
                                // leaked the render — the arrow body's string
                                // mint (`emitFunctionBody`'s `=> expr` face)
                                // classifies its operand with
                                // `isPlusOneStringProducer` and RETAINED it
                                // (the borrow case), so the producer's +1 was
                                // never dropped: "SUMMARY: AddressSanitizer:
                                // 178 byte(s) leaked in 4 allocation(s)" for
                                // the two calls of the probe. The USER twin
                                // (`record EInfo(TypeName: string, …)`) was
                                // clean on the same program — the two
                                // spellings of §8.5's ONE rule must not differ.
                                return true;
                            } else if (concrete->kind == K::Named &&
                                       concrete->declaration &&
                                       concrete->declaration->kind ==
                                           ast::TypeDeclKind::Choice &&
                                       sema::isAutoEqualityBearingChoice(
                                           concrete->declaration, ctx_,
                                           concrete)) {
                                return true;
                            } else if (concrete->kind == K::Named &&
                                       concrete->declaration &&
                                       (concrete->declaration->kind ==
                                            ast::TypeDeclKind::Class ||
                                        concrete->declaration->kind ==
                                            ast::TypeDeclKind::Interface)) {
                                // fix #2867 (§14.1 / §8.5 / §8.6 / §28.9,
                                // v0.240): a bare-`T` receiver whose active
                                // monomorphization binds T to a CLASS or an
                                // INTERFACE. #2475 excluded these because
                                // `lowerObjectToString` — the lowering
                                // LlvmBackend_Calls2.cpp's `subst_.semaTypes()`
                                // branch redirects them to — "may or may not
                                // allocate". #2846 removed that premise: every
                                // arm of that function now hands back +1 or an
                                // immortal sentinel (null → the "null" literal;
                                // a string receiver → itself, RETAINED; a
                                // class/box receiver → vtable[3], i.e.
                                // `classToStringThunk`'s user override, which
                                // the ReturnStmt lowering
                                // (LlvmBackend_Stmts.cpp) mints +1 for per
                                // §28.3's classification of an announced
                                // return as a transfer to the caller, or
                                // one of the box thunks, which mint via
                                // `emitRecordToString`/`emitPrimitiveToString`,
                                // or a type-name literal). So the result is
                                // uniformly discharge-once, exactly like the
                                // primitive/record/choice substitutions above.
                                // MEASURED before the change (T bound to a
                                // class with a minting `override ToString()`,
                                // 20 iterations): 711 bytes / 40 allocations
                                // from `bz$App.K$ToString` via `bz$tostr$K`.
                                //
                                // The `!ms` condition mirrors the call site
                                // VERBATIM: LlvmBackend_Calls2.cpp reaches the
                                // `subst_.semaTypes()` redirect only inside
                                // `if (!ms)`. It is spelled on this branch only
                                // — the sibling branches above predate #2867
                                // and widening THEIR gate is not this fix's
                                // business — and it matters here because a
                                // `where T: IFoo` constraint can give the
                                // receiver a member surface on which sema DOES
                                // resolve a MethodSymbol, in which case the
                                // ordinary method-call path runs and
                                // `isUserMethodStringReturnCall` below is the
                                // arm that decides.
                                if (!dynamic_cast<sema::MethodSymbol*>(
                                        ctx_.exprSymbol(*call->callee)))
                                    return true;
                            }
                        }
                    }
                }
            }
        }
    }
    // fix #6933 (§14.1 / §14.2 / §8.5 / §28.9, v0.357): the ERASED TEMPLATE's
    // bare-`T` `ToString()`. The #2475 arm above resolves the bare type
    // parameter through the ACTIVE MONOMORPHIZATION (`subst_.semaTypes()`),
    // and the erased template — the body every generic declaration is ALSO
    // emitted once with, its type parameters erased to the `int` (i32)
    // placeholder — has none. So the template's own `x.ToString()` was
    // classified as a BORROW by every consumer: a `.Length` read did not
    // release it (the receiver-release arm in LlvmBackend_Exprs.cpp asks this
    // predicate first), and a `return` of it retained it on top of the
    // producer's own +1. MEASURED with the template LIVE (an importing module
    // binds `Gen<int>` to it — `int` being the only binding the #1943 /
    // #6779 / #6818 gates let cross the module boundary): 1 390 bytes in 80
    // allocations over 40 iterations (LSan).
    //
    // The template's `x.ToString()` mints a fresh rc=1 heap string — the
    // `emitPrimitiveToString(recv, P::Int)` dispatch #6933 added beside
    // #6907's GetHashCode arm (LlvmBackend_Calls2.cpp) — so it IS a +1
    // producer, and the consumer must TRANSFER that +1 (release it, or take it
    // into the slot) rather than retain a borrow of it. Without this the
    // producer's original +1 is never dropped: the same defect #2475 measured
    // for the MONOMORPHIZED copy of the same call, one layer out.
    //
    // The gate is the SAME shape that dispatch gates on: a bare, single-part
    // named, declaration-less Named receiver whose name is one of the
    // declaration's own type parameters, read inside the erased template body
    // (no active substitution). A receiver of any other type is left to the
    // arms above — a concrete primitive, a record, an enum, a class — each of
    // which already has its own recognizer.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee && subst_.semaTypes().empty() &&
            emittingGenericTemplateBody_) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    auto* tt = ctx_.exprType(*ma->target);
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        !tt->declaration && tt->astNode && tt->astNode->name &&
                        tt->astNode->name->parts.size() == 1 &&
                        templateGenericParamNames_.count(
                            tt->astNode->name->parts.back()))
                        return true;  // the erased template's int-placeholder
                                     // ToString → emitPrimitiveToString → rc=1
                }
            }
        }
    }
    // #1982 / stdlib §2.6 / §4.6 / §28.9: the no-arg `guid.ToString()` is a BUILTIN
    // lowered in lowerCall's Guid block (LlvmBackend_Calls.cpp) to bz_guid_to_string,
    // which mints a fresh heap `bz.string` at rc := 1 (BZ_GUID_STRING_RC_INIT) —
    // exactly the +1 single-reference shape of `+`/interpolation/primitive-ToString/
    // StringBuilder.ToString. Guid is a Named value type, NOT a Primitive, so the
    // numeric-ToString block above returns false for it; without this recognition the
    // result was treated as a borrow, so `var s := g.ToString()` retained it (rc
    // 1->2) at bind and released it (rc 2->1) at scope end, never dropping the
    // producer's original +1 — leaking the 32-byte header + the data buffer (#1982).
    // Recognize the no-arg form structurally (CallExpr, empty args, member "ToString",
    // Guid-typed receiver — the SAME shape lowerCall's Guid dispatch keys on, so the
    // two decisions stay in lockstep) so the bind TRANSFERS the +1 into the slot and
    // the scope-end release (when the escape walk proves the local non-escaping) drops
    // it exactly once. No double-free: no extra retain is emitted and an escaping local
    // is excluded from the scope-end release (its +1 then leaks — the safe direction).
    // Only the no-arg overload is recognized: the ToString(format) method-call overload
    // is a distinct (non-leak) defect and is NOT treated as a producer here.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    // fix #10492 (§14.1 / §28.9, v0.361): the CONCRETE
                    // receiver type under the active monomorphization (a
                    // concrete receiver resolves to itself).
                    auto* tt = resolveTypeParamRef(ctx_.exprType(*ma->target));
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        builtinTypeName(tt) == "Guid")
                        return true;  // bz_guid_to_string → rc=1 heap string
                }
            }
        }
    }
    // #1988 / stdlib §2.5–§2.6 / §4.6 / §28.9: the rest of the Named value-builtin
    // ToString() family — DateTime/TimeSpan/DateOnly/TimeOnly — is the SAME
    // +1-producer gap as #1982's Guid, family-wide. Each lowers (in lowerCall's
    // per-type dispatch, LlvmBackend_Calls.cpp) to a runtime that mints a fresh
    // heap `bz.string` at rc := 1:
    //   DateTime.ToString()       / .ToString(format) → bz_datetime_to_string_fmt
    //   TimeSpan.ToString() / .ToString(format)    → bz_timespan_to_string_c / _fmt
    //   DateOnly.ToString()                           → bz_datetime_to_string_fmt
    //   TimeOnly.ToString()                           → bz_timeonly_to_string
    // all rc = 1. These are Named value types, NOT Primitives, so the numeric-
    // ToString block above returns false for them; without this recognition the
    // result was treated as a borrow, so `var s := d.ToString()` retained it (rc
    // 1->2) at bind and released it (rc 2->1) at scope end, never dropping the
    // producer's original +1 — leaking the 32-byte header + the data buffer (#1988;
    // DateTime confirmed 112 bytes). Recognize the no-arg form for all four (and
    // DateTime's ToString(format) overload, which routes through the SAME rc=1
    // runtime) structurally — the SAME shape lowerCall's dispatch keys on (member
    // "ToString", receiver builtinTypeName in the family, matching arg count) — so
    // the two decisions stay in lockstep: the bind TRANSFERS the +1 into the slot
    // and the scope-end release (when the escape walk proves the local
    // non-escaping) drops it exactly once. No double-free: each runtime mints
    // exactly rc = 1, no extra retain is emitted, and an escaping local is excluded
    // from the scope-end release (its +1 then leaks — the safe direction). Only the
    // no-arg overload (all four) and the format overloads are recognized:
    // those are the ONLY ToString forms lowerCall lowers to a +1 producer for
    // these types (TimeSpan: bz_timespan_to_string_fmt, #6720; DateTime /
    // DateOnly: bz_datetime_to_string_fmt; TimeOnly: bz_timeonly_to_string /
    // bz_timeonly_to_string_fmt — the format overloads since fix #2240,
    // stdlib §2.5 v0.357).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    // fix #10492 (§14.1 / §28.9, v0.361): the CONCRETE
                    // receiver type under the active monomorphization (a
                    // concrete receiver resolves to itself).
                    auto* tt = resolveTypeParamRef(ctx_.exprType(*ma->target));
                    if (tt && tt->kind == sema::TypeRef::Kind::Named) {
                        std::string_view bn = builtinTypeName(tt);
                        // No-arg ToString() on any of the four → rc=1 producer.
                        if (call->args.empty() &&
                            (bn == "DateTime" || bn == "TimeSpan" ||
                             bn == "DateOnly" || bn == "TimeOnly"))
                            return true;
                        // DateTime.ToString(format): the SAME rc=1
                        // bz_datetime_to_string_fmt runtime; TimeSpan/
                        // DateOnly/TimeOnly now have their format overload too
                        // (fix #2240, stdlib §2.5 v0.357: DateOnly's format
                        // overload lowers to bz_datetime_to_string_fmt,
                        // TimeOnly's to bz_timeonly_to_string_fmt — both mint a
                        // fresh rc=1 heap string exactly like their no-arg
                        // forms). Without this the 1-argument spelling was
                        // read as a BORROW: the bind retained the string
                        // (rc 1 -> 2), the scope-end release dropped the borrow
                        // (rc 2 -> 1), and the producer's original +1 leaked.
                        if (call->args.size() == 1 &&
                            (bn == "DateTime" || bn == "TimeSpan" ||
                             bn == "DateOnly" || bn == "TimeOnly"))
                            return true;  // TimeSpan: #6720 bz_timespan_to_string_fmt
                        // #1989 / stdlib §2.6/§2.18: Guid.ToString(format) — the
                        // format overload lowers (LlvmBackend_Calls.cpp Guid block)
                        // to bz_guid_to_string_fmt, which mints the SAME fresh rc=1
                        // heap `bz.string` as the no-arg form (bz_guid_to_string) for
                        // a valid "D"/"N" specifier. It is thus a +1 producer exactly
                        // like #1982's no-arg Guid.ToString() (recognized above) —
                        // without recognizing it, `var s := g.ToString("N")` would
                        // leak (borrow-retained at bind, released at scope end, never
                        // dropping the producer's +1). (`Equals`/`CompareTo` also take
                        // one arg but are excluded by the `ToString` member check.)
                        if (call->args.size() == 1 && bn == "Guid")
                            return true;
                    }
                }
            }
        }
    }
    // §3.1 / §28.3 / §28.9 (#1637): StringBuilder.ToString() is a BUILTIN lowered
    // in tryLowerCollectionInstanceCall (no resolved MethodSymbol, so
    // isUserMethodStringReturnCall below never sees it). Its lowering concatenates
    // the parts into a freshly malloc'd buffer (bz_strbuilder_to_string) wrapped in
    // a heap `bz.string` whose rc := 1 (initStringRc) — exactly the +1 single-
    // reference shape of `+`/interpolation/range-slice/primitive-ToString/
    // string.Join. Before this recognition the result was treated as a borrow and
    // never released: `sb.ToString().Length` (and comparison/concat) read the
    // string without dropping its single reference, leaking the 32-byte header +
    // data buffer. Recognize it structurally — a CallExpr with an empty arg list,
    // member == "ToString", and a StringBuilder-typed receiver (headName()
    // "StringBuilder", alias-transparent per #1462) — so the borrowing read
    // releases it after the read, and `var s := sb.ToString()` transfers the +1
    // into the local (released at scope end when non-escaping). No double-free: the
    // release site drops the SINGLE minted reference exactly once; an escaping
    // local is excluded from the scope-end release by the escape walk (its +1 then
    // leaks — the safe direction). This is a distinct check from the primitive-
    // ToString block above, which requires a Primitive receiver and returns false
    // for a Named StringBuilder.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    auto* tt = ctx_.exprType(*ma->target);
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        tt->headName() == "StringBuilder")
                        return true;  // bz_strbuilder_to_string → rc=1 heap string
                }
            }
        }
    }
    // fix #2435 / stdlib §2.15 "Concrete serialization formats" / §4.6 / §28.9
    // "Runtime-managed types" (v0.235): `JsonSerializer.ToString()` is a
    // BUILTIN lowered in tryLowerSerializationCall (LlvmBackend_Serialization.cpp,
    // the `rcn == "JsonSerializer"` branch) to bz_jser_to_string, which decodes
    // the accumulated JSON bytes into a freshly-allocated heap `bz.string` whose
    // rc := 1 (bz_string_init_rc) — exactly the +1 single-reference shape of
    // `+`/interpolation/primitive-ToString/StringBuilder.ToString above. Before
    // this recognition the result was treated as a BORROW: `var json :=
    // s.ToString()` retained it at bind (rc 1→2) and released at scope end
    // (rc 2→1), never dropping the producer's original +1 — leaking the 32-byte
    // header plus its data buffer (#2435: LSan-confirmed 87 bytes / 2
    // allocations, both rooted at bz_jser_to_string; the sibling `ToBytes()` +
    // `using var`-disposed `OwningBuffer<byte>` path is unaffected and stayed
    // LSan-clean, isolating the gap to this recognizer).
    //
    // Recognized structurally — a CallExpr with an empty arg list, member ==
    // "ToString", and a receiver whose type is the SAME synthetic-Named shape
    // (`Kind::Named`, no user `declaration` — JsonSerializer is a compiler-
    // recognized opaque handle type, stdlib §2.15, never a real TypeSymbol) that
    // tryLowerSerializationCall's `rcn` dispatch requires before it ever reaches
    // the "JsonSerializer" branch — so the recognizer and the lowering stay in
    // lockstep and a same-named user class (which WOULD carry a real
    // `declaration`) cannot be misclassified as this producer. A bound local
    // TRANSFERS the single reference (no extra retain) and the scope-end
    // release — when the escape walk proves the local non-escaping — drops it
    // exactly once. No double-free: an escaping local is excluded from the
    // scope-end release by the escape walk (its +1 then leaks — the safe
    // direction, unchanged from before this fix).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    auto* tt = ctx_.exprType(*ma->target);
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        !tt->declaration &&
                        tt->astNode && tt->astNode->name &&
                        !tt->astNode->name->parts.empty() &&
                        tt->headName() == "JsonSerializer")
                        return true;  // bz_jser_to_string → rc=1 heap string
                }
            }
        }
    }
    // fix #10193 (stdlib §2.14 / §2.15 / §4.6 / §28.3 / §28.9, v0.361): the
    // built-in deserializers' STRING-returning read members — `ReadString()`
    // and `ReadFieldName()` — are +1 string PRODUCERS.
    //
    // §2.14 declares `method ReadString(): string;` and
    // `method ReadFieldName(): string;` on the `IDeserializer` vocabulary
    // interface, and §2.15 declares the `BinaryDeserializer` /
    // `JsonDeserializer` pair that implements it. The lowering
    // (`Emitter::lowerDeserializerReadMethod`,
    // LlvmBackend_Serialization.cpp) forwards each read to the runtime, and
    // `bz_binder_read_string` / `bz_binder_read_field_name` each "return a
    // newly-allocated bz_string_struct* (caller owns)" — a `malloc`'d header
    // whose rc is set to 1 (`bz_string_init_rc`), the producer's reference
    // (§28.3's "Fresh productions are owned", §28.9's "the implementation
    // reclaims the production", §4.6's "`string` is runtime-managed: its
    // memory is reclaimed automatically"). So the CALLER owns exactly ONE
    // reference and must discharge it.
    //
    // WITHOUT THIS ARM every consumer read the result as a BORROW, so nothing
    // discharged the producer's +1: a bound local retained it ON TOP of the
    // producer's own +1 (rc 1 -> 2) and its scope-end release dropped only
    // the bind's share (rc 2 -> 1), never the producer's; an interpolation
    // hole copied the bytes and released nothing; a field store retained on
    // top of it. The string itself (its 32-byte header and its data buffer)
    // leaked once per read.
    // MEASURED (issue #10193; generated-code LeakSanitizer/ASan):
    //   var t := d.ReadString();                    -> 35 byte(s) in 2 allocations
    //   Console.WriteLine($"[{d.ReadString()}]");   -> 35 byte(s) in 2 allocations
    //   the same over `JsonDeserializer`             -> 35 byte(s) in 2 allocations
    //   the same over an `IDeserializer` receiver   -> 35 byte(s) in 2 allocations
    //   two reads in one body                       -> 70 byte(s) in 4 allocations
    //   a USER method returning a fresh `string` (the control) -> CLEAN
    //
    // A bound local TRANSFERS the single reference (no extra retain) and the
    // scope-end release drops rc 1->0 exactly once; an interpolation hole
    // releases it after the concat borrows its bytes; a string-field store
    // TRANSFERS it into the field. No double free: an ESCAPING local is
    // excluded from the scope-end release by the escape walk (its +1 then
    // leaks — the safe direction, unchanged from before this fix).
    //
    // The member is recognised by the ONE classifier
    // (`LlvmBackend_Serialization.hpp`), which the LOWERING reads too, so the
    // two halves cannot drift — the same discipline the built-in
    // `Console.ReadLine()` (#9213) and `TextReader.ReadToEnd()` (#9199)
    // classifiers state.
    //
    // The `?.` SPELLING (§7.5) is admitted too: `d?.ReadString()` on a
    // NULLABLE `IDeserializer?` performs the SAME access on its non-null path
    // (the `?.` lowering runs the `.` twin — a synthetic `MemberAccessExpr`
    // over a placeholder receiver — so the runtime read is literally the same
    // `bz_binder_read_string`), so it mints the SAME fresh +1 string; on its
    // null path it yields a bare null, which carries no reference and is
    // released by the null-safe release. MEASURED (issue #10193's sibling
    // shape, `var d: IDeserializer? := …; d?.ReadString() ?? "none";`): 35
    // byte(s) in 2 allocations before this arm, clean after it.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (classifyBuiltinDeserializerStringRead(*call, ctx_) !=
            BuiltinDeserializerStringRead::None)
            return true;  // bz_binder_read_string → rc=1 heap string
    }
    // #2065 / §8.5 / §9.1 / §9.2 / §4.6 / §28.9 (v0.204): the SYNTHESIZED
    // `ToString()` on a positional or auto-hashable body record is a
    // +1 string PRODUCER. It lowers in lowerValueSemMethodOn to emitRecordToString
    // (LlvmBackend_String.cpp), which builds `"TypeName(Field: value, …)"` via a
    // chain of emitStringConcat calls; the FINAL concatenation mints the fresh
    // heap `bz.string` at rc := 1 (initStringRc) that the call hands the caller
    // as its single +1 reference — exactly the +1 single-reference shape of
    // `+`/interpolation/primitive-ToString/string.Join/StringBuilder.ToString
    // above. (The intermediate concats in the chain are a SEPARATE pre-existing
    // leak path — each is a +1 producer borrowed-then-dropped without an
    // in-chain release; out of scope for #2065, filed as a follow-up. The FINAL
    // string — the value the local actually binds — is what #2065 pins.)
    //
    // WHY THIS WAS NEEDED. Without this recognition the result was treated as a
    // BORROW: the local was retained at bind (rc 1→2) and released at scope end
    // (rc 2→1), so the producer's original +1 was NEVER decremented → leak. Each
    // iteration of a loop leaked the 32-byte bz.string header + its data buffer
    // (the #2060 lane's omitted ToString variant, promoted to its own issue as
    // #2065 — distinct from #1994 WriteLine-arg and #2023 ctor-arg: this is the
    // method-call-return-into-local shape).
    //
    // SOUNDNESS — same anchors as the other synthesized-ToString arms:
    //   * The synthesized record ToString goes through lowerValueSemMethodOn ONLY
    //     when no user-defined ToString override resolves on the record (a user
    //     override is a resolved MethodSymbol handled by isUserMethodStringReturnCall
    //     below — which already recognizes a user-method string return as +1).
    //   * Only an auto-bearing record (positional OR auto-hashable body)
    //     qualifies: the dispatcher returns the type-name STRING LITERAL (a pooled
    //     immortal sentinel, NOT +1) for an ineligible body record's ToString
    //     (§8.5), so the +1 recognition must NOT fire there — the literal-binding
    //     path leaves the slot alone (a sentinel retain/release is a no-op).
    //   * Enum.ToString also returns a literal (§8.5); excluded by the Record kind
    //     check below.
    //   * An ESCAPING local is excluded from the scope-end release by the escape
    //     walk (its +1 then leaks — the safe direction); the bind TRANSFERS the
    //     single reference (no extra retain is emitted), so the release drops it
    //     exactly once. No double-free.
    // The shape is matched structurally — CallExpr, empty args, member "ToString",
    // receiver type a Named record, auto-bearing per the SAME predicate
    // lowerValueSemMethodOn keys on — so the producer decision and the lowering
    // decision stay in lockstep.
    //
    // ⚠ THAT LOCKSTEP IS THE WHOLE CONTRACT, and #2934 broke it once already.
    // Both sides used to spell the question inline as `positional ||
    // isAutoEqualityBearingBodyRecord`, reading `positional` off the AST decl —
    // which is null for every IMPORTED type. While the lowering ALSO answered
    // "not auto-bearing" there, the two agreed and the answer was a name-only
    // literal sentinel, so nothing leaked. #2934 fixed the lowering (an imported
    // positional record must render "Pt(X: 1, Y: 2)", not a qualified head) and
    // left this copy on the AST-only read: the lowering then minted a fresh
    // rc=1 string that this recognizer did not recognize, so the bind RETAINED
    // it (1->2) and the scope-end release dropped it back to 1 — the producer's
    // original +1 never decremented. MEASURED across a real two-module build:
    // 962 bytes / 40 allocations over 20 iterations of
    // `var s := p.ToString();` on an imported `record Pt(X: int, Y: int)`.
    // Both sides now ask `recordIsAutoBearing`, so the lockstep is enforced by
    // there being ONE predicate rather than by two copies agreeing.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    auto* tt = ctx_.exprType(*ma->target);
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        tt->declaration &&
                        tt->declaration->kind == ast::TypeDeclKind::Record) {
                        if (recordIsAutoBearing(tt->declaration))
                            return true;  // emitRecordToString → rc=1 heap string
                    }
                    // fix #11371 (round 3) (§8.5 / §9.1 / §31.4 / stdlib §4.8 /
                    // stdlib §2.15, v0.376): the BUILT-IN RECORD family joins
                    // the Record arm above — the records the spec / stdlib
                    // declare as `public record` and this compiler models
                    // WITHOUT a user `ast::TypeDecl`, so the `tt->declaration`
                    // test the Record arm reads is NULL for every one of them
                    // and the arm could not see them.
                    //
                    // The LOCKSTEP is the whole contract (see the note above):
                    // the lowering side answers the same question with the
                    // SAME predicate — `sema::isBuiltinRecordWithComponents`
                    // — and lowers the built-in record's §8.5 rendering
                    // (`emitBuiltinRecordToString` → `emitComponentListToString`
                    // → `emitStringConcat`), whose FINAL concatenation mints a
                    // fresh heap `bz.string` at rc := 1. So the result IS the
                    // producer's +1 and the consumer owes it exactly one
                    // release.
                    //
                    // MEASURED (this lane's own ASan leg): without this arm
                    // `Console.WriteLine(r.ToString())` on an `ExceptionInfo`
                    // leaked the render — "SUMMARY: AddressSanitizer: 89
                    // byte(s) leaked in 2 allocation(s)" (the 32-byte header +
                    // the 57-byte data buffer) — because the console's #1031
                    // producer discharge (`tryLowerConsoleCall`'s
                    // `isPlusOneStringProducer` arm) did not recognise the
                    // argument as a producer, so nothing dropped the +1. The
                    // USER twin (`record EInfo(TypeName: string, …)`) was clean
                    // on the same program — the two spellings of §8.5's ONE
                    // rule must not differ.
                    //
                    // The predicate is the ONE family predicate, so a built-in
                    // record whose layout is NOT its components (stdlib §9.8's
                    // `Range<T>`, whose §8.5 rendering is `emitRangeToString`
                    // and is recognised by the Span/Range arm below) is not
                    // admitted here.
                    if (sema::isBuiltinRecordWithComponents(tt))
                        return true;  // emitBuiltinRecordToString → rc=1 heap string
                    // #2479 / §35.7 (mirrors the Record recognizer just above,
                    // same shape as #2065): a CONCRETE choice receiver's
                    // `.ToString()`, when auto-hashable, dispatches
                    // through lowerValueSemMethodOn to emitChoiceToString —
                    // for a payload-BEARING active case this always mints a
                    // fresh rc=1 heap string via at least one emitStringConcat
                    // call (the "TypeName.CaseName(" open-paren concat runs
                    // unconditionally whenever payload.size() >= 1); for a
                    // payload-FREE case it is a pooled literal SENTINEL
                    // instead (no concat at all) — recognizing it as a +1
                    // producer anyway is still SOUND (retaining then releasing
                    // a sentinel is a no-op) and keeps this check simple
                    // rather than distinguishing per-case at the AST level
                    // (the active case is a RUNTIME discriminant, not
                    // statically known here). LSan-confirmed without this: a
                    // `var s := someChoice.ToString();` local leaked the
                    // synthesized string's header + data buffer (borrow-
                    // retained at bind, never dropping the producer's +1) —
                    // found while regression-testing #2479's own fix, not a
                    // pre-existing #2065-class gap (choice ToString had no
                    // codegen at all before this commit).
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        tt->declaration &&
                        tt->declaration->kind == ast::TypeDeclKind::Choice &&
                        sema::isAutoEqualityBearingChoice(tt->declaration,
                                                          ctx_, tt))
                        return true;  // emitChoiceToString → rc=1 heap string
                }
            }
        }
    }
    // fix #2661 (spec §8.5 / §28.3 / §28.9, v0.252): `sp.ToString()` on a SPAN
    // and `r.ToString()` on a `Range<T>` are +1 producers for the same reason
    // the Record arm just above is — `emitSpanToString` / `emitRangeToString`
    // (LlvmBackend_String.cpp) mint a fresh rc=1 accumulator through
    // `emitStringConcat`, unconditionally (the head/open-paren concat always
    // runs). Without this arm a `var s := sp.ToString();` local was bound as a
    // BORROW and retained, never dropping the producer's +1: LSan-measured on
    // this fix's own probe, 960 bytes / 20 objects for a 20-iteration loop
    // binding the render to a local. Matched structurally on the RECEIVER's
    // type, exactly like the Record/Choice arms — a span and a `Range<T>` are
    // Named TypeRefs with no user `TypeSymbol`, so `tt->declaration` is null (or
    // the builtin Range stub) and the Record test above cannot see them.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target) {
                    const sema::TypeRef* tt = ctx_.exprType(*ma->target);
                    if (tt && (isSpanLikeTypeName(tt) || isRangeType(tt) ||
                               (tt->kind == sema::TypeRef::Kind::Named &&
                                !tt->declaration && tt->astNode &&
                                tt->astNode->name &&
                                !tt->astNode->name->parts.empty() &&
                                tt->astNode->name->parts[0] == "Range")))
                        return true;
                }
            }
        }
    }
    // §9.6 / §28.3 (#1184): `string.Join(separator, items)` lowers (in
    // LlvmBackend_Calls.cpp) to a freshly malloc'd buffer wrapped in a heap
    // `bz.string` whose rc := 1 (initStringRc) — exactly the +1 single-reference
    // shape of `+`/interpolation/range-slice/primitive-ToString. (The borrowed
    // item snapshot is freed inside the lowering; only the RESULT string is handed
    // to the caller at +1, and nothing else reclaims it.) Recognise it as a +1
    // producer so a `var s := string.Join(...)` local TRANSFERS that single
    // reference into its slot (no borrow-retain) and the scope-end release — when
    // the escape walk proves the local non-escaping — drops rc 1→0 and frees it
    // exactly once. No double-free: no extra retain is emitted, and an escaping
    // local is excluded from the release by the escape walk (its +1 then leaks,
    // the safe direction). Matched structurally — the callee is a MemberAccess on
    // the `string`/`String` type keyword with member `Join` and two args — to
    // mirror the static-call recognition in lowerStaticCall (it is a builtin: no
    // resolved MethodSymbol, so isUserMethodStringReturnCall below never sees it).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.size() == 2 && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "Join" && ma->target) {
                    if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                            ma->target.get())) {
                        if (tid->name == "string" || tid->name == "String")
                            return true;  // string.Join → rc=1 heap string
                    }
                }
            }
        }
    }
    // #2228 / stdlib §9.6 / §4.6 / §28.9: the three other static `string`
    // factory methods that mint a fresh heap `bz.string` at rc := 1 —
    // `string.From(c: char)` (1 arg, lowerStaticCall → emitPrimitiveToString →
    // bz_char_to_string), `string.From(buffer: Array<char>, start, count)` (3
    // args, lowerStaticCall → bz_str_from_char_array), and
    // `string.Repeat(c: char, count: int)` (2 args, lowerStaticCall → inline
    // malloc + initStringRc). Each is a builtin (no resolved MethodSymbol —
    // isUserMethodStringReturnCall below never sees them), each hands the caller
    // exactly +1, and each lowers in `Emitter::tryLowerStringMethod`
    // (LlvmBackend_String.cpp). The same family as the #2199 instance
    // string-transforming methods;
    // the static factories were the residual from the same gap. Without the
    // recognition, `var s := string.From('A')` etc. retain the result at bind
    // (rc 1→2) and release at scope end (rc 2→1) — never dropping the
    // producer's original +1 — leaking the 32-byte header + its data buffer
    // (the #2228 repro: 34 bytes for From(char), 133 bytes for Repeat('A', 100),
    // 36 bytes for From(buffer, 0, 3)).
    //
    // Recognize all three structurally — the callee is a MemberAccess on the
    // `string`/`String` type keyword with member `From` (1 char arg or 3
    // buffer/start/count args) or `Repeat` (2 char/count args) — to mirror the
    // static-call recognition in lowerStaticCall (same shape keys on, so the
    // recognition and the lowering stay in lockstep). A bound local TRANSFERS
    // the single reference (no extra retain) and the scope-end release — when
    // the escape walk proves the local non-escaping — drops rc 1→0 exactly
    // once. No double-free: an escaping local is excluded from the release by
    // the escape walk (its +1 then leaks, the safe direction).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->target) {
                    if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                            ma->target.get())) {
                        if (tid->name == "string" || tid->name == "String") {
                            std::size_t argc = call->args.size();
                            // §9.6 string.From(char): string — 1-arg overload.
                            // (v0.240, #2734: the OTHER two 1-arg overloads,
                            // From(CString)/From(WString), mint rc=1 too — via
                            // bz_string_from_utf8z / bz_string_from_utf16z — so
                            // the arity test stays correct for all three.)
                            if (ma->member == "From" && argc == 1)
                                return true;  // emitPrimitiveToString → rc=1
                            // §9.6 string.From(buffer, start, count): string —
                            // 3-arg overload, bz_str_from_char_array.
                            if (ma->member == "From" && argc == 3)
                                return true;  // bz_str_from_char_array → rc=1
                            // spec §32.6 / stdlib §9.6 + §10.4 (v0.240, #2734):
                            // string.FromCStringPointer(p) /
                            // FromWStringPointer(p) mint the SAME fresh rc=1
                            // string through the same two runtime entry points
                            // (emitStringFromFfiBuffer). Recognized here for the
                            // same reason as the From family: without it the
                            // bind borrow-RETAINS (rc 1→2) and the scope-end
                            // release only drops it back to 1, so the
                            // producer's reference never dies — LSan-confirmed
                            // 35 bytes for a 3-code-point result.
                            if ((ma->member == "FromCStringPointer" ||
                                 ma->member == "FromWStringPointer") &&
                                argc == 1)
                                return true;  // bz_string_from_utf8z/16z → rc=1
                            // §9.6 string.Repeat(char, count): string —
                            // 2-arg overload, inline malloc + initStringRc.
                            if (ma->member == "Repeat" && argc == 2)
                                return true;  // inline mint → rc=1
                        }
                    }
                }
            }
        }
    }
    // fix #7464 / stdlib §2.3 / spec §28.9 (v0.350): `Convert.ToString(value)`
    // and `Convert.ToString(value, toBase)`. Every overload of the one-argument
    // form renders its primitive operand through `emitPrimitiveToString` (a
    // fresh rc := 1 header + data buffer, or an immortal sentinel for a `bool`),
    // and the two-argument radix form mints the same rc := 1 `bz.string` inline
    // (the `rd.obj` / `initStringRc` block of `tryLowerBuiltinClassCall`'s
    // `Convert` arm). Neither was recognized here, so every consumer treated the
    // result as a BORROW and never discharged the producer's +1: a plain
    // `Console.WriteLine(Convert.ToString(7))` leaked 34 bytes in 2 allocations
    // per call (MEASURED, looped 100x under ASan). A sentinel result is a no-op
    // under every release. Matched like the `string.Join` / `From` arms above
    // (a CallExpr on the `Convert` type keyword), but a USER type that merely
    // spells `Convert` (receiver symbol is a user-declared type, or the callee
    // resolved to a MethodSymbol) is NOT this builtin.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if ((call->args.size() == 1 || call->args.size() == 2) && call->callee &&
            !expr_queries::calleeResolvedBySema(*call, ctx_)) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "ToString" && ma->target &&
                    !sema::isUserDeclaredTypeSym(ctx_.exprSymbol(*ma->target))) {
                    if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                            ma->target.get())) {
                        if (tid->name == "Convert")
                            return true;  // emitPrimitiveToString / rd.obj → rc=1
                    }
                }
            }
        }
    }
    // fix #7865 (stdlib §7.4 / §4.6 / §28.3 / §28.9, v0.350): the six §7.4
    // `Path` static methods are +1 string PRODUCERS.
    //
    // WHY IT IS A PRODUCER. stdlib §7.4 declares `Path` a `public static
    // class` whose members all return `string`:
    //
    //   public static method Combine(a: string, b: string): string;
    //   public static method GetFileName(path: string): string;
    //   public static method GetExtension(path: string): string;
    //   public static method GetFileNameWithoutExtension(path: string): string;
    //   public static method GetDirectoryName(path: string): string;
    //   public static method GetFullPath(path: string): string;
    //
    // There is no `Path` VALUE type: a `Path` call produces a `string`, and
    // `string` is runtime-managed (§4.6: "its memory is reclaimed
    // automatically") over a reference-counted leaf (§28.9). The `Path` arm of
    // `tryLowerBuiltinClassCall` (LlvmBackend_Calls.cpp) mints that result
    // with `ptrToStr` — a `calloc`'d header with rc := 1 (`initStringRc`) whose
    // data field is the `bz_path_*` entry point's malloc'd buffer — so the
    // CALLER owns exactly ONE reference to it: §28.3's producers arm, "Fresh
    // productions are owned".
    //
    // WITHOUT THIS ARM every consumer treated the result as a BORROW and
    // RETAINED on top of the producer's +1 (rc 1 -> 2), so the scope-end
    // release dropped only the consumer's own share (rc 2 -> 1) and the
    // producer's reference was never discharged: the 32-byte header AND its
    // data buffer leaked on every call. MEASURED (issue #7865): a
    // 100-iteration loop of `var r := Path.Combine("xxx", "yyy")` leaked 400
    // allocations under LeakSanitizer — 100 headers, 100 payloads and the
    // 200 `strToPath` C-string copies; and `Console.WriteLine(Path.Combine(
    // "x", "y"))` in the same loop leaked the header on every iteration. The
    // SAME gap as #2228 (`string.From` / `string.Repeat`) and #7464
    // (`Convert.ToString`), which this arm mirrors.
    //
    // A bound local TRANSFERS the single reference (no extra retain) and the
    // scope-end release drops rc 1->0 exactly once; a call argument and the
    // `Console.Write` #1031 arm discharge it at the end of the full
    // expression. No double free: an ESCAPING local is excluded from the
    // scope-end release by the escape walk (its +1 then leaks — the safe
    // direction).
    //
    // Matched like the `Convert.ToString` arm above (a CallExpr on the `Path`
    // type keyword, the callee NOT resolved by sema, the receiver NOT a
    // user-declared type), so a USER type that merely spells `Path` — or a
    // user extension of it — is NOT this builtin.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee && !expr_queries::calleeResolvedBySema(*call, ctx_)) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->target &&
                    !sema::isUserDeclaredTypeSym(ctx_.exprSymbol(*ma->target))) {
                    if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                            ma->target.get())) {
                        if (tid->name == "Path") {
                            const std::size_t argc = call->args.size();
                            // §7.4 `Combine(a: string, b: string): string`.
                            if (ma->member == "Combine" && argc == 2)
                                return true;  // ptrToStr → rc=1
                            // §7.4's five one-argument members.
                            if (argc == 1 &&
                                (ma->member == "GetFileName" ||
                                 ma->member == "GetExtension" ||
                                 ma->member == "GetFileNameWithoutExtension" ||
                                 ma->member == "GetDirectoryName" ||
                                 ma->member == "GetFullPath"))
                                return true;  // ptrToStr → rc=1
                        }
                    }
                }
            }
        }
    }
    // fix #9199 (stdlib §7.4 / §2.1 / §4.6 / §28.3 / §28.9, v0.359): the
    // built-in `TextReader.ReadToEnd(): string` is a +1 string PRODUCER — the
    // §7.4 sibling of the `Path` arm above.
    //
    // WHY IT IS A PRODUCER. stdlib §7.4 declares, on the abstract `TextReader`,
    //
    //   public method ReadToEnd(): string;
    //
    // and stdlib §2.1 declares `Console.In` as that class's ONE instance
    // ("`TextReader` has no concrete subclass in this library: its one
    // instance is `Console.In`"). The `ReadToEnd` lowering
    // (`emitTextReaderReadToEnd`, LlvmBackend_Calls2.cpp) reads standard input
    // into a heap buffer and mints the result the way every fresh string
    // production is minted: a `malloc`'d `bz.string` header whose rc is set to
    // 1 (`initStringRc`) — the producer's reference, §28.3's "Fresh productions
    // are owned" and §28.9's "the implementation reclaims the production"
    // (§4.6: "`string` is runtime-managed: its memory is reclaimed
    // automatically"). So the CALLER owns exactly ONE reference to it.
    //
    // WITHOUT THIS ARM every consumer treated the result as a BORROW and never
    // discharged the producer's +1: the bound local was not a release
    // candidate at all, so nothing released it and the read text leaked once
    // per run. MEASURED (issue #9199; generated-code LeakSanitizer): the
    // issue's own program — `var s: string := Console.In.ReadToEnd();` over
    // the input "hello\n" — leaked 39 bytes in 2 allocations (the 32-byte
    // header + the 7-byte data buffer), and a 200-iteration loop of the same
    // shape leaked 6606 bytes in 400 allocations.
    //
    // A bound local TRANSFERS the single reference (no extra retain) and the
    // scope-end release drops rc 1->0 exactly once; a call argument and the
    // `Console.Write` #1031 arm discharge it at the end of the full
    // expression. No double free: an ESCAPING local is excluded from the
    // scope-end release by the escape walk (its +1 then leaks — the safe
    // direction).
    //
    // THE DISCRIMINATOR IS THE LOWERING'S OWN (`classifyTextReaderReadToEnd`,
    // `src/codegen/LlvmBackend_TextReader.hpp`), so the two halves agree on
    // WHICH call is the built-in member: the SYNTACTIC receiver `Console.In`,
    // or a VALUE of the built-in `TextReader` type. A USER's own `ReadToEnd`
    // (its callee resolves to a MethodSymbol) and a USER class named
    // `TextReader` are both excluded, exactly as the lowering excludes them.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (classifyTextReaderReadToEnd(*call, ctx_) !=
            TextReaderReceiverKind::None)
            return true;  // emitTextReaderReadToEnd → initStringRc → rc=1
    }
    // fix #9812 (stdlib §7.4, spec §7.5 / §28.9, v0.360): the `?.` spelling of
    // `ReadLine` / `ReadToEnd` on a `TextReader?` receiver. The `?.` lowering
    // (lowerNullCondBuiltinCall) runs the `.` twin's own read on the non-null
    // path, which mints the same fresh rc := 1 string (a bare null on the null
    // path, which every release tolerates). Without this arm the `.` arms above
    // (which read the `.` spelling only) never matched, the bind took the
    // BORROW reading, and every read leaked its line.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee) {
            if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(
                    call->callee.get())) {
                if ((ncm->member == "ReadLine" || ncm->member == "ReadToEnd") &&
                    ncm->target && !expr_queries::calleeResolvedBySema(*call, ctx_)) {
                    auto* tt = ctx_.exprType(*ncm->target);
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        !tt->declaration && tt->headName() == "TextReader")
                        return true;
                    // fix #10504 (stdlib §2.1 / §7.4, §7.5 / §28.9, v0.361):
                    // the SAME `?.` member over the SYNTACTIC console reader
                    // — `Console.In?.ReadLine()` / `Console.In?.ReadToEnd()`.
                    //
                    // The `?.` lowering (fix #10504, LlvmBackend_Calls2.cpp)
                    // runs the `.` spelling's own read over the syntactic
                    // receiver, which mints the same fresh rc := 1 string —
                    // so without this arm the bind would take the BORROW
                    // reading and every read would leak its line (the #9812
                    // story, over the syntactic receiver).
                    if (syntacticConsoleReader(ctx_, ncm->target.get()))
                        return true;
                }
            }
        }
    }
    // fix #9831 (stdlib §3.2, spec §28.9, v0.360): `Encoding.GetString(bytes)`
    // mints a FRESH +1 managed string (tryLowerEncodingCall's 1-arg arm ->
    // bz_encoding_*_get_string -> rc := 1), so the producer predicate must
    // recognise it or the consumer takes the BORROW reading and the minted
    // string leaks (200x loop: 6400 B). The receiver is the literal singleton
    // `Encoding.UTF8|UTF16|UTF32|ASCII` or any Encoding-typed VALUE (a local,
    // parameter, field), and the `?.` spelling (`e?.GetString(b)` on an
    // `Encoding?`) runs the same `.` twin on its non-null path, so it is the
    // same producer. The receiver gate is the one tryLowerEncodingCall uses,
    // so the two decisions stay in lockstep (#7028 / #8126).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.size() == 1 && call->callee &&
            !expr_queries::calleeResolvedBySema(*call, ctx_)) {
            const ast::Expr* recv = nullptr;
            if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                    call->callee.get())) {
                if (ma->member == "GetString") recv = ma->target.get();
            } else if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(
                           call->callee.get())) {
                if (ncm->member == "GetString" && ncm->typeArgs.empty())
                    recv = ncm->target.get();
            }
            if (recv) {
                bool isEncoding = false;
                if (auto* lit = dynamic_cast<const ast::MemberAccessExpr*>(recv)) {
                    if (auto* clsId = dynamic_cast<const ast::IdentifierExpr*>(
                            lit->target.get())) {
                        isEncoding = clsId->name == "Encoding" &&
                                     (lit->member == "UTF8" ||
                                      lit->member == "UTF16" ||
                                      lit->member == "UTF32" ||
                                      lit->member == "ASCII") &&
                                     sema::receiverMayReachBuiltinStaticArm(
                                         ctx_.exprSymbol(*clsId));
                    }
                }
                if (!isEncoding)
                    isEncoding = sema::isStdlibEncodingType(ctx_.exprType(*recv));
                if (isEncoding) return true;  // tryLowerEncodingCall -> initStringRc -> rc=1
            }
        }
    }
    // fix #9260 (stdlib §7.4 / §2.1 / §4.6 / §28.3 / §28.9, v0.359): the
    // built-in `TextReader.ReadLine(): string?` is a +1 string PRODUCER — the
    // §7.4 sibling of the `ReadToEnd` arm above.
    //
    // WHY IT IS A PRODUCER. stdlib §7.4 declares, on the abstract
    // `TextReader`,
    //
    //     public abstract method ReadLine(): string?;  // null at EOF
    //
    // and stdlib §2.1 declares `Console.In` as that class's ONE instance. The
    // `ReadLine` lowering (`emitConsoleReadLine`, LlvmBackend_Calls.cpp —
    // the SAME reader §2.1's `Console.ReadLine()` uses) reads one line from
    // standard input into a heap buffer and mints the result the way every
    // fresh string production is minted: a `malloc`'d `bz.string` header
    // whose rc is set to 1 (`initStringRc`) — the producer's reference, §28.3's
    // "Fresh productions are owned" and §28.9's "the implementation reclaims
    // the production" (§4.6: "`string` is runtime-managed: its memory is
    // reclaimed automatically"). So the CALLER owns exactly ONE reference to
    // it.
    //
    // WITHOUT THIS ARM every consumer treated the result as a BORROW and
    // never discharged the producer's +1: the bound local was not a release
    // candidate at all, so nothing released it and the read line leaked once
    // per read. That leak is the ONE #9213 MEASURED for §2.1's own
    // `Console.ReadLine()` — the same reader, the same shape, the same
    // missing arm: 38 bytes in 2 allocations for one read, and 7600 bytes in
    // 400 allocations over a 200-iteration loop (generated-code
    // LeakSanitizer). On the BASE of this issue the leak cannot be seen at
    // all, because the call was not lowered and minted NOTHING — the arm is
    // what keeps the new lowering leak-free.
    //
    // A bound local TRANSFERS the single reference (no extra retain) and the
    // scope-end release drops rc 1->0 exactly once; a call argument and the
    // `Console.Write` #1031 arm discharge it at the end of the full
    // expression. No double free: an ESCAPING local is excluded from the
    // scope-end release by the escape walk (its +1 then leaks — the safe
    // direction).
    //
    // THE NULL AT EOF. The result is `string?`: at end of input the call
    // returns NULL and mints NOTHING. The arm says only WHETHER the call can
    // mint a fresh production, never whether THIS run produced a value, and
    // the runtime's string release is null-safe — so the EOF case discharges
    // nothing and crashes nothing.
    //
    // THE DISCRIMINATOR IS THE LOWERING'S OWN (`classifyTextReaderReadLine`,
    // `src/codegen/LlvmBackend_TextReader.hpp`), so the two halves agree on
    // WHICH call is the built-in member: the SYNTACTIC receiver `Console.In`,
    // or a VALUE of the built-in `TextReader` type. A USER's own `ReadLine`
    // (its callee resolves to a MethodSymbol) and a USER class named
    // `TextReader` are both excluded, exactly as the lowering excludes them.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (classifyTextReaderReadLine(*call, ctx_) !=
            TextReaderReceiverKind::None)
            return true;  // emitConsoleReadLine → initStringRc → rc=1
    }
    // fix #8016 (stdlib §7.3 / §4.6 / §28.9, v0.350): `File.ReadAllText(path)`
    // is a +1 string PRODUCER — the §7.3 sibling of #7865's §7.4 `Path` arm
    // above.
    //
    // WHY IT IS A PRODUCER. stdlib §7.3 declares `File` a `public static
    // class`, and `ReadAllText` is the ONE member whose result is a `string`:
    //
    //   public static method ReadAllText(path: string): string;
    //
    // (Every other §7.3 `File` member returns `bool`, nothing, an `owned
    // Array<byte>` / `owned Array<string>`, or a `Task<string>` — none of
    // which is a `string` production.)
    //
    // The `File` arm of `tryLowerBuiltinClassCall` (LlvmBackend_Calls.cpp)
    // mints that result with `ptrToStr` — a `calloc`'d header with rc := 1
    // (`initStringRc`) whose data field is the `bz_file_read_all_text`
    // buffer — so the CALLER owns exactly ONE reference to it. §28.9 is the
    // ground: `string` is runtime-managed ("How the runtime manages their
    // lifecycle (reference counting, region allocation, or other) is not part
    // of this specification"), and "the implementation reclaims the
    // production" — so a fresh production the implementation mints and hands
    // to the caller is the CALLER's to discharge, exactly once.
    //
    // WITHOUT THIS ARM every consumer treated the result as a BORROW and
    // RETAINED on top of the producer's +1 (rc 1 -> 2), so the scope-end
    // release dropped only the consumer's own share (rc 2 -> 1) and the
    // producer's reference was never discharged: the 32-byte header AND its
    // data buffer leaked on every call. MEASURED (issue #8016; generated-code
    // LeakSanitizer, 100-iteration loop of `var s := File.ReadAllText(
    // "/no/such/file")`): 200 allocations / 4600 B before this arm — 100
    // headers (32 B) + 100 data buffers (14 B) + the 100 `strToPath` C-string
    // copies the call site now frees (fix #8016's other half).
    //
    // A bound local TRANSFERS the single reference (no extra retain) and the
    // scope-end release drops rc 1->0 exactly once; a call argument and the
    // `Console.Write` #1031 arm discharge it at the end of the full
    // expression. No double free: an ESCAPING local is excluded from the
    // scope-end release by the escape walk (its +1 then leaks — the safe
    // direction).
    //
    // Matched like the `Path` arm above (a CallExpr on the `File` type
    // keyword, the callee NOT resolved by sema, the receiver NOT a
    // user-declared type), so a USER type that merely spells `File` — or a
    // user extension of it — is NOT this builtin.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee && !expr_queries::calleeResolvedBySema(*call, ctx_)) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->target &&
                    !sema::isUserDeclaredTypeSym(ctx_.exprSymbol(*ma->target))) {
                    if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                            ma->target.get())) {
                        if (tid->name == "File") {
                            // §7.3 `ReadAllText(path: string): string` — the
                            // only §7.3 `File` member with a `string` result.
                            if (ma->member == "ReadAllText" &&
                                call->args.size() == 1)
                                return true;  // ptrToStr → rc=1
                        }
                    }
                }
            }
        }
    }
    // fix #7950 (stdlib §2.4 / §4.6 / §28.3 / §28.9, v0.355): `Environment.
    // Get(name: string): string?` is a +1 string PRODUCER.
    //
    // WHY IT IS A PRODUCER. stdlib §2.4 declares:
    //
    //   public static method Get(name: string): string?;    // null when the
    //                                                      //   variable is
    //                                                      //   absent
    //
    // and the `Environment` arm of `tryLowerBuiltinClassCall`
    // (LlvmBackend_Calls.cpp) mints that result the way every fresh string
    // production is minted: a malloc'd COPY of the variable's bytes plus a
    // malloc'd `bz.string` header whose rc is set to 1 (`initStringRc`) — the
    // producer's reference, §28.3's "Fresh productions are owned" and §28.9's
    // "the implementation reclaims the production". The copy is NECESSARY:
    // the C library owns the buffer `getenv` returns and may invalidate it
    // on the next `setenv`, so the Bezel string cannot borrow it.
    //
    // WITHOUT THIS ARM every consumer treated the result as a BORROW, so
    // nothing discharged the producer's +1: a bound local was not even a
    // release candidate (the local's own type is the call's sema type, and
    // `Environment.Get` has none — the §2.4 `Get` result is UNTYPED in sema,
    // so the borrow arm of `collectStringReleaseEligible` does not admit it
    // either), and a call argument was never released at the end of the full
    // expression. MEASURED (issue #7950; generated-code LeakSanitizer, a
    // 100-iteration loop of `var g := Environment.Get("BZ7950_X");`):
    // 200 allocations / 3400 B — 100 headers (32 B) + 100 data buffers.
    //
    // A bound local TRANSFERS the single reference (no extra retain) and the
    // scope-end release drops rc 1->0 exactly once; a call argument is
    // discharged at the end of the full expression by the general call path.
    // No double free: an ESCAPING local is excluded from the scope-end
    // release by the escape walk (its +1 then leaks — the safe direction).
    //
    // Matched like the `Path` (#7865) and `File.ReadAllText` (#8016) arms
    // above (a CallExpr on the `Environment` type keyword, the callee NOT
    // resolved by sema, the receiver NOT a user-declared type), so a USER
    // type that merely spells `Environment` — or a user extension of it — is
    // NOT this builtin.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee && !expr_queries::calleeResolvedBySema(*call, ctx_)) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->target &&
                    !sema::isUserDeclaredTypeSym(ctx_.exprSymbol(*ma->target))) {
                    if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                            ma->target.get())) {
                        if (tid->name == "Environment") {
                            // §2.4 `Get(name: string): string?` — the only
                            // §2.4 member whose result is a `string`.
                            if (ma->member == "Get" && call->args.size() == 1)
                                return true;  // malloc + initStringRc → rc=1
                        }
                    }
                }
            }
        }
    }
    // fix #9213 (stdlib §2.1 / §4.6 / §28.3 / §28.9, v0.359): the built-in
    // `Console.ReadLine(): string?` is a +1 string PRODUCER — the §2.1 sibling
    // of the `Environment.Get` arm above.
    //
    // WHY IT IS A PRODUCER. stdlib §2.1 declares, on the built-in `Console`,
    //
    //   public static method ReadLine(): string?;     // null at EOF
    //
    // and the `ReadLine` lowering (`emitConsoleReadLine`, LlvmBackend_Calls.cpp)
    // reads one line from standard input into a heap buffer and mints the
    // result the way every fresh string production is minted: a `malloc`'d
    // `bz.string` header whose rc is set to 1 (`initStringRc`) — the producer's
    // reference, §28.3's "Fresh productions are owned" and §28.9's "the
    // implementation reclaims the production" (§4.6: "`string` is
    // runtime-managed: its memory is reclaimed automatically"). So the CALLER
    // owns exactly ONE reference to it.
    //
    // WITHOUT THIS ARM every consumer treated the result as a BORROW and never
    // discharged the producer's +1: the bound local was not a release candidate
    // at all, so nothing released it and the read line leaked once per read.
    // MEASURED (issue #9213; generated-code LeakSanitizer): the issue's own
    // program — `var s := Console.ReadLine();` over the input "hello\n" —
    // printed `5` and then reported `SUMMARY: AddressSanitizer: 38 byte(s)
    // leaked in 2 allocation(s)` (the 32-byte `bz.string` header + the 6-byte
    // data buffer), exit status 99.
    //
    // A bound local TRANSFERS the single reference (no extra retain) and the
    // scope-end release drops rc 1->0 exactly once; a call argument and the
    // `Console.Write` #1031 arm discharge it at the end of the full expression.
    // No double free: an ESCAPING local is excluded from the scope-end release
    // by the escape walk (its +1 then leaks — the safe direction).
    //
    // THE NULL AT EOF. The result is `string?`: at end of input the call
    // returns NULL and mints NOTHING. The arm says only WHETHER the call can
    // mint a fresh production, never whether THIS run produced a value, and
    // the runtime's string release is null-safe — so the EOF case discharges
    // nothing and crashes nothing.
    //
    // THE DISCRIMINATOR IS THE LOWERING'S OWN (`isBuiltinConsoleReadLine`,
    // `src/codegen/LlvmBackend_Console.hpp`), so the two halves agree on
    // WHICH call is the built-in member: the SYNTACTIC receiver `Console`
    // (the built-in CLASS, read the same way `Console.In` / `Console.Out` /
    // `Console.Error` are read). A VALUE named `Console` is member access, not
    // the built-in class (fix #8126, §2.7 rule 1, v0.355), and a USER class
    // named `Console` has its own member surface and its own dispatch — both
    // are excluded, exactly as the lowering excludes them.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (isBuiltinConsoleReadLine(*call, ctx_))
            return true;  // emitConsoleReadLine → initStringRc → rc=1
    }
    // #2199 / stdlib §9.6 / §4.6 / §28.9 (v0.220): the stdlib `string` INSTANCE
    // methods that transform self into a fresh heap `bz.string` at rc := 1. Each
    // lowers (in tryLowerStringMethod, LlvmBackend_String.cpp) to either an inline
    // malloc + initStringRc (`#422: producer's reference, rc := 1`) or to a
    // runtime helper that mints the same shape — `bz_str_substring`,
    // `bz_str_replace`, `bz_str_trim_chars`, `bz_str_pad`. The previous producer
    // recognizer enumerated ONLY the static `string.Join` form plus the
    // ToString-family (numeric/char/Guid/DateTime/TimeSpan/DateOnly/TimeOnly/
    // StringBuilder/synthesized record); the string-transforming instance methods
    // were absent. So a consumer (the `??` arm normalization in #1948 / #1952,
    // the WriteLine arg in #1994, the field-store in #2023, a bound-local in
    // #2065, …) saw the result as a BORROW and RETAINED it, double-counting the
    // producer's +1. The extra reference never dropped → leak (the #2199 repro:
    // 140 bytes leaked in 8 allocations across 4 iterations of `p ?? s.ToUpper()`;
    // the same shape as the ToString-family gaps closed by #1982 / #1988 /
    // #1989 / #2065).
    //
    // Recognize each by the SAME shape tryLowerStringMethod keys on — a CallExpr
    // whose callee is a MemberAccessExpr on a NON-NULLABLE `string` receiver,
    // with a recognized method name and an arg count that matches one of the
    // overloads the lowering mints at rc=1 — so the recognizer and the lowering
    // stay in lockstep. An ESCAPING local is excluded from the scope-end release
    // by the escape walk (its +1 then leaks — the safe direction); the consumer
    // TRANSFERS the single reference (no extra retain is emitted), so the release
    // drops it exactly once. No double-free. The property getters (`Length`,
    // `IsAscii`, `[i: int]`) and the bool/int methods
    // (`Equals`, `CompareTo`, `StartsWith`, `EndsWith`, `Contains`, `IndexOf`,
    // `LastIndexOf`, `GetHashCode`, `ToInt32`, `ToInt64`, `ToDouble`, `ToFloat`,
    // `ToBoolean`, `CountOf`, `Split`, `ToCharArray`, `GetEnumerator`,
    // `AsSpan`) are NOT covered here because they either don't return `string` or
    // don't go through tryLowerStringMethod's rc=1 path; they keep the existing
    // non-producer classification (the borrowed/identity reads). The slicing
    // property `[r: Range<int>]: string` is not an instance METHOD — it is
    // covered by the IndexExpr arm above, in both of its spellings since
    // #7119.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->target) {
                    auto* tt = ctx_.exprType(*ma->target);
                    // fix #7139 / §7.4 / §7.11 / §9.6 / §28.9 (v0.343): the
                    // receiver's DECLARED nullability is NOT part of the
                    // producer contract, and reading it here is what made
                    // EVERY string-producing §9.6 instance method leak its
                    // producer's reference on a §7.4-narrowed `string?`
                    // receiver.
                    //
                    // §7.4 (v0.343): "Member access, method calls, and
                    // indexing on a nullable value are compile errors unless
                    // the compiler has narrowed it to non-null". Sema
                    // enforces that in ONE gate (ExprTC::resolveMemberAccess),
                    // and the gate rejects EVERY nullable receiver that is not
                    // narrowed: a simple local / parameter whose §7.4 flow
                    // fact does not hold, a field or property that is not a
                    // narrowed `readonly` path, an index result, and every
                    // other expression shape (a call result, a conditional, a
                    // `??` result, …). ⇒ a member access whose receiver's
                    // static type is still `string?` at THIS point is a
                    // receiver §7.4 has narrowed non-null — the program would
                    // not have compiled otherwise. The narrowing is a FLOW
                    // fact, so the receiver's DECLARED type stays `string?`
                    // and `ctx_.exprType` still reports it as nullable.
                    //
                    // §7.11 (v0.343): "The rule reads the operand's static
                    // type, so an operand that §7.4 has narrowed non-null is a
                    // non-nullable operand and the ordinary operator applies
                    // to it unchanged." ⇒ after the narrowing the receiver IS a
                    // non-nullable operand, and the ordinary (non-nullable)
                    // path is the one that runs.
                    //
                    // The LOWERING agrees, so the two stay in lockstep:
                    // tryLowerStringMethod does not branch on the receiver's
                    // nullability — `string?` is a BARE nullable pointer
                    // (isNullableRefTy: "Covers `string?`, `Object?`, and
                    // nullable class/interface fields"), so `self` is the
                    // same `bz_string*` in both cases — and it mints the fresh
                    // string at rc := 1 either way. Reading the DECLARED
                    // nullability here made the recognizer and the lowering
                    // DISAGREE about the receiver: the consumer then retained
                    // on top of the producer's +1 and the producer's original
                    // +1 never died. MEASURED before this fix: 3269 byte(s)
                    // in 79 allocation(s) for a 40-iteration loop of
                    // `var s: string? := "x"; var t: string := s.Repeat(50);`
                    // (83 B per iteration: the 32-byte `bz_string` header plus
                    // the 51-byte data buffer).
                    //
                    // The `?.` spelling is a DIFFERENT AST node
                    // (ast::NullCondMemberExpr) and never reaches this arm —
                    // it keeps its own classification, and its own codegen gap
                    // is tracked separately (#7130). The `?.` arm below is its
                    // own answer.
                    if (tt && tt->kind == sema::TypeRef::Kind::Primitive &&
                        tt->primitive == sema::PrimitiveType::String) {
                        std::string_view m = ma->member;
                        std::size_t argc = call->args.size();
                        if (stringInstanceMethodMintsFreshString(m, argc))
                            return true;
                        // fix #7706 (stdlib §9.6, v0.350): no INSTANCE
                        // `Repeat(count)` arm. It is not a §9.6 member; a call
                        // spelled that way is a user extension's, whose result
                        // is classified by the extension-call path.
                        // fix #7746 (stdlib §9.6, v0.350): no `GetField` arm; not a §9.6 member.
                    }
                    // stdlib §3.3 / #971: `span.ToString()` on a
                    // ReadOnlyStringSpan materializes the span's code points
                    // through the SAME `bz_str_substring` helper as
                    // `string.Substring` above, so it hands the caller rc := 1
                    // and belongs in this recognizer for the same reason: a
                    // consumer that treated it as a borrow would retain on top
                    // of the producer's +1 and leak (the #2199 shape). The
                    // receiver is the span view type — a Named TypeRef with no
                    // user TypeSymbol, carrying the synthetic astNode.
                    if (tt && tt->kind == sema::TypeRef::Kind::Named &&
                        !tt->declaration && tt->astNode && tt->astNode->name &&
                        !tt->astNode->name->parts.empty() &&
                        tt->headName() == "ReadOnlyStringSpan" &&
                        ma->member == "ToString" && call->args.empty())
                        return true;
                }
            }
            // fix #7747 (§7.5, stdlib §9.6, §28.9, v0.355): the `?.` spelling
            // of the §9.6 string instance methods is now ADMITTED (the `?.`
            // string gate in sema no longer refuses it — §7.5 defines `x?.M`
            // for any member access), and its lowering mints the SAME fresh
            // rc := 1 string on the non-null path: `lowerNullCondBuiltinCall`
            // runs the `.` twin's own `tryLowerStringMethod` over the already
            // lowered receiver and merges the result with a null pointer.
            //
            // So the `?.` spelling needs the SAME producer recognition, or a
            // consumer (a bound local, a WriteLine argument, a `+` operand, …)
            // treats the result as a BORROW, RETAINS it on top of the
            // producer's +1, and the producer's reference is never dropped —
            // the #2199 / #7139 leak shape. MEASURED on this fix's parent
            // (ASan/LSan): a 100-iteration loop of `var s: string? := "abcde";
            // var t := s?.ToUpper();` leaked 3200 byte(s) in 100 objects
            // (+ 600 byte(s) indirect) — the `bz_str_case` result of the
            // `ToUpper` — while the byte-identical `.` spelling was clean.
            //
            // The recognizer reads the SAME member list as the `.` spelling
            // (`stringInstanceMethodMintsFreshString`), so the two spellings
            // cannot drift apart. The result is NULLABLE (a bare null on the
            // null path), and every release tolerates a null — the same
            // argument the `?.` ToString arms (#6680 / #7953) already make.
            if (auto* ncm =
                    dynamic_cast<const ast::NullCondMemberExpr*>(
                        call->callee.get())) {
                if (ncm->target) {
                    auto* ntt = ctx_.exprType(*ncm->target);
                    if (ntt && ntt->kind == sema::TypeRef::Kind::Primitive &&
                        ntt->primitive == sema::PrimitiveType::String &&
                        stringInstanceMethodMintsFreshString(
                            ncm->member, call->args.size()))
                        return true;
                }
            }
        }
    }
    // #429 (RETURN-escape category) / §4.6 / §28.9: a CALL to a user-defined,
    // locally-compiled method whose declared return type is `string` hands the
    // caller EXACTLY +1 (the callee's ReturnStmt lowering mints it). So such a
    // call is a +1 producer at the call site: a bound local TRANSFERS the single
    // reference (no extra retain) and releases it at scope end if non-escaping,
    // and a string-field store TRANSFERS it into the field. Builtin stdlib string
    // methods and cross-module imported methods are EXCLUDED (see the helper).
    if (isUserMethodStringReturnCall(init)) return true;
    // fix #3302 (§31.4, v0.360): `base.ToString()` that reaches the built-in
    // exception's own rendering mints a fresh +1 (bz_exc_tostring), unlike the
    // §8.5 literal default it replaced. See isBaseExceptionToStringCall.
    if (isBaseExceptionToStringCall(init)) return true;
    // #429 (closure CALL-RETURN category) / §28.9 / §27.5: a CALL to a
    // function-typed LOCAL or PARAMETER whose declared funcReturn is non-nullable
    // `string`. After the lambda expr-body minting fix (lowerLambda Part 1) ALL
    // `() -> string` closures hand their caller exactly +1 — the expr-body path
    // now mints +1 for borrow returns (mirroring ReturnStmt), and the block-body
    // path always went through ReturnStmt which already minted. So calling any
    // `() -> string` local/param is a +1 string producer at the call site.
    // Recognised by: CallExpr whose callee resolves to a LocalSymbol or
    // ParameterSymbol, AND whose call-expression sema type is non-nullable
    // string (the callee's funcReturn is string). MethodSymbol callees are
    // covered by isUserMethodStringReturnCall above; this catches the
    // closure-local-call shape (`var f := C.Make(...); f()` → `f().Length`
    // must release the +1 string returned by calling f).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee) {
            sema::Symbol* sym = ctx_.exprSymbol(*call->callee);
            // fix #8846 (§28.9 / §27.5, v0.359): an IMMEDIATELY-INVOKED lambda
            // `(lambda() => t + "q")()` calls the same lambda body the named
            // twin does, which mints +1 for its string result, so the IIFE
            // call is a +1 producer exactly like a call through a local.
            const bool iifeCallee =
                dynamic_cast<const ast::LambdaExpr*>(call->callee.get()) !=
                nullptr;
            // fix #8788 (§28.9 / §27.5, v0.359): the FORWARDING twin of the
            // LOCAL / PARAMETER case — the callee is the RESULT OF ANOTHER
            // CALL (`f2()()`, a lambda whose body is another lambda), so the
            // callee expression names no slot and carries no symbol of its
            // own: it is a COMPUTED function value. The closure it produces is
            // a function value like any other, so its body mints +1 for its
            // `string` return exactly as the local/param twin does
            // (lowerLambda's expression-body path, or the block-body
            // ReturnStmt path), and the call site must TRANSFER that single
            // reference rather than retain on top of it.
            //
            // Before this arm the forwarding shape fell through to the BORROW
            // path: the bound local retained the result on top of the callee's
            // +1 and released only its own retain at scope end, so the
            // callee's reference was never discharged — the #8788 leak (32 B
            // + 4 B per call, measured under ASan/LSan).
            //
            // The gate is the callee's SYNTAX (a call expression), so no
            // existing verdict moves: a local/param callee keeps the arm
            // above, a method callee keeps isUserMethodStringReturnCall, and a
            // function-typed FIELD callee — the same defect, tracked as
            // #8248 — keeps its own (still open) verdict.
            const bool forwardingCallee =
                !sym &&
                dynamic_cast<const ast::CallExpr*>(call->callee.get()) != nullptr;
            if (iifeCallee ||
                dynamic_cast<sema::LocalSymbol*>(sym) ||
                dynamic_cast<sema::ParameterSymbol*>(sym) ||
                forwardingCallee) {
                // The result type of the call is the funcReturn of the callee.
                // If that result is string (nullable OR non-nullable, fix #2196),
                // this call is a +1 producer.
                const sema::TypeRef* resultTy = ctx_.exprType(*init);
                // fix #9007 / §14.1 / §27.5 / §28.9 (v0.359): inside a generic
                // instantiation sema typed the call at the bare `T`, but
                // lowerLambda (fix #8946) now mints +1 for a lambda whose
                // result substitutes to `string` — so the call is a +1
                // producer at the CONCRETE type. Classify it there, or the
                // consumer treats the minted reference as a borrow and leaks
                // it. A lookup only (this predicate is const): a bare
                // parameter owned by the callee itself is left alone, exactly
                // as lowerLambda's mint predicate leaves it.
                // The SAME predicate lowerLambda's mint uses
                // (mintedBareTypeParamResult): a DECLARED `T?` result is
                // minted, and so is a producer here, only at a `string` /
                // `string?` binding (fix #9120); a method-reference thunk
                // over a generic method's bare `T` / `T?` result takes the
                // same verdict (fix #9721, makeGenericMethodThunk). fix #9118
                // (§14.1, §27.5, §28.9, v0.359): a binding of `T = string?`
                // IS minted (the nullable `string` is the same runtime-managed
                // reference), so the call is a producer here too — the two
                // verdicts move together, which is the whole point of the
                // shared predicate.
                if (const sema::TypeRef* minted =
                        mintedBareTypeParamResult(resultTy))
                    resultTy = minted;
                if (resultTy &&
                    resultTy->kind == sema::TypeRef::Kind::Primitive &&
                    resultTy->primitive == sema::PrimitiveType::String)
                    return true;
            }
        }
    }
    // fix #2304 / §11 (properties) / §4.6 / §28.9: an EXPRESSION-BODIED string
    // PROPERTY read `obj.Tag` (a MemberAccessExpr — NOT a CallExpr) mints +1
    // through the same path as the property's own getter body. `isUserMethodStringReturnCall`
    // does not see it (the syntactic form is a MemberAccessExpr, not a CallExpr
    // to a MethodSymbol), so without this arm the consumer (a `var s := obj.Tag;`
    // bound local, a ctor-arg, a return-value, a field-store, a WriteLine-arg)
    // retained the result as if it were a BORROW and never discharged the
    // producer's +1 — leaking the freshly-allocated bz.string header +
    // data buffer at scope end (37 bytes / 2 allocations per read, scaling
    // with any loop over a string property). The shape is matched via the
    // SAME `computedGetterOf` predicate lowerPropertyRead keys on: an
    // expression-bodied property (PropertyDecl with bodyKind == Expression,
    // the `=>` form) OR a block-getter with an expression body (`{ get => expr; }`)
    // is a +1 string producer iff its body expression is itself a +1 producer.
    // Recursing isPlusOneStringProducer on the body handles every existing
    // producer shape (`+`/interpolation/case/if/??/substring/transforming-method/
    // ToString/user-method) — a block-getter that returns a borrow, an imported
    // string-returning property, an indexer `obj[i]`, or a property whose body
    // is not a recognized producer all correctly return false here (the body
    // arms of isPlusOneStringProducer handle the borrow/imported paths, and
    // statement-bodied block getters whose body is NOT exactly one
    // `return <producer>;` continue to return null from the inline predicate
    // below — their bodies can still produce a borrow at any single point we
    // don't statically know, so they are conservatively left for the borrow
    // path; no leak there, no double-release either). Indexers and non-string
    // properties are excluded by the type/symbol gate below.
    // The inlined getter body of a non-indexer property read, the SAME body
    // lowerPropertyRead / the `?.` read lower in place (#2304 / #2704); null
    // when there is none to inspect (an imported or auto property).
    auto inlinedGetterBody =
        [this](const sema::PropertySymbol* ps) -> const ast::Expr* {
        // Inline the predicate that computedGetterOf keys on
        // (isPlusOneStringProducer is `const`, but computedGetterOf
        // is not — duplicating the small constant-time check here
        // keeps this const-correct without widening the API):
        // an expression-bodied property, OR a block-getter with an
        // expression body.
        // SEAM-ACCESSOR: documented in the #2304 comment above -- "an
        // imported string-returning property ... correctly
        // return false here" (conservative borrow path). #3152
        auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
        const ast::Expr* getter = nullptr;
        if (pd && !pd->isIndexer) {
            if (pd->bodyKind == ast::PropertyBodyKind::Expression)
                getter = pd->exprBody.get();
            else if (pd->bodyKind == ast::PropertyBodyKind::Block) {
                for (const auto& acc : pd->accessors) {
                    if (!acc.isSet &&
                        acc.bodyKind ==
                            ast::PropertyAccessorBodyKind::Expression) {
                        getter = acc.exprBody.get();
                        break;
                    }
                    // fix #2704 / §23.3 / §28.9: the
                    // STATEMENT-BODIED block-getter twin — a body
                    // that is exactly one `return <producer>;`
                    // hands the caller the producer's single +1
                    // reference unchanged (the getter's return
                    // contract is +0, currentReturnTypeNode_ stays
                    // null per #2694, so emitReturn does not mint
                    // — the producer's +1 flows straight through
                    // to the read site at LlvmBackend_Exprs.cpp
                    // ~5455, the blockGetterOf path). Pre-fix this
                    // arm never fired: `computedGetterOf` returns
                    // null for a statement body, the read site
                    // handed the call result back as a borrow, and
                    // every read leaked (LSan: 771 B / 40 alloc
                    // over 20 reads — the issue's repro). Inline
                    // the predicate here because `blockGetterOf`
                    // is non-const and this recognizer is `const`
                    // — the single-statement gate is deliberately
                    // narrow: a body with intermediate locals or
                    // branches can still produce a borrow at any
                    // single point we don't statically know, so it
                    // is conservatively left for the borrow path
                    // (no leak there, no double-release either —
                    // the getter returns a borrow and the caller
                    // handles it as one). Lockstep with #2694's
                    // +0 read-face contract: a borrow-bodied
                    // getter classifies as false here and the
                    // call site retains at bind / releases at
                    // scope end as today.
                    // fix #5321 / §23.3 / §28.9: extend to also
                    // handle MULTI-STATEMENT block getters where
                    // ALL return statements return +1 string
                    // producers. In that case, every path through
                    // the getter hands back +1 (not a borrow), so
                    // the getter as a whole is a producer. (When
                    // not all returns are producers, conservatively
                    // stay in the borrow path.) — SUPERSEDED IN ITS
                    // NEGATIVE HALF by #6449 below; see that comment
                    // for why the "conservative borrow path" was
                    // not conservative but leaking.
                    if (!acc.isSet &&
                        acc.bodyKind ==
                            ast::PropertyAccessorBodyKind::Block &&
                        !acc.stmts.empty()) {
                        // fix #6449 (§23.3 / §28.9, v0.338): a STANDALONE
                        // block-bodied `string` getter is a +1 producer
                        // UNCONDITIONALLY. Before this the classification was
                        // "EVERY return is a +1 producer" (#5321's arm), and a
                        // body MIXING a producer return with a borrow return
                        // fell to the borrow path — while the getter, emitted
                        // out-of-line by `ensurePropertyBlockGetter`, returned
                        // its body's value VERBATIM, so the producer edge's +1
                        // escaped to nobody. MEASURED on #6449: `SUMMARY:
                        // AddressSanitizer: 8000 byte(s) leaked in 400
                        // allocation(s)` over 200 reads of a mixed getter,
                        // attributed to `bz$prop$Tag$get`, with the
                        // all-producer and all-borrow controls clean.
                        //
                        // "Sometimes +1, sometimes a borrow" is not an answer
                        // this predicate can return, so the answer cannot be
                        // decided by inspecting the body at all — the getter
                        // has to normalize first, and it does: the sibling arm
                        // in `lowerReturn` (LlvmBackend_Stmts.cpp) retains on
                        // every return edge of a standalone block getter that
                        // is not already a +1 producer, so EVERY exit hands
                        // back exactly +1. That is the same unconditional-`+1`
                        // contract `ensureVirtualStringGetterOwnershipThunk`
                        // (#4952, vtable/itable slots) and
                        // `emitExportedPropertyGetters` (#5342, cross-module
                        // `$propget` stubs) already assert just above, and the
                        // two halves of this pair are not separable: the mint
                        // without this classification inflates, the
                        // classification without the mint is a
                        // use-after-free. The all-producer arm's own comment
                        // records the residue this closes.
                        //
                        // #5321's `return`-walk over the accessor body is GONE,
                        // not merely unread: "which returns are producers" is no
                        // longer a question this predicate asks, and the walk
                        // ran on every classification of a block-bodied
                        // property read. Its shape coverage (if/elif/else, while,
                        // for, do-end, try/catch/finally, case) remains correct
                        // as a description of where a `return` can hide — the
                        // mint arm in `lowerReturn` fires on each of them the
                        // same way, because it keys on the return EDGE and not
                        // on which construct holds it.
                        getter = reinterpret_cast<const ast::Expr*>(1);  // sentinel: non-null, never dereferenced
                        break;
                    }
                }
            }
        }
        return getter;
    };
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(init)) {
        sema::Symbol* sym = ctx_.exprSymbol(*ma);
        if (auto* ps = dynamic_cast<sema::PropertySymbol*>(sym)) {
            if (!ps->isIndexer) {
                const sema::TypeRef* ty = ctx_.exprType(*init);
                // fix #10459 (§14.1 / §28.3, v0.361): a read
                // typed `U` inside a specialized body (`FP<U>(b: B<U>): U =>
                // b.PA;` at `U = string`) is a `string` read too.
                if (stringUnderActiveSubst(ty)) {
                    // fix #4952 (§4.6 / §28.3 / §28.9, v0.307): a
                    // DYNAMICALLY DISPATCHED property read — `ps` (the
                    // symbol this MemberAccessExpr resolved to) has a
                    // vtable slot (a virtual class property, read through
                    // any static type at or above the introducing class) or
                    // an itable slot (an interface property, read through
                    // an interface-typed receiver) — is a +1 producer
                    // UNCONDITIONALLY, exactly like isUserMethodStringReturnCall's
                    // treatment of a virtual/interface METHOD call. `ps`
                    // here is the STATIC (declaring interface/base) symbol,
                    // which may have no body at all (an interface) or a
                    // DIFFERENT body than whatever concrete override the
                    // vtable/itable slot actually resolves to at runtime —
                    // so, unlike the non-virtual case just below, this
                    // cannot be decided by inspecting `ps->decl`'s own body.
                    // Soundness of returning `true` here relies on
                    // ensureVirtualStringGetterOwnershipThunk (installed at
                    // every vtable/itable slot-fill site) guaranteeing every
                    // possible override this slot could resolve to hands
                    // back a normalized +1, regardless of that override's
                    // own body shape (producer or borrow).
                    //
                    // EXCEPT `base.P` (§12.3): that spelling explicitly
                    // requests the NON-virtual base implementation, and
                    // lowerVirtualPropertyGet itself bypasses dispatch for it
                    // (`tid->name == "base"` -> `return nullptr`) — the read
                    // is lowered by INLINING `ps`'s own body (below), not
                    // through the thunked slot, so it must keep using that
                    // body-inspection classification instead.
                    bool isBaseTarget = false;
                    if (ma->target) {
                        if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                                ma->target.get()))
                            isBaseTarget = tid->name == "base";
                    }
                    bool dynamicSlot =
                        !isBaseTarget &&
                        (propGetSlot_.count(ps) || ifacePropertyGetIndex_.count(ps));
                    // fix #4952 sibling (§14.2 record-conforms-to-interface /
                    // §9.4, v0.307): lowerVirtualPropertyGet's record-
                    // devirtualization branch (LlvmBackend_Exprs.cpp) redirects
                    // an interface property read whose receiver's STATIC type
                    // is a bare, unresolved generic type parameter to the
                    // RECORD's own concrete accessor when the ACTIVE
                    // substitution binds that parameter to a Record — fully
                    // INLINING that body, bypassing the itable slot (and this
                    // fix's thunk) entirely, exactly like `base.P` above. Mirror
                    // that condition (verbatim) here: when it holds, redirect
                    // the CLASSIFICATION to the record's own property + its own
                    // body (reusing the SAME inline body-inspection block below
                    // a non-virtual read already uses) instead of the
                    // unconditional-true fast path. `classPropertyByName`
                    // cannot be called here (non-const; this function is
                    // `const`), so its (non-static, non-indexer, most-derived)
                    // lookup is duplicated inline via the const `baseClassOf`.
                    if (dynamicSlot && ifacePropertyGetIndex_.count(ps) &&
                        ma->target) {
                        const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
                        const sema::TypeRef* concrete = recvTy;
                        if (recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
                            !recvTy->declaration && recvTy->astNode &&
                            recvTy->astNode->name &&
                            recvTy->astNode->name->parts.size() == 1) {
                            auto sit = substSemaFind(recvTy);
                            if (sit != subst_.semaTypes().end() && sit->second)
                                concrete = sit->second;
                        }
                        if (concrete && concrete->declaration &&
                            concrete->declaration->kind ==
                                ast::TypeDeclKind::Record) {
                            dynamicSlot = false;
                            sema::PropertySymbol* recordImpl = nullptr;
                            for (const sema::TypeSymbol* t = concrete->declaration;
                                 t && !recordImpl; t = symbol_queries::baseClassOf(t)) {
                                for (sema::Symbol* m : t->members) {
                                    auto* mps =
                                        dynamic_cast<sema::PropertySymbol*>(m);
                                    if (!mps || mps->isIndexer ||
                                        mps->name != ps->name)
                                        continue;
                                    bool isStatic = false;
                                    for (auto mod : mps->modifiers)
                                        if (mod == "static") {
                                            isStatic = true;
                                            break;
                                        }
                                    if (!isStatic) { recordImpl = mps; break; }
                                }
                            }
                            // Redirect `ps` to the record's own property so the
                            // body-inspection block below asks about the body
                            // that ACTUALLY runs. `recordImpl` is null for a
                            // POSITIONAL record field (#815 — a FieldSymbol,
                            // not a PropertySymbol): that read is a struct-GEP
                            // +load, inherently a borrow, so leaving `ps`
                            // pointing at the interface symbol (whose `pd`
                            // lookup below finds no body either) reaches the
                            // same correct `false` by the existing fallthrough.
                            if (recordImpl) ps = recordImpl;
                        }
                    }
                    // fix #5290 (§18.5 / §28.9, v0.313): the dynamic-slot
                    // fast path relies on ensureVirtualStringGetterOwnershipThunk
                    // normalizing every override to +1, and that thunk is
                    // installed for a NON-nullable `string` getter only. A
                    // `string?` dynamic read keeps the borrow classification
                    // (its override's ownership is not known here). A
                    // `string?` read of an INLINED getter body is classified
                    // by that body below, exactly like the `string` one:
                    // lowerPropertyRead hands back the body's own value, so a
                    // fresh body (`=> "w" + …`) is a +1 the consumer must
                    // discharge and a slot body (`=> _f`) stays a borrow.
                    if (dynamicSlot) return true;  // fix #5320: thunk now installed for string? too
                    // fix #5342 (§2.5 "library import" / §23.2 "deferred
                    // visibility" / §14.1 "owner substitution" / §28.9
                    // "fresh-class disposal", v0.313): the CROSS-MODULE
                    // `$propget` stub is the third dispatch site, and this is
                    // the importer-side half of the pair its exporter-side half
                    // (emitExportedPropertyGetters, same commit) establishes.
                    // A read that lowers through one of those stubs cannot be
                    // classified by inspecting a body — the imported
                    // PropertySymbol has no ast::PropertyDecl at all — but it
                    // no longer has to be: the stub now normalizes its
                    // hand-back to a guaranteed +1 for a `string` AND a
                    // `string?` return, so "always +1, consumer always
                    // discharges" is the same sound contract the
                    // `dynamicSlot` line above asserts for a vtable/itable
                    // slot. This is why the NULLABLE spelling is admitted here
                    // while `dynamicSlot` (one line up) still declines it:
                    // there the thunk is not installed for a nullable return
                    // and the override body is genuinely uninspectable; here
                    // the exporter — which does hold the body — installed the
                    // normalization unconditionally for this exact signature.
                    //
                    // Reached only after `dynamicSlot` returned, so a VIRTUAL
                    // imported property (whose map entry is the already-
                    // normalized vtable-slot forwarder) is answered by that arm
                    // instead. `importedPropGetterDirectFns_` is the `base.P`
                    // spelling (§12.3), which bypasses dispatch and calls this
                    // same `$propget` symbol directly, so it needs the same
                    // answer. Both maps are populated ONLY from
                    // ctx_.importedSymbols() (declareImportedPropertyGetters),
                    // so a LOCAL property read — which is inlined and still
                    // classified by its own body — can never match here.
                    //
                    // The `isStaticProperty` gate is LOAD-BEARING and was added
                    // after measuring the regression it prevents.
                    // declareImportedPropertyGetters carries NO static gate of
                    // its own (unlike emitExportedPropertyGetters and
                    // declareImportedStaticPropertyGetters, which both gate on
                    // isStaticProperty), so a STATIC imported property DOES get
                    // an `importedPropGetterFns_` entry — pointing at a
                    // never-defined declaration of the INSTANCE mangling that
                    // nothing ever calls, because the read lowering checks
                    // `importedStaticPropGetterFns_` FIRST and dispatches to the
                    // STATIC stub instead (`importedStaticPropGetterFns_` in
                    // LlvmBackend_Exprs.cpp). That
                    // static stub is a DIFFERENT function with a DIFFERENT
                    // signature (no `this`) and is NOT normalized by this fix.
                    // Classifying such a read +1 therefore released a borrow
                    // the static stub never owned: measured on this lane as
                    // `xmod_static_property_2885.auto_and_reference_typed_static_
                    // properties` aborting with "fatal: refcount over-release
                    // (string)" (exit 134) on `SStr2885.Name += "!"`, where
                    // `get => _h.v` is a plain borrow. Gate on exactly the
                    // shape this fix normalized.
                    // fix #10459 (§23.2 / §28.3 clause 1 / §28.9, v0.361):
                    // the non-dynamic tail, through the ONE property-read
                    // helper the `?.` and bare-identifier spellings below
                    // also read. Two things changed with it:
                    //   * the LOCAL BODY is consulted BEFORE the imported
                    //     stub, as the read site consults it: an imported
                    //     GENERIC class's property is lowered from its own
                    //     body in THIS module (inlined, or its standalone
                    //     block getter), never through the exporter's erased
                    //     `$propget` stub, so classifying it by the stub's +1
                    //     released a borrow (`PA: E => _v` over an imported
                    //     `B<string>` aborted with a refcount over-release);
                    //   * an inlined body is classified under the RECEIVER's
                    //     instantiation, the one it is lowered under (`PB: T
                    //     => this.Get();` over `B<string>` yields the +1 `Get`
                    //     minted; read at the unsubstituted `T` it looked
                    //     like a borrow and every reader retained a second
                    //     reference).
                    if (directPropertyReadIsPlusOneString(
                            ps, ma->target.get(),
                            /*mayReadThroughImportedStub=*/true))
                        return true;
                }
            }
        }
    }
    // fix #5290 / #5291 (§7.5 / §18.5 / §28.9, v0.313): the null-conditional
    // twin, `q?.W`. Its lowering (lowerExprInner's NullCondMemberExpr property
    // arm) inlines a NON-virtual computed / block getter in the non-null arm
    // and joins it with null, so the result carries exactly what that body
    // carries: +1 for a producer body, a borrow for a slot body (`?.` over an
    // auto-property is a plain storage read, a borrow). Mirrors that arm's
    // gate (non-indexer, no vtable / itable slot, an inlinable getter); a
    // virtual `?.` read keeps the borrow classification.
    if (auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(init)) {
        auto* ps = dynamic_cast<sema::PropertySymbol*>(ctx_.exprSymbol(*nm));
        // fix #10459 (§7.5 / §23.2 / §28.9, v0.361): a `?.` read that
        // dispatches through a vtable / itable SLOT (the conditions the
        // null-conditional lowering tests) reads the slot's +1, as the `.`
        // spelling of the same read does. It was classified a borrow, so a
        // slot holding +1 leaked one string per `q?.P` (MEASURED on r30-c1:
        // 7290 B in 400 allocations over 200 reads of a `virtual` `string`
        // property, and the same over a `virtual` `string?` one, whose slot
        // every slot-fill site fills with +1 as well).
        if (ps && !ps->isIndexer &&
            (propGetSlot_.count(ps) || ifacePropertyGetIndex_.count(ps))) {
            const bool viaIface =
                ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface;
            const bool dynamicSlot =
                viaIface ? (ifacePropertyGetIndex_.count(ps) != 0 &&
                            descArray_.count(ps->parent) != 0)
                         : propGetSlot_.count(ps) != 0;
            // SEAM-ACCESSOR: both-sources read - a LOCAL property's declared
            // type is its PropertyDecl's; an IMPORTED one has no decl and
            // takes the loader's `importedMemberType` side table.
            auto* spd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
            const sema::TypeRef* declTy =
                spd ? (spd->type ? ctx_.resolvedType(*spd->type) : nullptr)
                    : ctx_.importedMemberType(ps);
            // The declared type is judged under the RECEIVER's
            // instantiation (`IHas<string>.P` declared `T`): the read's own
            // type is always nullable here and cannot say.
            if (dynamicSlot && declTy &&
                classifiedUnderReceiverSubst(
                    nm->target.get(), ps->parent,
                    [&] { return stringUnderActiveSubst(declTy); }))
                return true;
        }
        if (ps && !ps->isIndexer && !propGetSlot_.count(ps) &&
            !ifacePropertyGetIndex_.count(ps)) {
            // fix #5342 (§2.5 / §23.2 / §14.1 / §28.9, v0.313): the `?.`
            // spelling of a cross-module property read calls the SAME
            // `$propget` stub the plain `.` spelling does (LlvmBackend_Exprs.cpp
            // ~L3162's null-conditional property arm), so it inherits the SAME
            // normalized +1 contract and must be classified the same way. It
            // needs this arm for soundness, not just for the leak: leaving it
            // on the borrow classification while the stub now retains a
            // borrow-bodied getter would leak one reference per `?.` read of
            // an imported borrow-bodied string property — turning a currently-
            // clean shape dirty. The declared-type test below answers null for
            // an imported property (no PropertyDecl, the #3152 SEAM-ACCESSOR
            // note), which is exactly why the check has to come FIRST here.
            //
            // fix #10459 (§7.5 / §23.2 / §28.3 clause 1, v0.361): `q?.P` is
            // `q.P` when `q` is non-null (§7.5), so it reads the SAME helper
            // the `.` spelling reads, on the read's type under the active
            // substitution. It used to test the DECLARED type for a spelled
            // `string`, which kept a `T`-typed getter over `B<string>` a
            // borrow whatever its body yields — sound only while no such
            // body ever yielded +1, i.e. never (`PB: T => this.Get();`).
            const sema::TypeRef* ity = ctx_.exprType(*nm);
            if (stringUnderActiveSubst(ity) &&
                directPropertyReadIsPlusOneString(
                    ps, nm->target.get(),
                    /*mayReadThroughImportedStub=*/true))
                return true;
        }
    }
    // fix #3961 / §30.3 / §30.5 (v0.295): `<task>.Result` on a Task<string> is
    // a +1 string producer — the producer's `return <string>;` (the async twin
    // of the sync return-escape mint at LlvmBackend_Stmts.cpp ~L2833) flows
    // its +1 through the task result slot to this read site, where the
    // consumer's `var f := <task>.Result` slot claims ownership and releases it
    // at scope end. The runtime does NOT retain a string when copying into the
    // task result buffer (bz_task_complete memcpy's the pointer — the
    // runtime's `bz_task_complete` — with no refcount change), so the read site
    // is the SOLE owner of the +1 after the producer exits — without this
    // recognition the bind-time retain adds an extra +1 the producer never
    // had, and the result string leaks at scope end (18500 B / 1000 iters per
    // the issue's repro, measured as bz$async$M.C$Make$Resume bz.malloc).
    // Gated on Task (not OwningTask — Pattern A disposer owns its T) and on a
    // non-nullable `string` generic arg; a `string?` Result has no producer
    // contract, so it stays on the existing borrow path. Gated on the read
    // going through the synchronously-blocked `bz_task_await_sync` path
    // (LlvmBackend_Exprs.cpp ~L4158, the one in-scope here) — the `await f()`
    // path (Pattern A, lowerAwait) goes through its own result-disposer
    // construction and is not changed by this arm. The CLASS-typed `T` arm
    // (intrinsic collection / owned class via patternAResultDisposerFor) is
    // deliberately untouched: those are disposed by bz_task_free's cascade
    // (#1503), and a +1-producer recognition here would double-dispose.
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(init)) {
        if (ma->member == "Result" && ma->target) {
            const sema::TypeRef* tt = ctx_.exprType(*ma->target);
            if (isTaskTypeName(tt) && tt->kind == sema::TypeRef::Kind::Named &&
                !tt->genericArgs.empty() && tt->genericArgs[0]) {
                const sema::TypeRef* tElem = tt->genericArgs[0];
                if (tElem && tElem->kind == sema::TypeRef::Kind::Primitive &&
                    tElem->primitive == sema::PrimitiveType::String &&
                    !tElem->nullable)
                    return true;
            }
        }
        // fix #5321 / §23.3 / §28.9: a string-returning PROPERTY READ
        // (MemberAccessExpr) where the getter is a block-bodied multi-statement
        // body and ALL return statements return +1 string producers. The
        // blockGetterOf path in LlvmBackend_Exprs.cpp checks
        // isPlusOneStringProducer on the MemberAccessExpr to decide whether
        // to arm the string refcount on the getter call result.
        auto* ps = dynamic_cast<sema::PropertySymbol*>(ctx_.exprSymbol(*ma));
        if (ps && !ps->isIndexer) {
            const sema::TypeRef* ty = ctx_.exprType(*ma);
            if (ty && ty->kind == sema::TypeRef::Kind::Primitive &&
                ty->primitive == sema::PrimitiveType::String) {
                const ast::Expr* getter = inlinedGetterBody(ps);
                if (getter && isPlusOneStringProducer(getter)) return true;
            }
        }
    }
    // §30.3 / §28.9 (v0.362): `await <task>` over a `Task<string>` — the
    // AWAIT's twin of the `Result` arm above (#3961).
    //
    // The awaited task's result slot holds a reference of its OWN, given back
    // at that task's teardown (§30.3: "Reading `Result` on a completed
    // `Task<T>`" is repeatable; the slot's reference is the task's). So the
    // await must hold the value alive PAST the awaited task's teardown — the
    // await takes a reference of its OWN (bz_task_share_str_result), the
    // string twin of the function-value sharing read.
    //
    // And that reference is the CONSUMER's to take: the await yields a +1
    // producer, exactly as the `.Result` read does. Without the recognition
    // the consumer took the awaited value for a BORROW and retained on top of
    // the await's own reference, so the await's reference was stranded and
    // the awaited string leaked once per await (MEASURED, fix-forward of
    // #10771: an awaited `Task<string>` leaked 7290 B / 400 allocations over
    // 200 iterations).
    //
    // The gate is the awaited OPERAND's static type — a `Task<string>` (the
    // same test the `.Result` arm reads off the member's target), NOT the
    // await expression's own type: that is the RESULT's type, and a
    // `Task<string?>` result has no runtime-managed reference discipline this
    // arm is about (the nullable spelling stays on the borrow path, like the
    // `.Result` arm's own nullable exclusion).
    if (auto* un = dynamic_cast<const ast::UnaryExpr*>(init)) {
        if (un->op == "await" && un->operand) {
            const sema::TypeRef* tt = ctx_.exprType(*un->operand.get());
            if (isTaskTypeName(tt) && tt->kind == sema::TypeRef::Kind::Named &&
                !tt->genericArgs.empty() && tt->genericArgs[0]) {
                const sema::TypeRef* tElem = tt->genericArgs[0];
                if (tElem && tElem->kind == sema::TypeRef::Kind::Primitive &&
                    tElem->primitive == sema::PrimitiveType::String &&
                    !tElem->nullable)
                    return true;
            }
        }
    }
    // fix #4546 / stdlib §4.17 / §28.6 / §28.9 (v0.306): `SortedDictionary<K,
    // V>.FirstKey` / `.LastKey`, K = string, are +1 string producers. BOTH
    // codegen sites for these two ordering properties — the PROPERTY-syntax
    // bare MemberAccessExpr (LlvmBackend_Exprs.cpp's `isSortedDictMember` arm)
    // and the CALL-syntax CallExpr (LlvmBackend_Calls.cpp's
    // `tryLowerCollectionInstanceCall` `isDict` block, the `bz_dict_min_key_str`
    // / `bz_dict_max_key_str` arm) — build a fresh heap `bz_string` from the
    // runtime's malloc'd key-copy bytes and call `initStringRc(strObj)`,
    // minting rc := 1 exactly like every other +1 producer this function
    // recognizes (interpolation/range-slice/ToString/string.Join/…). Neither
    // site discharges that +1: before this recognition, every read of either
    // property was classified as a BORROW, so a consumer (a bound `var`, a
    // `Console.WriteLine` argument, a concatenation operand) retained on top
    // of the mint (rc 1→2) and released only its own retain at scope end
    // (rc 2→1) — the producer's original +1, and the malloc'd key buffer it
    // wraps, never freed. Loop-amplified (the issue's own repro, 50
    // iterations reading both properties): 3500 B / 200 allocations, LSan-
    // confirmed unbounded in a loop.
    //
    // §28.6 (*Leak prevention*) holds an accessor read face to lend-only — "a
    // getter may not return a fresh owned value" — so a property getter that
    // mints must have its mint discharged by the caller side, not silently
    // dropped; stdlib §4.17 types both properties as `K`, and for `K = string`
    // — a runtime-managed type, §28.9 — the caller-side discharge IS this
    // function's ordinary +1-producer contract (transfer into a bound local,
    // release at the escape-walked scope end / consuming-expression's end —
    // the same #3703 / #429 mechanism every other producer here uses).
    // Recognizing the read here, rather than patching each consumer site
    // individually, routes both codegen sites through that single existing
    // discipline: `armStringLocalRefcount`/`collectStringReleaseEligible`
    // (a bound local transfers instead of double-retaining) and every other
    // `isPlusOneStringProducer`-gated consumer (WriteLine argument, `+`
    // operand, call argument, …) pick the recognition up for free.
    //
    // Gated on the receiver being `SortedDictionary<K, V>` with K a
    // non-nullable `string` (`genericArgs[0]`) — the ONLY key type these two
    // runtime entry points are used for (`bz_dict_min_key_gen` /
    // `bz_dict_max_key_gen` return the key value directly for a non-string,
    // §4.17-eligible key — no heap string is minted there, so there is
    // nothing for this recognizer to catch, and it must not fire: recognizing
    // a non-string-producing shape as a string +1 producer would misclassify
    // an unrelated value as owning a string reference it never had).
    auto isSortedDictStringKeyOrdering = [this](const ast::Expr* target,
                                                std::string_view member) -> bool {
        if (!target || (member != "FirstKey" && member != "LastKey"))
            return false;
        const sema::TypeRef* tt = ctx_.exprType(*target);
        // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
        // (astNode-less, head in `importedName`) must match the same arm.
        if (!tt || tt->kind != sema::TypeRef::Kind::Named ||
            tt->headName() != "SortedDictionary")
            return false;
        if (tt->genericArgs.empty() || !tt->genericArgs[0]) return false;
        const sema::TypeRef* keyTy = tt->genericArgs[0];
        return keyTy->kind == sema::TypeRef::Kind::Primitive &&
               keyTy->primitive == sema::PrimitiveType::String &&
               !keyTy->nullable;
    };
    // PROPERTY syntax: `d.FirstKey` / `d.LastKey` (LlvmBackend_Exprs.cpp).
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(init)) {
        if (isSortedDictStringKeyOrdering(ma->target.get(), ma->member))
            return true;
    }
    // fix #8759 (§7.5, §28.9, stdlib §4.17, v0.359): the `?.` spelling
    // (`d?.FirstKey`) lowers through the NullCondMemberExpr arm to the SAME
    // `.` form read, so a non-null receiver yields the same fresh +1 string
    // (a bare null on the null path, which every release tolerates).
    if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(init)) {
        if (isSortedDictStringKeyOrdering(ncm->target.get(), ncm->member))
            return true;
    }
    // CALL syntax: `d.FirstKey()` / `d.LastKey()` (LlvmBackend_Calls.cpp).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->args.empty() && call->callee) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (isSortedDictStringKeyOrdering(ma->target.get(), ma->member))
                    return true;
            }
        }
    }
    // fix #5324 (§23.2 / §28.9, v0.313): a BARE identifier inside an instance
    // method that resolves to a computed `string` property was NOT handled by
    // isPlusOneStringProducer's MemberAccessExpr arm — that arm covers `k.P`
    // (explicit receiver) but not the bare `Fr` form where the receiver is
    // implicit `this`. A bare identifier `Fr` inside `BareFr()` resolves to
    // the property `Fr: string => "w" + _f` via the symbol table, but the
    // result is an IdentifierExpr, not a MemberAccessExpr — so the arm below
    // never fires. The getter body `"w" + _f` IS a +1 string producer
    // (recognized by the binary `+` arm), but without a dedicated IdentifierExpr
    // arm the whole expression is conservatively classified as a borrow. The
    // consumer (a `var x := Fr` local) retains it at bind (adding an extra +1)
    // and releases it at scope end (dropping only the consumer's retain) — the
    // producer's original +1 is never discharged, leaking 7490 B / 400 allocs
    // on 200 iterations.
    //
    // THE FIX. Added this IdentifierExpr arm that mirrors the MemberAccessExpr
    // arm's logic for a non-virtual, non-interface, non-imported string
    // property: extract the inlined getter body and, if that body is itself
    // a +1 string producer, admit the bare identifier read as a +1 producer
    // too. This allows the consumer to transfer the reference without an extra
    // retain, and the scope-end release correctly drops exactly one reference.
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(init)) {
        sema::Symbol* sym = ctx_.exprSymbol(*id);
        if (auto* ps = dynamic_cast<sema::PropertySymbol*>(sym)) {
            if (!ps->isIndexer) {
                bool isStatic = std::any_of(ps->modifiers.begin(),
                                            ps->modifiers.end(),
                                            [](const auto& m){ return m == "static"; });
                if (!isStatic) {
                    // fix #10459 (§23.2 / §28.3 clause 1 / §28.9, v0.361):
                    // the bare spelling is `this.P`, so it reads the SAME
                    // helper the `.` spelling reads (a null target is the
                    // implicit `this`: the body is classified under the
                    // substitution already in force). Two holes close with
                    // it: the read's type is judged under the active
                    // substitution (a `T`-typed getter inside `B<string>`),
                    // and a BLOCK getter is the +1 its standalone function
                    // mints at every `return` (#6449) — this arm classified
                    // a block by its single returned expression, so a bare
                    // read of `get => do return _v; end` retained on top of
                    // the getter's mint (MEASURED on r30-c1: 7290 B in 400
                    // allocations over 200 reads). The imported-stub arm is
                    // not consulted: this spelling never had it.
                    //
                    // A `virtual` property is read through its vtable SLOT
                    // in this spelling too, so it is the slot's +1, exactly
                    // as `this.P` is in the arm above: classified by the
                    // body of the symbol sema resolved (the BASE's `=> _v`),
                    // the read retained on top of the +1 every slot holds
                    // (MEASURED on r30-c1: 7290 B in 400 allocations over
                    // 200 bare reads of a `virtual` `string` property).
                    const sema::TypeRef* ty = ctx_.exprType(*id);
                    if (stringUnderActiveSubst(ty) &&
                        (propGetSlot_.count(ps) ||
                         directPropertyReadIsPlusOneString(
                             ps, /*target=*/nullptr,
                             /*mayReadThroughImportedStub=*/false)))
                        return true;
                }
            }
        }
    }
    // fix #6395 (§28.9 *Runtime-managed types*, §28.3 *Local variables,
    // ownership, and borrows*, stdlib §5 `.Aggregate`, v0.338): a LINQ
    // `.Aggregate(seed, fold)` whose ACCUMULATOR is a `string` is a single +1
    // producer — the same shape every ToString/string.Join/range-slice arm above
    // recognizes.
    //
    // WHY IT IS A PRODUCER, which the ToString-family arms each argue for their
    // own lowering: this codegen OWNS the fold. `tryLowerCollectionInstanceCall`'s
    // `.Aggregate` arm (LlvmBackend_Calls.cpp) lowers the loop itself and calls the
    // fold through a `FunctionType` value; for a NON-NULLABLE `string` accumulator
    // the closure's `ReturnStmt` / expression-body lowering mints the return by
    // retaining (§28.3's classification of an announced return as a transfer to the
    // caller), so the value the loop stores into `accSlot` is a fresh reference on
    // EVERY step — including when the body is the identity `lambda(a, b) => a`,
    // which returns its accumulator parameter. The companion change in the same
    // commit releases each of those superseded references, so the ONE the arm
    // returns is a single +1 that the consumer must adopt rather than add to.
    //
    // MEASURED, and the measurement is what distinguishes this residue from the
    // one the per-step release already took. With that release in place and THIS
    // arm absent, over 101 iterations of a bound receiver:
    //
    //   0 elements   0 allocs      <- no fold step, nothing minted
    //   1 element  200 allocs
    //   2 elements 200 allocs
    //   3 elements 200 allocs      (3500 / 3700 / 3900 B — the byte count tracks
    //                                the longer results, the COUNT does not)
    //
    // An allocation count INDEPENDENT of the element count is not an intermediate
    // the loop dropped: those scale with the source. It is the value the arm
    // returns, leaking once per EVALUATION because every consumer classified it a
    // BORROW, so the consumer's scope-end release dropped only its own share and
    // the fold's mint survived. Recognizing the arm clears all 200. Before either
    // half the same program measured 402 on a bound receiver and 604 unbound —
    // the 202-allocation difference is the receiver portion, and the residue
    // common to both is what identifies it as the fold's own output.
    //
    // Gated on the SEED's type, not the element's: the SEED establishes the
    // accumulator's type (the fold's `TAccum`), and it is the accumulator slot
    // that carries a reference. An `int` / `decimal` / class accumulator takes
    // neither slot nor release in the lowering and is correctly not recognized
    // here.
    //
    // A `string?` accumulator IS admitted here, and deliberately so — this arm is
    // the one that CLOSES the nullable axis, and the measurement is a 8-cell
    // toggle of the three #6395 sub-changes (`bezelc --sanitize=address`, 101
    // iterations, 6-element `Array<string>`, seed `"n"+"ull"`, identity fold
    // `lambda(x: string?, y: string): string? => x`):
    //
    //   prevSlot  seedSlot  THIS arm     result
    //     –          –         –          3737 B / 202 allocs  (the residue)
    //     –          –         ✓          CLEAN                <-- this arm alone
    //     –          ✓         –/✓        heap-use-after-free
    //     ✓          –         –/✓        over-release, exit 134
    //     ✓          ✓         –/✓        over-release, exit 134
    //
    // Since fix #8167 (§28.3 / §28.9, v0.355) a `string?`-returning lambda
    // mints +1 on return exactly as a `string`-returning one does (both body
    // forms: LlvmBackend_Exprs2.cpp and LlvmBackend_Stmts.cpp's ReturnStmt
    // arm), so the fold hands back a fresh reference on every step and the
    // loop (LlvmBackend_Calls.cpp) releases each superseded one. Before that
    // fix the nullable fold returned its input unchanged, the loop owned
    // nothing, and the loop abstained from the per-step and seed releases;
    // the recognition below was then the only thing closing the nullable
    // residue. Both halves now follow the same mint, for both nullabilities.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        if (call->callee && call->args.size() == 2 && call->args[0].value) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
                if (ma->member == "Aggregate" && !expr_queries::calleeResolvedBySema(*call, ctx_)) {
                    const sema::TypeRef* seedTy =
                        ctx_.exprType(*call->args[0].value);
                    if (seedTy && seedTy->kind == sema::TypeRef::Kind::Primitive &&
                        seedTy->primitive == sema::PrimitiveType::String)
                        return true;  // the fold's return path mints rc=1
                }
            }
        }
    }
    return false;
}

// fix #5849 (§8.5 / §28.3 / §28.9): is `expr` a CG27c ToString() call on a
// NUMERIC or CHAR primitive — emitPrimitiveToString — or on a nullable
// primitive whose non-null branch calls emitPrimitiveToString — emitValueToString
// produces a phi of [heap-str, literal]? Both allocate a fresh heap string with
// rc := 1 that must be released in a bare expression statement. The same shape
// is already recognized by isPlusOneStringProducer (lines ~24936-24950); this
// helper exposes it for the ExpressionStmt bare-expression release.
bool Emitter::isPrimitiveToStringCG27c(const ast::Expr* expr) const {
    if (!expr) return false;
    auto* call = dynamic_cast<const ast::CallExpr*>(expr);
    if (!call || !call->args.empty() || !call->callee) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || ma->member != "ToString" || !ma->target) return false;
    auto* tt = ctx_.exprType(*ma->target);
    if (!tt || tt->kind != sema::TypeRef::Kind::Primitive) return false;
    using P = sema::PrimitiveType;
    switch (tt->primitive) {
        case P::Int: case P::Long: case P::Short:
        case P::Byte: case P::SByte: case P::UInt:
        case P::ULong: case P::UShort:
        case P::Float: case P::Double: case P::Decimal:
        case P::Char:
            return true;  // emitPrimitiveToString → rc=1 heap string
        case P::Object: case P::String: case P::Bool:
            return false;  // not CG27c
        default:
            return false;
    }
    // Note: nullable primitives (int?, etc.) also reach emitValueToString, which
    // produces a phi of [heap-str, literal]. The phi itself is the value to
    // release — bz_string_release is sentinel-safe so the literal branch no-ops.
    // We could detect nullable primitives here too, but the CG27c check above
    // is sufficient: a non-nullable int.ToString() is the canonical bare-expr
    // leak. The nullable case is handled by the phi release implicitly.
}


// fix #10459 (§28.3 *Bare-type-parameter returns* clauses 1-3, §23.2, §23.4,
// §28.9, v0.361): THE READ-FACE RULE, in one place.
//
// A read face is a method call, a property read or an indexer read. Its
// result type is judged ONCE, under the substitution of the DECLARATION that
// produces the value (the callee's own, composed substitution): a concrete
// `string`, or a bare type parameter that substitution binds to `string`
// (`stringUnderActiveSubst`). When that judgement says `string`:
//
//   * a face that crosses a FUNCTION BOUNDARY — a standalone or specialized
//     method body, a standalone block getter, a vtable / itable slot, an
//     exported accessor stub — hands back exactly +1, at every exit;
//   * an INLINED expression-bodied accessor hands back its body's own value,
//     and that body is classified by this same classifier under the
//     RECEIVER's substitution (the one the read site installs to inline it).
//
// The callee side evaluates the judgement on its DECLARED result type while
// its own substitution is active (the bodies below it are lowered under that
// substitution, so it is the one in force); the caller side evaluates it on
// the READ's expression type, which sema wrote in the caller's terms and the
// caller's active substitution resolves. The two agree because every
// substitution a call site installs is COMPOSED through the caller's (the
// extension-block arm of `lowerCallDispatch` and its `?.` twin were the two
// that were not; see there).
//
// No member SHAPE is consulted. The two refuted attempts kept a list (own
// parameter, enclosing type's parameter, extension block's parameter, an
// imported interface's parameter, a single-`return` indexer body) and each
// list had a hole: a delegating extension member, a generic caller, a
// multi-exit block indexer, an app-local read of an imported generic
// property. What is left is the declaration (is the declared result a bare
// type parameter, and not `owned`?) and the substitution.

// The getter body a PROPERTY read is lowered through, as the read sites pick
// it: the expression body, or the block sentinel (a block getter is a CALL
// of the standalone getter, which mints +1 at every `return`, #6449).
static const ast::Expr* const kBlockGetterSentinel10459 =
    reinterpret_cast<const ast::Expr*>(1);

static const ast::Expr* propertyGetterBodyForRead(
        const sema::PropertySymbol* ps) {
    // SEAM-DEBT: #5324 the accessor's body kind lives on ast::PropertyDecl
    // and has no TypeSymbol accessor; this is the read `inlinedGetterBody`
    // made.
    auto* pd = ps ? dynamic_cast<const ast::PropertyDecl*>(ps->decl) : nullptr;
    if (!pd || pd->isIndexer) return nullptr;
    if (pd->bodyKind == ast::PropertyBodyKind::Expression)
        return pd->exprBody.get();
    if (pd->bodyKind != ast::PropertyBodyKind::Block) return nullptr;
    for (const auto& acc : pd->accessors) {
        if (acc.isSet) continue;
        if (acc.bodyKind == ast::PropertyAccessorBodyKind::Expression)
            return acc.exprBody.get();
        if (acc.bodyKind == ast::PropertyAccessorBodyKind::Block &&
            !acc.stmts.empty())
            return kBlockGetterSentinel10459;
    }
    return nullptr;
}

// The INDEXER twin: `lowerIndexerGet` reads the first getter accessor, and a
// block accessor is a call of `ensureIndexerBlockGetter` whatever its length.
static const ast::Expr* indexerGetterBodyForRead(const ast::PropertyDecl* pd) {
    if (!pd || !pd->isIndexer) return nullptr;
    const ast::Expr* body = nullptr;
    if (pd->bodyKind == ast::PropertyBodyKind::Expression && pd->exprBody)
        body = pd->exprBody.get();
    for (const auto& acc : pd->accessors) {
        if (acc.isSet) continue;
        if (acc.bodyKind == ast::PropertyAccessorBodyKind::Block)
            body = kBlockGetterSentinel10459;
        else if (acc.exprBody)
            body = acc.exprBody.get();
        break;
    }
    return body;
}

// fix #10459: see the declaration in LlvmBackend_impl.hpp.
//
// fix-forward #10459 (§12, §14.1, §23.2, §28.3 *Bare-type-parameter returns*
// clause 1, v0.361): a SELF receiver — `this`, `base`, or the bare spelling's
// implicit `this` (a null `target`) — carries no expression type (sema types
// neither keyword), so `setupReceiverGenericSubst` had nothing to read and
// the body was classified under whatever substitution was in force. That is
// the body's own vocabulary only when the reader IS the declaring class. A
// reader in a DERIVED generic class (`class DG<X>: B<X>` reading B's
// `PA: T => this.Get()`) is lowered under `{X}`; the body's `this.Get()`
// is typed `T` there, `T` is unbound, and the read looked like a borrow —
// while the lowering of that same inlined body calls `B.Get` at `T = string`
// (the call site recovers the enclosing class and walks the inheritance
// clause, `computeAncestorGenericSubst`), which mints +1 under the read-face
// rule. Reader and lowering disagreed, and every reader retained on top of
// the callee's reference (MEASURED on the first commit of this fix: 7253 B
// in 398 allocations over 200 reads, for `this.PA`, bare `PA`, `base.PA`, a
// two-level `DG2<Y>: DG<Y>`, an `extension DG<X>` body and an app-local
// `DG<X>` over an imported `B<T>`; the base was clean).
//
// The receiver is therefore recovered the way the lowering recovers it:
//   1. inside a body this classifier has already entered, the receiver is
//      that body's owner (`classifiedBodyOwner_`) — the substitution in force
//      is in ITS vocabulary, so a nested `this.P` walks from it;
//   2. an extension body's `this` / `base` / chain is typed by the block's
//      head (`memberReadReceiverType`, the read site's own recovery);
//   3. a class body's `this` is the class of the method being lowered — the
//      same recovery, in the same order, as the method-call site's keyword
//      and bare-receiver arms (LlvmBackend_Calls2.cpp), seeded from the
//      substitution in force.
// A walk that cannot be completed installs nothing, as before.
// fix-forward #10459 (§14.1, §19.2, §20, §28.3 producers table, §28.9,
// v0.361): an `if` or `case` EXPRESSION typed by a bare type parameter the
// ACTIVE substitution binds to `string` (`(if k > 0 then b.Get() else h.S)`
// in `F<U>` at `U = string`) is the `string` arm-meet.
//
// §28.3's producers table makes the result the arm-meet of the branches,
// "discharged once", and §14.1 makes the specialized body the body with
// `string` written for `U` — so the merge must carry ONE ownership on
// whichever path ran, exactly as the spelled-`string` expression does
// (#1948 / #1934). The three places that implement that rule each keyed on
// the expression's SPELLED type and did not see this one:
//
//   * `lowerConditional` / `lowerCaseExpr` normalize every arm to +1 (a
//     producer arm keeps its reference, any other arm is retained);
//   * `isPlusOneStringProducer` reports the whole expression a +1 producer,
//     so the consumer transfers the merged reference;
//   * `StringEscapeWalker::isStringResultArmMeet` treats a tracked local read
//     as an arm as a BORROW (the arm retains it), so the local keeps its own
//     scope-end release.
//
// All three now ask this ONE predicate, so they cannot disagree. Before the
// #10459 read face every arm of such an expression was a borrow inside a
// specialized body (a `U`-typed call result took no reference there), so a
// merge with no single ownership could not arise; with it, a producer arm's
// reference was stranded (MEASURED on 196c5853d: `var q := (if k > 0 then
// b.Get() else h.S);` leaks 7255 B in 398 allocations over 200 calls, and a
// tracked `U` local read as an arm — `var q := b.Get(); return (if k > 5
// then q else b.Get());` — leaks 7290 B in 400; both clean on r30-c1).
bool Emitter::typeParamStringArmMeet(const ast::Expr& e) const {
    return isTypeParamBoundToString(ctx_.exprType(e));
}

// fix-forward #10459: see the declaration in LlvmBackend_impl.hpp.
Emitter::BodyMapsOwner Emitter::loweredBodyMapsOwner() {
    BodyMapsOwner o;
    if (!thisReceiverFrames_.empty() &&
        thisReceiverFrames_.back().fn == currentFn_) {
        const ThisReceiverFrame& f = thisReceiverFrames_.back();
        if (f.type) {
            o.type = f.type;
        } else if (f.direct) {
            // An inlined generic EXTENSION method: its block's head, closed
            // through the active binding where that binding is closed.
            const sema::TypeRef* head = extensionReceiverHead();
            o.ref = head ? head : f.direct;
        }
        return o;
    }
    const ThisReceiverOwner owner = thisReceiverOwner();
    if (owner.methodClass) {
        o.type = owner.methodClass;
        return o;
    }
    if (currentFn_) {
        auto lit = lambdaFnEnclosingType_.find(currentFn_);
        if (lit != lambdaFnEnclosingType_.end() && lit->second) {
            o.type = lit->second;
            return o;
        }
    }
    // A generic extension block's own (block-bodied) member: `this` is typed
    // by the block's head (§26.4 *Type-parameter binding*).
    if (const sema::TypeRef* head = extensionReceiverHead()) {
        o.ref = head;
        return o;
    }
    if (owner.type) o.type = owner.type;
    else o.ref = owner.direct;
    return o;
}

// fix-forward #10459: see the declaration in LlvmBackend_impl.hpp.
const sema::TypeSymbol* Emitter::selfSubstOwner() const {
    if (thisReceiverFrames_.empty()) return nullptr;
    const ThisReceiverFrame& f = thisReceiverFrames_.back();
    return (f.fn == currentFn_ && f.substIsOwn) ? f.type : nullptr;
}

// fix-forward #10459: see `ComputedGetterInlineScope` in LlvmBackend_impl.hpp.
Emitter::ComputedGetterInlineScope::SelfReceiverSubst::SelfReceiverSubst(
        Emitter& e, const sema::PropertySymbol* ps)
    : e_(e) {
    if (!ps || !ps->parent || sema::genericParamCount(ps->parent) == 0) return;
    const sema::TypeSymbol* const parent = ps->parent;
    const BodyMapsOwner reader = e_.loweredBodyMapsOwner();
    std::unordered_map<std::string_view, llvm::Type*> sub;
    std::unordered_map<std::string_view, const sema::TypeRef*> subSema;
    bool have = false;
    if (reader.type) {
        // The reading body is `parent`'s own: its substitution already is
        // the getter's. Otherwise the declaring class's instantiation is
        // the one the reading class's inheritance clauses name (§14.1).
        if (reader.type == parent) return;
        sema::TypeRef synth;
        synth.kind = sema::TypeRef::Kind::Named;
        synth.declaration = const_cast<sema::TypeSymbol*>(reader.type);
        have = e_.computeAncestorGenericSubst(&synth, parent, sub, subSema);
    } else if (reader.ref &&
               reader.ref->kind == sema::TypeRef::Kind::Named &&
               reader.ref->declaration) {
        // An extension body binds its HEAD's arguments (§26.4
        // *Type-parameter binding*): positionally when the head is the
        // declaring class itself, through its inheritance otherwise.
        if (reader.ref->declaration != parent) {
            have = e_.computeAncestorGenericSubst(reader.ref, parent, sub,
                                                  subSema);
        } else {
            const std::vector<std::string_view> gpNames =
                sema::genericParamNames(parent);
            if (!gpNames.empty() &&
                gpNames.size() == reader.ref->genericArgs.size()) {
                for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
                    const sema::TypeRef* arg = reader.ref->genericArgs[gi];
                    sub[gpNames[gi]] = e_.lowerTypeRef(arg);
                    subSema[gpNames[gi]] = e_.resolveTypeParamRef(arg);
                }
                have = true;
            }
        }
    }
    if (!have) return;
    savedSubst_ = std::move(e_.subst_.unscopedWrite().llvmTypes);
    savedSemaTy_ = std::move(e_.subst_.unscopedWrite().semaTypes);
    e_.subst_.unscopedWrite().llvmTypes = std::move(sub);
    e_.subst_.unscopedWrite().semaTypes = std::move(subSema);
    installed_ = true;
}

Emitter::ComputedGetterInlineScope::SelfReceiverSubst::~SelfReceiverSubst() {
    if (!installed_) return;
    e_.subst_.unscopedWrite().llvmTypes = std::move(savedSubst_);
    e_.subst_.unscopedWrite().semaTypes = std::move(savedSemaTy_);
}

bool Emitter::isPlusOneStringProducerUnder(
        const ast::Expr* e,
        const std::unordered_map<std::string_view, llvm::Type*>& subst,
        const std::unordered_map<std::string_view, const sema::TypeRef*>&
            semaTy) {
    if (!e) return false;
    auto savedSubst = std::move(subst_.unscopedWrite().llvmTypes);
    auto savedSemaTy = std::move(subst_.unscopedWrite().semaTypes);
    subst_.unscopedWrite().llvmTypes = subst;
    subst_.unscopedWrite().semaTypes = semaTy;
    const bool r = isPlusOneStringProducer(e);
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
    return r;
}

bool Emitter::classifiedUnderReceiverSubst(
        const ast::Expr* target, const sema::TypeSymbol* parent,
        const std::function<bool()>& classify) const {
    if (!parent) return classify();
    auto* self = const_cast<Emitter*>(this);
    const sema::TypeSymbol* const outerOwner = classifiedBodyOwner_;
    SavedReceiverSubst saved;
    if (target && ctx_.exprType(*target)) {
        saved = self->setupReceiverGenericSubst(target, parent);
    } else {
        saved.subst = subst_.llvmTypes();
        saved.semaTy = subst_.semaTypes();
        auto* kw = dynamic_cast<const ast::IdentifierExpr*>(target);
        const bool selfRecv =
            !target || (kw && (kw->name == "this" || kw->name == "base"));
        std::unordered_map<std::string_view, llvm::Type*> sub;
        std::unordered_map<std::string_view, const sema::TypeRef*> subSema;
        bool have = false;
        auto walkFrom = [&](const sema::TypeSymbol* owner) {
            if (!owner || owner == parent) return;
            sema::TypeRef synth;
            synth.kind = sema::TypeRef::Kind::Named;
            synth.declaration = const_cast<sema::TypeSymbol*>(owner);
            have = self->computeAncestorGenericSubst(&synth, parent, sub,
                                                     subSema);
        };
        const sema::TypeRef* recvTy = nullptr;
        if (selfRecv && outerOwner) {
            walkFrom(outerOwner);                                   // (1)
        } else if ((recvTy = target ? self->memberReadReceiverType(target)
                                    : self->extensionReceiverHead()) &&
                   recvTy->kind == sema::TypeRef::Kind::Named &&
                   recvTy->declaration) {                           // (2)
            if (recvTy->declaration != parent) {
                have = self->computeAncestorGenericSubst(recvTy, parent, sub,
                                                         subSema);
            } else if (!recvTy->genericArgs.empty()) {
                const std::vector<std::string_view> gpNames =
                    sema::genericParamNames(parent);
                if (gpNames.size() == recvTy->genericArgs.size()) {
                    for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
                        const sema::TypeRef* arg = recvTy->genericArgs[gi];
                        sub[gpNames[gi]] = self->lowerTypeRef(arg);
                        subSema[gpNames[gi]] = self->resolveTypeParamRef(arg);
                    }
                    have = !gpNames.empty();
                }
            }
        } else if (selfRecv && sema::genericParamCount(parent) != 0) {  // (3)
            const sema::TypeSymbol* enclosing = nullptr;
            const ThisReceiverOwner owner = self->thisReceiverOwner();
            if (target) {
                enclosing = self->indexReceiverDecl(target);
                if (owner.methodClass && owner.methodClass != parent)
                    enclosing = owner.methodClass;
            } else if (currentFn_) {
                if (currentSpecMethodSymbol_ && currentSpecMethodSymbol_->parent)
                    enclosing = currentSpecMethodSymbol_->parent;
                if (!enclosing) {
                    auto lit = lambdaFnEnclosingType_.find(currentFn_);
                    if (lit != lambdaFnEnclosingType_.end())
                        enclosing = lit->second;
                }
                if (!enclosing)
                    for (const auto& [m2, fn] : methodFns_)
                        if (fn == currentFn_ && m2->parent) {
                            enclosing = m2->parent;
                            break;
                        }
                if (!enclosing)
                    if (auto* m = owningReturns_->methodOf(currentFn_))
                        enclosing = m->parent;
            }
            if (!enclosing) enclosing = owner.type;
            // An extension body over a NON-generic head (`extension DS` with
            // `DS: B<string>`): the head binds nothing, so recovery (2) has
            // no instantiation to offer, and `this` is the head's own class —
            // what `indexReceiverDecl(this)` answers for the nested call.
            if (!enclosing && owner.direct &&
                owner.direct->kind == sema::TypeRef::Kind::Named &&
                owner.direct->declaration && owner.direct->genericArgs.empty())
                enclosing = owner.direct->declaration;
            walkFrom(enclosing);
        }
        if (have) {
            self->subst_.unscopedWrite().llvmTypes = std::move(sub);
            self->subst_.unscopedWrite().semaTypes = std::move(subSema);
        }
    }
    // The body about to be classified is `parent`'s: once its parameters are
    // bound, the substitution in force is in its vocabulary.
    if (subst_.bindsParametersOf(parent)) classifiedBodyOwner_ = parent;
    const bool r = classify();
    classifiedBodyOwner_ = outerOwner;
    self->subst_.unscopedWrite().llvmTypes = std::move(saved.subst);
    self->subst_.unscopedWrite().semaTypes = std::move(saved.semaTy);
    return r;
}

// fix #10459: see the declaration in LlvmBackend_impl.hpp.
bool Emitter::directPropertyReadIsPlusOneString(
        const sema::PropertySymbol* ps, const ast::Expr* target,
        bool mayReadThroughImportedStub) const {
            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!ps || ps->isIndexer) return false;
    const ast::Expr* getter = propertyGetterBodyForRead(ps);
    if (!getter) {
        // No body in this module: an auto-property (a storage read, a
        // borrow) or an imported property read through the exporter's
        // `$propget` stub, which the exporter normalizes to +1. An imported
        // GENERIC class's field-backed property is not read through the stub
        // — the read site loads the instantiated slot directly — so it is a
        // borrow like any other storage read.
        if (!mayReadThroughImportedStub || isStaticProperty(ps)) return false;
        if (!importedPropGetterFns_.count(ps) &&
            !importedPropGetterDirectFns_.count(ps))
            return false;
        if (ps->parent && !ps->parent->genericParams.empty() &&
            fieldIndex_.count(ps))
            return false;
        return true;
    }
    if (getter == kBlockGetterSentinel10459) return true;
    return classifiedUnderReceiverSubst(
        target, ps->parent, [&] { return isPlusOneStringProducer(getter); });
}

// fix #10459: see the declaration in LlvmBackend_impl.hpp.
bool Emitter::slotGetterBodyYieldsPlusOneString(
        const sema::PropertySymbol* impl) const {
            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    auto* mutableImpl = const_cast<sema::PropertySymbol*>(impl);
    auto* self = const_cast<Emitter*>(this);
    const ast::Expr* getter = self->computedGetterOf(mutableImpl);
    if (!getter) {
        if (const ast::PropertyAccessor* blk = self->blockGetterOf(mutableImpl)) {
            if (blk->bodyKind == ast::PropertyAccessorBodyKind::Block &&
                blk->stmts.size() == 1) {
                if (auto* rs =
                        dynamic_cast<const ast::ReturnStmt*>(blk->stmts[0].get()))
                    if (rs->value) getter = rs->value.get();
            }
        }
    }
    return getter && isPlusOneStringProducer(getter);
}

// fix #10459: see the declaration in LlvmBackend_impl.hpp. Mirrors
// `lowerIndexerGet`'s path selection, branch for branch.
bool Emitter::userIndexerReadIsPlusOneString(const ast::IndexExpr& ix) const {
    LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!ix.target || ix.indices.empty() || !ix.indices[0].value) return false;
    auto* self = const_cast<Emitter*>(this);
    // The receiver recovery `indexAccessReceiverDecl` performs, minus its
    // diagnostic (a classifier must not report): a `base` receiver names the
    // class base (§12.3), and a keyword receiver whose type could not be
    // recovered falls back to sema's resolved indexer symbol (#2530).
    auto* tid = dynamic_cast<const ast::IdentifierExpr*>(ix.target.get());
    const bool viaBase = tid && tid->name == "base";
    const bool viaKeyword = tid && (tid->name == "this" || viaBase);
    const sema::TypeSymbol* recvDecl = self->indexReceiverDecl(ix.target.get());
    if (recvDecl && viaBase) {
        const sema::TypeSymbol* classBase = nullptr;
        for (const sema::TypeSymbol* b : recvDecl->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) { classBase = b; break; }
        recvDecl = classBase;
    }
    if (!recvDecl && viaKeyword)
        if (auto* sps = dynamic_cast<const sema::PropertySymbol*>(
                ctx_.exprSymbol(ix)))
            if (sps->isIndexer && sps->parent) recvDecl = sps->parent;
    if (!recvDecl) return false;
    const sema::PropertySymbol* ps = selectIndexer(recvDecl, ix);
    if (!ps || !ps->isIndexer || !ps->parent) return false;
    // The judgement. An indexer's function-boundary faces mint for a
    // `string` / `string?` result (`ensureIndexerGetterFn`,
    // `ensureIndexerBlockGetter`), as a property's standalone block getter
    // does (#6449). The getter decides that on the indexer's DECLARED type
    // under the receiver's instantiation, so the reader asks the same
    // question of the same declaration; the read expression's own type under
    // the reader's substitution is the second witness of the same fact, for a
    // receiver whose instantiation is not spelled on its expression (`base`).
    // SEAM-ACCESSOR: both-sources read - a LOCAL indexer's declared type is
    // its PropertyDecl's; an IMPORTED one has no decl, takes the loader's
    // `importedMemberType` side table, and is handled as imported below.
    auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
    const sema::TypeRef* declTy =
        pd ? (pd->type ? ctx_.resolvedType(*pd->type) : nullptr)
           : ctx_.importedMemberType(ps);
    const bool declaredString =
        declTy && classifiedUnderReceiverSubst(
                      ix.target.get(), ps->parent,
                      [&] { return stringUnderActiveSubst(declTy); });
    if (!declaredString && !stringUnderActiveSubst(ctx_.exprType(ix)))
        return false;
    const bool isInterface = recvDecl->kind == ast::TypeDeclKind::Interface;
    if (!pd && !isInterface) {
        // An IMPORTED indexer: the exporter's `$idxget` stub (it wraps the
        // exporter's `ensureIndexerGetterFn`, a function boundary).
        if (recvDecl->kind != ast::TypeDeclKind::Class &&
            recvDecl->kind != ast::TypeDeclKind::Record)
            return false;
        if (viaBase && isVirtualIndexer(ps) &&
            importedIndexerGetterDirectFns_.count(ps))
            return true;
        return importedIndexerGetterFns_.count(ps) != 0;
    }
    if (isInterface)                               // an itable slot
        return ifacePropertyGetIndex_.count(ps) != 0 &&
               descArray_.count(recvDecl) != 0;
    if (recvDecl->kind == ast::TypeDeclKind::Class && !viaBase &&
        propGetSlot_.count(ps))
        return true;                               // a vtable slot
    const ast::Expr* body = indexerGetterBodyForRead(pd);
    if (!body) return false;
    if (body == kBlockGetterSentinel10459) return true;   // a block getter call
    return classifiedUnderReceiverSubst(
        ix.target.get(), ps->parent,
        [&] { return isPlusOneStringProducer(body); });
}

// fix #10459: see the declaration in LlvmBackend_impl.hpp.
bool Emitter::bareTypeParamResultIsCopiedString(
        const sema::MethodSymbol* ms, const sema::TypeRef* resultTy) const {
    if (!ms || ms->isOperator) return false;
    const bool imported = ctx_.isImported(ms);
    // fix #11005: a declared `owned T` is not told apart here. This answers yes
    // at `string` alone, and there the substitution erases the marker: "the
    // substituted signature is the unmarked one" (§28.1 clause 3).
    const sema::TypeRef* declared =
        imported ? ctx_.importedReturnType(ms)
                 : sema::methodReturnResolvedType(*ms, ctx_);
    if (!isBareTypeParamRef(declared)) return false;
    return stringUnderActiveSubst(resultTy);
}


// #429 (RETURN-escape category) / §4.6 / §28.9: see the declaration in
// LlvmBackend_impl.hpp. Recognize a CallExpr whose resolved callee is a
// USER-DEFINED, LOCALLY-COMPILED MethodSymbol (backed by an ast::MethodDecl, not
// imported, not an operator) and whose declared return type is (non-nullable)
// `string`. Such a call goes through THIS module's ReturnStmt lowering, which
// mints exactly +1 for the returned string — so the caller owns that single
// reference. Builtin stdlib string methods (no resolved MethodSymbol — matched
// structurally in tryLowerStringMethod) are excluded. Cross-module imported
// methods are now recognized as +1 producers when they declare a non-nullable
// string return type: their ReturnStmt in the exporter module ran the same
// string-retain minting logic, so the caller receives exactly +1 and must
// release at scope end without an extra borrow-retain. (#694 residue-1 / §4.6
// / §28.9.)
bool Emitter::isUserMethodStringReturnCall(const ast::Expr* init,
                                            const sema::MethodSymbol* callee,
                                            const sema::TypeRef* resultTy) const {
    // fix #8255 / #11318 (§25 / §25.1 / §37.8, v0.377): the callee is read
    // through the ONE resolver (`sema::calleeMethodSymbol`), which
    // answers for a CALL and for a user OPERATOR alike — §25 makes an operator
    // a `public static` method, and the operator's own body mints the same +1
    // its ReturnStmt would (the arrow body's `currentReturnTypeNode_` is the
    // operator's declared return type, so the mint arm runs for it exactly as
    // it runs for a method's block body).
    //
    // Before this, the operator form had NO callee here at all: this
    // recognizer read `ctx_.exprSymbol(*call->callee)`, an operator use does
    // not have, and it refused an operator symbol outright. So a `string`
    // operator result was classified as a BORROW: the consumer retained on
    // top of the callee's +1 and released only its own, leaving the callee's
    // reference unreleased — one leaked string per evaluation (MEASURED:
    // `7290 byte(s) leaked in 400 allocation(s)` over 200 evaluations of
    // `var m := b - i;` with `operator -(a: Bag, n: int): string`, while the
    // same body as a static method was clean).
    //
    // The CALLER-SIDE half is asked with the callee the caller already HOLDS
    // (the §25.1 compound-assignment path resolved the operator itself), so
    // the SAME rule answers there and there is no second copy of it.
    if (!callee) callee = sema::calleeMethodSymbol(ctx_, init);
    if (!callee) return false;                     // builtin string method / not a method
    if (!resultTy) resultTy = init ? ctx_.exprType(*init) : nullptr;
    const sema::MethodSymbol* ms = callee;
    // There is deliberately NO `calleeResolvedBySema` gate here, and the five
    // sites that carry one do not transfer to this recognizer. That helper is
    // `ctx.exprSymbol(*call.callee) != nullptr` — a test for whether the callee
    // is a USER member at all. It discriminates only inside a recognizer keyed
    // on a member NAME, where the matched shape is a BUILTIN intrinsic that
    // carries no symbol: `isFreshBorrowingArrayMaterializerLocal` and
    // `isFreshOwnerlessArrayMaterializerExpr` (ToArray/Sorted/Reversed/Split),
    // `isFreshOwnerlessDictMaterializerExpr` (ToDictionary),
    // `isFreshGroupByToArrayLocal` (GroupBy(...).ToArray()) and
    // `isPlusOneStringProducer`'s `.Aggregate` arm. At each of those,
    // "sema resolved something" means "a user method merely shares this name" —
    // the impostor #4653 measured. This recognizer has no name to discriminate
    // on: being a user method IS its admission criterion, and the very next line
    // casts that same exprSymbol to `MethodSymbol`. The guard therefore
    // returned false for EVERY user method and made the rest of this function
    // unreachable (#6440).
    //
    // The premise that motivated it was that a resolved callee may return a
    // BORROW (`method Get(): string return this.Tag end`), which would make the
    // caller-side release a UAF. That premise is false against the callee's own
    // lowering, and `emitReturn` (LlvmBackend_Stmts.cpp, the `emitStringRetain`
    // arm in its ReturnStmt string branch) is where it is refuted: for a
    // declared `string`/`string?` return it either TRANSFERS an existing +1 (the
    // value is a +1 producer, or a returned local that owns one) or emits
    // `emitStringRetain(v)` — the borrow case included. A field read is not a
    // producer, so it takes the retain and leaves the caller holding an
    // independent +1. Normalization is over the DECLARED return type, not over
    // the body's shape, so "returns a borrow" is exactly the case that still
    // mints. `return_borrowed_field_loop_no_uaf_28_3`
    // (tests/codegen/escaping_string_refcount_test.cpp) pins that shape, and
    // with the guard present the +1 it mints had no caller-side discharge:
    // 27 rows leaked, one unreleased reference per user-method string call site.
    // per §28.3, §28.9, v0.338
    if (ctx_.isImported(ms)) {
        // §4.6 / §28.9 / #694 residue-1: an imported method whose declared
        // return type is string (nullable OR non-nullable) already ran ReturnStmt
        // string-retain minting in the exporter (fix #2196: the nullable sibling
        // mints +1 the same way the non-nullable does — bz_string_retain is
        // null-safe). The caller receives +1 and must release at scope end, not
        // borrow-retain. Treat it as a +1 producer.
        const sema::TypeRef* rt = ctx_.importedReturnType(ms);
        if (rt && rt->kind == sema::TypeRef::Kind::Primitive &&
            rt->primitive == sema::PrimitiveType::String)
            return true;
        // fix #10459 (§14.2 / §28.3 / §28.9, v0.361): an IMPORTED member
        // whose declared result is a bare type parameter
        // (`interface IGet<T> { method Get(x: T): T; }`). Its wire return
        // type is the Named ref `T`, not a `Primitive::String`, so the arm
        // above cannot see it — and the importer classified the result as a
        // BORROW and RETAINED it on top of the +1 the implementer's own
        // `return` had minted (MEASURED: `AddressSanitizer: 35 byte(s) leaked
        // in 2 allocation(s)` per call for `IGet<string>.Get` on an imported
        // implementer, while the same program in one module was clean).
        // Judged by the read-face rule (see `bareTypeParamResultIsCopiedString`):
        // the declaration says "bare type parameter", the call's type under
        // the active substitution says `string`.
        return bareTypeParamResultIsCopiedString(ms, resultTy);
    }
    // Must be a locally-compiled body — backed by an ast::MethodDecl (or an
    // ast::OperatorDecl, §25) whose body codegen lowers (so its ReturnStmt
    // runs the +1 mint). An abstract/interface method's runtime target is some
    // override that IS compiled here and also mints +1 on return, so a
    // declared-string virtual/abstract call is fine; we only require a
    // declaration with a `string` return type.
    //
    // fix #8255 / #11318 (§25 / §37.8, v0.377): the DECLARED return type is
    // read through the both-sources accessor `sema::methodReturnResolvedType`,
    // which answers for a MethodDecl AND for an OperatorDecl (`OperatorDecl`
    // is a sibling of `MethodDecl`, not a subclass — the accessor says so).
    // The MethodDecl-only cast this replaces could not see an operator at
    // all, so an operator's declared `string` result was invisible here.
    const sema::TypeRef* rt = sema::methodReturnResolvedType(*ms, ctx_);
    // fix #5300 / #5301 / #10080 / #10459 (§14.1, §14.2, §28.3
    // *Bare-type-parameter returns* clauses 1-3, §28.9, v0.361): a declared
    // BARE TYPE PARAMETER result at a runtime-managed substitution. §28.3's
    // callee-side clause 1 reads "returning a parameter COPIES the value" and
    // its caller-side clause 3 "at a value or runtime-managed instantiation
    // the result is not a borrow": the callee mints the copy in its own body
    // (the ReturnStmt arm and the two arrow faces) and the caller TRANSFERS
    // that one reference, exactly as it does for a spelled `string` return.
    //
    // This is the caller half of the read-face rule, and it reads the SAME
    // predicate the callee faces read. The predicate asks two things only:
    // is the DECLARED result a bare type parameter (whose parameter it is —
    // the method's own, the enclosing type's, an extension block's — is not
    // asked), and is the result a `string` under the substitution in force.
    // The callee asks the second of its declared `T` under its own
    // substitution; this side asks it of the call's expression type under
    // the caller's. At `T = SomeClass` clause 1 makes the result a BORROW
    // and at `T = int` it is not a pointer at all: neither is this
    // predicate's business, and the substituted type keeps them apart.
    //
    // History the rule replaces: #5301 minted the copy at the call site for
    // the method's OWN parameter only; #10080 added an interface member's
    // ENCLOSING parameter; a class member's (`B<T>.Get(): T`) stayed a
    // borrow, so an interface slot filled by `B<T>.Get` and by a spelled
    // `Get(): string` held two conventions at once — the #10459 leak.
    if (bareTypeParamResultIsCopiedString(ms, resultTy))
        return true;
    // fix #2196 / §4.6 / §28.9: the locally-compiled-body leg also extends to
    // `string?` — the SAME return-mint above (now nullable-aware) runs in the
    // callee, so the caller receives exactly +1. Excluding nullable here would
    // leave the +1 un-minted on the caller side and silently leak the fresh
    // string when the caller binds the result to a local.
    return rt &&
           rt->kind == sema::TypeRef::Kind::Primitive &&
           rt->primitive == sema::PrimitiveType::String;
}


// fix #3302 (§31.4, v0.360): see the declaration in LlvmBackend_impl.hpp. The
// receiver's class is recovered exactly as the §12.3 `base.ToString()` arm in
// lowerCallDispatch does (the enclosing method's owner, else `base`'s type),
// and the chain walk mirrors that arm's search for a user ancestor override.
bool Emitter::isBaseExceptionToStringCall(const ast::Expr* e) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(e);
    if (!call || !call->args.empty() || !call->callee) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || ma->member != "ToString" || !ma->target) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id || id->name != "base") return false;
    const sema::TypeSymbol* cls = thisReceiverOwner().bodyClass;
    if (!cls) {
        const sema::TypeRef* rt = ctx_.exprType(*ma->target);
        if (rt && rt->kind == sema::TypeRef::Kind::Named)
            cls = rt->declaration;
    }
    if (!cls || !hasBuiltinExceptionBase(cls)) return false;
    const sema::TypeSymbol* startBase = nullptr;
    for (const sema::TypeSymbol* b : cls->baseTypes)
        if (b && b->kind == ast::TypeDeclKind::Class) { startBase = b; break; }
    for (const sema::TypeSymbol* cur = startBase; cur;) {
        for (sema::Symbol* sym : cur->members) {
            auto* m = dynamic_cast<sema::MethodSymbol*>(sym);
            if (m && !symbol_queries::isStaticMethod(m) && m->name == "ToString" &&
                m->params.empty()) {
                // A user ancestor override: the arm calls it directly when it
                // has a compiled body, which isUserMethodStringReturnCall
                // classifies; only a body-less one falls to the rendering.
                return methodFns_.find(m) == methodFns_.end();
            }
        }
        const sema::TypeSymbol* nxt = nullptr;
        for (const sema::TypeSymbol* b : cur->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) { nxt = b; break; }
        cur = nxt;
    }
    return true;
}


// A `string` local declared without an initializer starts with null and owns
// whatever is stored into it later, by an assignment (lowerStringLocalReassign,
// #429) or by a callee's copy-out (§22.3). The string walk has no facts about
// it (they start from an initializer), and the rules below need none.
static bool isStringLocalWithoutInitializer(const sema::SemaContext& ctx,
                                            const void* declNode) {
    // LOCALDECL-ONLY: a `const` local has an initializer and is no `ref` /
    // `out` argument (§21.1, v0.376).
    auto* bare = dynamic_cast<const ast::LocalDecl*>(
        static_cast<const ast::Node*>(declNode));
    if (!bare || bare->initializer || !bare->type) return false;
    const sema::TypeRef* lt = ctx.resolvedType(*bare->type);
    return lt && !lt->nullable && lt->kind == sema::TypeRef::Kind::Primitive &&
           lt->primitive == sema::PrimitiveType::String;
}


// fix #9727 (§28.9, §27.5, §28.3, v0.360): see the declaration in
// LlvmBackend_impl.hpp. The shape: a `string` local that a non-escaping lambda
// captures (`cellFreeEligible_`: every env is dead by the owner's scope end)
// and that the body also returns by name. Its one reference is released
// ONCE, by the owner scope's deferred content release
// (`capturedCellContentRelease`, registered at the declaration and rebound to
// the cell holder at the capture site), on every exit; each `return` of it
// mints the caller's reference. Every set consulted is the analyzed body's,
// so a lambda body naming an enclosing local answers false.
//
// fix #9785 (§27.5, §28.9, v0.360): a WRITTEN local too (by the frame or by
// a lambda). Every write to a non-nullable `string` local or capture cell
// releases the value it displaces and takes a reference to the one it stores
// (lowerStringLocalReassign), so the slot, and the cell after the capture,
// owns exactly one reference to whatever it holds, and the deferred release
// reads the cell's CURRENT content. Excluding it kept the #4198 transfer:
// `return t;` handed the frame's reference over and erased the scope's
// deferred release, so every exit lowered after it leaked the string.
//
// fix #9792 (§27.5, §28.9, v0.360): a local the escape walk kept releasable
// (a same-scope lambda that only writes it) too; see the body.
//
// A local without an initializer too: see isStringLocalWithoutInitializer.
bool Emitter::capturedStringReturnedOwned(const void* declNode) const {
    if (!declNode || currentFn_ != stringReleaseEligibleFn_ ||
        currentFn_ != cellFreeEligibleFn_ ||
        currentFn_ != boxCaptureLocalsFn_)
        return false;
    if (!returnedCaptureVars_.count(declNode) ||
        !cellFreeEligible_.count(declNode))
        return false;
    if (isStringLocalWithoutInitializer(ctx_, declNode)) return true;
    if (!stringLocalCandidates_.count(declNode) &&
        !stringBorrowAll_.count(declNode))
        return false;
    // fix #9792 (§27.5, §28.9, v0.360): a local the escape walk kept
    // releasable is admitted too - a lambda that only WRITES it is not an
    // escape (#1997), so it keeps its scope-end `stringRelease`. That entry
    // releases the pre-boxing slot on an exit lowered before the capture
    // site, and nothing once the capture rebinds it onto the cell holder
    // (#9773); the deferred release this registers from the capture site on
    // gives the cell's current content back, so each exit releases it once.
    LocalDeclInitView view =
        localDeclInitView(static_cast<const ast::Node*>(declNode));
    if (!view.init || view.isUsing) return false;
    const sema::TypeRef* lt = nullptr;
    if (view.type) lt = ctx_.resolvedType(*view.type);
    if (!lt) lt = ctx_.exprType(*view.init);
    return lt && !lt->nullable && lt->kind == sema::TypeRef::Kind::Primitive &&
           lt->primitive == sema::PrimitiveType::String;
}


// fix #9754 (§27.5, §28.9, v0.360): see the declaration in
// LlvmBackend_impl.hpp. The shape capturedStringReturnedOwned declines because
// a capturing env may outlive the owner scope: `fs.Add(lambda() => s.Length);
// return s;`. The env cannot give the frame's reference back (it may die
// after the caller released the returned value, or before the frame's own
// last read of it), so the frame and every env each hold a reference of their
// own:
//   - armStringLocalRefcount copies the frame's reference into an entry slot
//     released (and nulled) on every exit of the local's scope;
//   - lowerLambda keeps the envdtor's content release and takes the env's
//     reference at each capture the `alreadyBoxed` retain does not cover;
//   - returnedStringLocalOwnsPlusOne answers false, so every return of the
//     local mints the caller's reference.
// Never written, so the slot, the cell and the entry slot all name the one
// value. Declined, so the #4198 transfer stands: a written local, a
// `string?`, a state-machine frame (the entry slot does not survive a
// suspension), and a non-escaping capture (capturedStringReturnedOwned's).
bool Emitter::capturedStringReturnedEscaping(const void* declNode) const {
    if (!declNode || smStateStruct_ ||
        currentFn_ != stringReleaseEligibleFn_ ||
        currentFn_ != cellFreeEligibleFn_ ||
        currentFn_ != boxCaptureLocalsFn_)
        return false;
    if (!returnedCaptureVars_.count(declNode) ||
        assignedCaptureVars_.count(declNode) ||
        cellFreeEligible_.count(declNode))
        return false;
    if (!stringLocalCandidates_.count(declNode) &&
        !stringBorrowAll_.count(declNode))
        return false;
    if (stringReleaseEligible_.count(declNode) ||
        stringBorrowRetainEligible_.count(declNode))
        return false;
    LocalDeclInitView view =
        localDeclInitView(static_cast<const ast::Node*>(declNode));
    if (!view.init || view.isUsing) return false;
    const sema::TypeRef* lt = nullptr;
    if (view.type) lt = ctx_.resolvedType(*view.type);
    if (!lt) lt = ctx_.exprType(*view.init);
    return lt && !lt->nullable && lt->kind == sema::TypeRef::Kind::Primitive &&
           lt->primitive == sema::PrimitiveType::String;
}


// fix #9772 (§27.5, §28.9, v0.360): see the declaration in
// LlvmBackend_impl.hpp. The two shapes capturedStringReturnedEscaping
// declines, each of which kept the #4198 transfer: `return s;` handed the
// frame's one reference to the caller with every env still reading it.
//   - WRITTEN (by the frame or by a lambda): the envs share the one cell
//     (§27.5: "Modifications to a captured variable inside the lambda are
//     visible outside, and vice versa"), so what the cell holds at the end is
//     not what any one holder took a reference to.
//   - a STATE-MACHINE frame: an entry slot does not survive a suspension.
// Both take #9848's model instead. The cell owns one reference to its current
// content (every write releases what it displaces, lowerStringLocalReassign),
// the frame and every env hold a counted reference to the cell, and the last
// of them releases the content with `bz_cell_release_string`; every `return`
// of the local mints the caller's reference. An exit lowered before the
// capture site releases the pre-boxing slot (armStringLocalRefcount; the
// entry stops releasing once the capture rebinds it to the holder, #9773).
//
// A written local needs no `return` for this: whoever writes it, the frame, a
// lambda or a `ref` / `out` callee (§22.3), an env's destructor would release
// a value the env never took. `string?` is the same reference with a null state.
bool Emitter::capturedStringCellOwned(const void* declNode) const {
    if (!declNode || currentFn_ != stringReleaseEligibleFn_ ||
        currentFn_ != cellFreeEligibleFn_ ||
        currentFn_ != boxCaptureLocalsFn_)
        return false;
    if (cellFreeEligible_.count(declNode)) return false;
    if (!assignedCaptureVars_.count(declNode) &&
        !(smStateStruct_ && returnedCaptureVars_.count(declNode)))
        return false;
    if (!singleCaptureLocals_.count(declNode) &&
        !multiCaptureLocals_.count(declNode))
        return false;
    auto isString = [](const sema::TypeRef* lt) {
        return lt && lt->kind == sema::TypeRef::Kind::Primitive &&
               lt->primitive == sema::PrimitiveType::String;
    };
    // §22.4 (v0.376): "`out var name` declares a new variable inline". Its
    // declaration is the identifier of that argument, and its slot holds the
    // reference that the callee stored, as a declared local's holds its
    // initializer's. So the same rule owns it; it has no initializer and no
    // scope-end release of its own to ask about (the callee of the next run of
    // the declaring call is what releases the slot, and the slot gives its
    // reference up where the cell takes it over: lowerLambda).
    const auto* node = static_cast<const ast::Node*>(declNode);
    if (auto* introduced = dynamic_cast<const ast::IdentifierExpr*>(node)) {
        auto at = locals_.find(node);
        if (at == locals_.end()) return false;
        llvm::AllocaInst* own = at->second;
        if (auto held = cellVarSyncSlot_.find(own);
            held != cellVarSyncSlot_.end() && held->second)
            own = held->second;
        return inlineOutVarSlots_.count(own) &&
               isString(ctx_.exprType(*introduced));
    }
    if (isStringLocalWithoutInitializer(ctx_, declNode)) return true;
    // A local the escape walk kept releasable (a lambda that only WRITES it
    // is not an escape, #1997) is admitted too: its scope-end `stringRelease`
    // is the pre-capture release below, and its returns mint (#9712).
    if (!stringLocalCandidates_.count(declNode) &&
        !stringBorrowAll_.count(declNode))
        return false;
    LocalDeclInitView view = localDeclInitView(node);
    if (!view.init || view.isUsing) return false;
    const sema::TypeRef* lt = nullptr;
    if (view.type) lt = ctx_.resolvedType(*view.type);
    if (!lt) lt = ctx_.exprType(*view.init);
    return isString(lt);
}


// #429 (RETURN-escape category) / §4.6 / §28.9: see the declaration in
// LlvmBackend_impl.hpp. A returned IDENTIFIER names a non-nullable string LOCAL
// that owns a +1 in its slot when EITHER it was retained at bind (a borrow local
// in stringBorrowAll_) OR its initializer is a +1 producer (the producer's +1
// was transferred into the slot — armStringLocalRefcount left it un-retained but
// the slot holds the producer's single reference). In both cases the return must
// TRANSFER that +1 to the caller rather than mint a second one (which would leak,
// since the escaped local is not released at scope end). Gated on the analyzed
// function so the eligibility sets describe THIS body (a lambda/thunk body whose
// locals were not walked returns false here → its returns fall back to the
// retain path, which is safe — at worst a leak, never a UAF/double-free).
bool Emitter::returnedStringLocalOwnsPlusOne(const ast::Expr* e) const {
    LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (currentFn_ != stringReleaseEligibleFn_) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    if (!id) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc || !loc->decl) return false;
    const void* declNode = static_cast<const void*>(loc->decl);
    // fix #9727: a captured local whose deferred release stays armed keeps its
    // own reference; every return of it mints the caller's.
    if (capturedStringReturnedOwned(declNode)) return false;
    // fix #9754: the escaping twin - the frame's entry slot keeps its
    // reference, so every return of the local mints the caller's.
    if (capturedStringReturnedEscaping(declNode)) return false;
    // fix #9772: the written / state-machine twin - the capture cell keeps
    // its reference to the content, so every return mints the caller's.
    if (capturedStringCellOwned(declNode)) return false;
    // A borrow local was retained at bind (owns a +1) — but only an ESCAPING
    // one hands that +1 over: a non-escaping borrow local is in
    // stringBorrowRetainEligible_ and is released at scope end, so a consumer
    // that treated the read as a transfer (`n ?? s`, `s ?? d`) would drop the
    // reference twice. Such a read must mint its own retain.
    // fix #5245 (§4.6 / §28.9, v0.313): `string?` borrow locals now take part,
    // and `s ?? d` is a walker safe-read of a nullable borrow local.
    if (stringBorrowAll_.count(declNode))
        return !stringBorrowRetainEligible_.count(declNode);
    // fix #2817 / §27.5 / §28.9 (v0.240): the decl must belong to the body being
    // lowered. The fn token alone does not establish that any more: #2817 pins it
    // to a LAMBDA body, and a lambda body can NAME an enclosing local (a §27.5
    // capture), whose reference is co-owned through the shared cell and dropped
    // by the env destructor — this body owns nothing of it. Without this test the
    // producer branch below re-derived "+1 producer initializer" from the
    // ENCLOSING decl and skipped the return retain, handing the caller a +0
    // borrow it then released (a double free, caught by the #2689 / #2706
    // suites). stringBorrowAll_ above is already body-scoped, so only the
    // producer branch needs the guard; an ESCAPING producer is in none of the
    // three eligibility sets, which is why the candidate set exists at all.
    if (!stringLocalCandidates_.count(declNode)) return false;
    // fix #5253 (§4.6 / §28.9, v0.313): the producer twin of the borrow rule
    // above. A NON-escaping producer local (stringReleaseEligible_) keeps its
    // +1 and drops it at scope end, so a consumer that read it as a transfer
    // (`var r := n ?? p;` — #5245 made `n ?? p` a walker safe-read, so `p`
    // stays eligible) released it a second time: the issue's shape 5 SEGV.
    // Only an ESCAPING producer local hands its +1 over.
    if (stringReleaseEligible_.count(declNode)) return false;
    // A producer-initialized non-nullable string local transferred the
    // producer's +1 into its slot. (Borrow locals are exactly stringBorrowAll_;
    // a non-using string local whose initializer is a +1 producer is the
    // producer case — its +1 lives in the slot whether or not it escapes.)
    //
    // fix #3614 (§21.1 / §28.9, v0.286): read the producer/isUsing/type triple
    // through the shared `localDeclInitView` instead of re-deriving it via a
    // LocalDecl-only dynamic_cast. stringLocalCandidates_ has admitted a §21.1
    // runtime `const` local (ast::LocalConstDecl) since fix #3416
    // (collectStringReleaseEligible above already scans through
    // localDeclInitView), but THIS consumer still cast loc->decl to
    // `const ast::LocalDecl*` directly — null for a LocalConstDecl — so it
    // fell through to `return false` for every const candidate. The caller
    // then treated the return as a fresh +0 needing a mint, re-minting a
    // second reference to a string the producer already left a +1 for in the
    // slot: the producer's +1 is never transferred and leaks. `isUsing` is
    // always false for a `const` (LocalDeclInitView's documented contract, a
    // `const` can never be a `using var`), so the isUsing guard is unaffected.
    LocalDeclInitView view = localDeclInitView(loc->decl);
    if (view.init && !view.isUsing && isPlusOneStringProducer(view.init)) {
        // fix #10216 (§28.3 / §28.9, v0.361): a built-in deserializer
        // `ReadString()` / `ReadFieldName()` is string-typed by §2.14's own
        // declaration, whatever sema's `exprType` of an INFERRED local over an
        // `IDeserializer` receiver says (that interface carries no member
        // surface in sema). The ONE classifier of fix #10193 decides, so
        // `var t := d.ReadString(); return t;` transfers the producer's +1
        // instead of minting a second reference nobody releases.
        if (auto* initCall = dynamic_cast<const ast::CallExpr*>(view.init))
            if (classifyBuiltinDeserializerStringRead(*initCall, ctx_) !=
                BuiltinDeserializerStringRead::None)
                return true;
        const sema::TypeRef* lt = nullptr;
        if (view.type) lt = ctx_.resolvedType(*view.type);
        if (!lt) lt = ctx_.exprType(*view.init);
        // fix #5290 (§28.3 / §28.9, v0.313): a `string?` producer local too.
        // Its producer's +1 lives in the slot exactly as for `string` (the
        // nullable value path is refcounted since #2196), so an escaping one
        // hands it over on `return r;`. Excluding it made the return mint a
        // second reference that nobody released (`var r: string? := "x" + s;
        // return r;` leaked one string per call on r23-c28), and the #5290
        // fix-forward widened the producer set (`var r := n ?? p;`).
        //
        // fix #10459 (§28.3 *Bare-type-parameter returns*
        // clauses 1-3, v0.361): the local's type is judged under the ACTIVE
        // instantiation, as the producer classification of its initializer
        // is (`bareTypeParamResultIsCopiedString`). Inside a specialized body
        // `var t := this.Get(); return t;` types `t` as the unsubstituted
        // `T`, so the raw test answered "not a string" and the `return`
        // minted a second reference on top of the +1 `Get` handed the slot
        // (MEASURED: 6965-7000 B in 398-400 allocations over 200 iterations).
        return stringUnderActiveSubst(lt);
    }
    return false;
}


// #429 / §4.6 / §28.9: is `target` a string-typed CLASS instance field /
// auto-property lvalue — `obj.f`, `this.f`, the implicit `f`, or an auto-
// property of a class — as opposed to a local / parameter / ref-out param /
// array element / static field / RECORD field? Only such a location outlives the
// function and is released on the owner's disposal, so only it takes an
// independent +1 on store. Classification mirrors lvalueAddr's order: NOT a
// ref-param, NOT a local slot, NOT a static field — then the resolved symbol is
// a class FieldSymbol or a class auto-property PropertySymbol. A RECORD's
// reference fields are BORROWS (§9 "the record does not own what they point to")
// and a record has no disposer (§9.7), so record string fields are excluded
// (they keep the plain-store / leak behaviour).
bool Emitter::isStringFieldLvalue(const ast::Expr& target) {
    if (!isStringExprType(target)) return false;
    return isClassFieldStorageLvalue(target);
}

// fix #4965 (§4.6 / §28.9 / §14.1, v0.307): see the declaration comment. The
// use-site type (`ctx_.exprType(target)`) is expressed in the terms of the body
// being lowered, whose own substitution is the active one — so resolving it
// through resolveTypeParamRef is exact for `_v := v` / `Q := v` in B<T>'s
// constructor, methods and accessors at B<string>.
bool Emitter::isTypeParamStringFieldLvalue(const ast::Expr& target) {
    if (isStringExprType(target)) return false;  // the sema-string twin's case
    if (!isTypeParamBoundToString(ctx_.exprType(target))) return false;
    return isClassFieldStorageLvalue(target);
}


// fix #9112 (§28.9 / §14.1 / §3.6 rule 2, v0.359): the FUNCTION-typed twin of
// isTypeParamStringFieldLvalue (fix #4965) — is `target` a CLASS field whose
// DECLARED type is a bare type parameter that the ACTIVE substitution binds
// to a FUNCTION type (`Box<T>.item` at `Box<() -> int>`)?
//
// §28.11's element-slot policy puts a function type in the SAME
// *runtime-managed reference* row as `string`, so such a field owns an
// INDEPENDENT +1 exactly as a directly-declared function-typed field does. The
// DISCHARGE half of that pair already exists — emitOwnedFieldDisposals
// releases the field through isTypeParamFunctionStorageMember (fix #5389) —
// but the TAKE half did not: `isClosureFieldLvalue` reads the DECLARED type
// (`T`), which is not a `Kind::Function`, so the field's store took NO
// reference. The pair was therefore half-paired in the worst direction: the
// disposal released a reference the field never took, and the value's own
// holder released it too — two releases for one reference, the runtime's fatal
// over-release (issue #9112, MEASURED: exit 134, "refcount over-release
// (closure)").
//
// §14.1 (monomorphization) keeps the DECLARATION's spelling inside the
// generic body, and §3.6's rule 2 evaluates the element category per
// INSTANTIATION, after substituting the type arguments — so the substitution
// is exactly what decides the row here, and the same substitution the
// discharge half reads (isTypeParamBoundToFunction → resolveTypeParamRef).
//
// fix #10804 (§28.9 / §9.7 / §28.3, v0.363): the RECORD twin of the CLASS
// field — a record's COMPONENT (a FieldSymbol whose parent is a Record) whose
// DECLARED type is a bare type parameter that the ACTIVE substitution binds
// to a FUNCTION type (`record R<T> public v: T; constructor(v: T)
// this.v := v;` at `R<() -> long>`).
//
// §28.3's *Set-erasing positions* (v0.363): "a field ..., parameter, return
// slot, `ref` or `out` location, RECORD COMPONENT, choice payload or
// inline-array slot whose declared, pre-substitution type ... is a bare type
// parameter, at an instantiation substituting a function type or `Object` ...
// is a set-erasing position" — and "at every set-erasing position a function
// value with a non-empty source set is rejected, and a capture-free one is
// admitted". So the generic record's component is a legal holder of the
// capture-free function value the construction site's argument carries —
// unlike the spelled-out twin (`record R public v: () -> long; constructor(v:
// () -> long) this.v := v;`), which §28.14's call-bounded default REJECTS
// ("parameter `v` is call-bounded; declare it `scoped` to store it").
//
// §28.9's *Held while referenced* (v0.363): "a runtime-managed value is not
// reclaimed while any live location refers to it — ... a field of an instance
// not yet disposed ... whatever that location's declared type". The component
// IS such a live location, so its slot holds a reference of its own: the
// class twin's discipline (the arm above), whose DISCHARGE half for a record
// is the record local's scope-end `recordClosureFields` release (not a class
// disposal — a record has no disposer, §9.7).
//
// The record's arm is INLINED here (no NEW shape predicate — the owner's
// #9543 Q11 condition): the classification is the class twin's, with the
// parent's kind read instead of the shared class-only helper's.
bool Emitter::isTypeParamFunctionFieldLvalue(const ast::Expr& target) {
    if (isClosureFieldLvalue(target)) return false;  // the concrete twin's case
    if (!isTypeParamBoundToFunction(ctx_.exprType(target))) return false;
    // The storage classification (everything after the type test) is the
    // string row's own shared helper, so the two rows can never disagree about
    // WHICH locations are class field storage.
    if (isClassFieldStorageLvalue(target)) return true;
    // fix #10804: the RECORD component's twin of that classification — the
    // same exclusions (a plain local / parameter slot, a ref/out alias,
    // program-lifetime static storage), the RECORD parent.
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    if (auto* fs = dynamic_cast<sema::FieldSymbol*>(sym))
        return fs->parent && fs->parent->kind == ast::TypeDeclKind::Record;
    return false;
}

// fix #4965: the storage classification (everything after the type test),
// shared by isStringFieldLvalue and isTypeParamStringFieldLvalue so the two can
// never disagree about WHICH locations are class field storage.
bool Emitter::isClassFieldStorageLvalue(const ast::Expr& target) {
    if (localSlot(target)) return false;       // a plain local / parameter
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;  // a ref/out alias
    }
    if (staticFieldGlobal(target)) return false;  // program-lifetime storage
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    if (auto* fs = dynamic_cast<sema::FieldSymbol*>(sym))
        return fs->parent && fs->parent->kind == ast::TypeDeclKind::Class;
    // fix #2504 (§23/§2.8.2): hasAstAutoPropertyDecl is DECL-DEPENDENT (always false
    // for an imported PropertySymbol whose decl is null); use the
    // storage-layout fallback isAutoPropertyStorageSymbol (#2478's pattern) so a
    // bare-identifier assignment target resolving to an IMPORTED base
    // auto-property is recognized as field storage and lowerStringFieldStore
    // runs its retain-new/release-old. The issue's own drafted widening had
    // "zero effect" ONLY because the upstream sema type resolution (now fixed
    // in ExprTypecheck_Exprs.cpp) bailed first at isStringExprType — both
    // halves are required.
    if (sema::isAutoPropertyStorageSymbol(sym, ctx_)) {
        auto* ms = dynamic_cast<sema::MemberSymbol*>(sym);
        return ms && ms->parent && ms->parent->kind == ast::TypeDeclKind::Class;
    }
    return false;
}


// #429 / §4.6 / §28.9: store `newVal` into the class string field at `fieldAddr`
// with retain-new / release-old, giving the field an INDEPENDENT +1. Order:
// load-old → retain-or-transfer-new → store-new → release-old. Retaining the new
// value BEFORE releasing the old makes a self-assignment safe (rc dips +1 then
// back, never transiently 0). A fresh +1 producer is TRANSFERRED (no retain — its
// single reference becomes the field's), anything else is RETAINED (the field's
// count is independent of the source's). bz_string_retain/release are null-safe
// and no-ops on a sentinel/literal.
bool Emitter::lowerStringFieldStore(const ast::Expr& target,
                                    llvm::Value* fieldAddr,
                                    llvm::Value* newVal,
                                    const ast::Expr* valueExpr,
                                    bool newValIsPlusOneProducer) {
                                        LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    // fix #4965 (§4.6 / §28.9 / §14.1, v0.307): a bare-`T` class field stored
    // from inside the generic body at `T = string` (B<T>'s constructor
    // `Q := v`, a method's `_v := x`). RETAIN the new value unconditionally
    // (a `T`-typed value expression is never a recognised +1 producer, and a
    // spurious retain can only leak) so the field owns the +1 its specialized
    // disposer — and a later string-typed external store — releases. Do NOT
    // release the old value: a `T` local in this same body holds no +1 of its
    // own (see isTypeParamBoundToString), so `var old := _v; _v := x;` would
    // dangle `old`. The old value's +1 leaks — never a UAF / double free.
    if (isTypeParamStringFieldLvalue(target)) {
        if (!fieldAddr || !newVal || !newVal->getType()->isPointerTy())
            return false;
        // fix #5018 (§28.9 / §14.1 / §2.8.3 rule 4, v0.307): inside an
        // INLINED same-class block-form property setter's own body
        // (`inlinedSetterBareTFieldReleaseSafe_`, set only around that exact
        // lowering window — see its declaration comment), it is safe to
        // release the displaced value: the setter's canonical `_v := value;`
        // shape never binds a bare-`T` local to the field's PRIOR value
        // first, so there is no alias for a release to dangle. Mirror the
        // concretely-`string`-typed field's own ordering exactly
        // (load-old, retain-new, store-new, release-old) so a self-
        // assignment (`Val := Val`) is safe: the retain bumps the shared
        // refcount to 2 BEFORE the release brings it back to 1, never
        // transiently to 0. Every other bare-`T` field store site (a
        // constructor body, an ordinary method, a nested call) leaves the
        // flag false and keeps #4965's leak-over-UAF default.
        if (inlinedSetterBareTFieldReleaseSafe_) {
            llvm::Value* oldVal = builder_.CreateLoad(
                ptrTy(), fieldAddr, "tpstrf.old");
            refs_->emitStringRetain(newVal);
            builder_.CreateStore(newVal, fieldAddr);
            refs_->emitStringRelease(oldVal);
            return true;
        }
        refs_->emitStringRetain(newVal);
        builder_.CreateStore(newVal, fieldAddr);
        return true;
    }
    if (!isStringFieldLvalue(target)) return false;
    if (!fieldAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), fieldAddr, "strf.old");
    // fix #11318 (§25.1 / §4.6 / §37.8, v0.377): the caller may say the new
    // value is a +1 PRODUCER — the §25.1 compound path's new value is the
    // OPERATOR's result, and the expression it holds is the operator's
    // OPERAND, so the fact cannot be read off `valueExpr` there. The
    // producer's reference is TRANSFERRED into the field (no retain); a
    // borrow is retained for it. Same shape as
    // `lowerStringLocalReassign`'s parameter of the same name.
    const bool newValIsPlusOne =
        newValIsPlusOneProducer ||
        (valueExpr && isPlusOneStringProducer(valueExpr));
    if (!newValIsPlusOne)
        refs_->emitStringRetain(newVal);
    builder_.CreateStore(newVal, fieldAddr);
    refs_->emitStringRelease(oldVal);
    return true;
}


// fix #5245 (§4.6 / §28.9, v0.313): is `target` a bare identifier naming a
// `var` string local of the body being lowered whose slot owns a +1 for its
// current value — a +1 producer-initialized local (transferred) or a borrow-
// initialized one (retained at bind, armStringLocalRefcount)? Gated on the
// analyzed function exactly as armStringLocalRefcount is, so it is true only
// where the bind-time +1 was actually minted.
bool Emitter::stringLocalSlotOwnsRef(const ast::Expr& target) const {
    if (currentFn_ != stringReleaseEligibleFn_) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(&target);
    if (!id) return false;
    sema::Symbol* sym = ctx_.exprSymbol(*id);
    // fix #5253 (§4.6 / §22.3 / §28.9, v0.313): a by-value `string` /
    // `string?` PARAMETER that this body writes owns a +1 for its current
    // value: retainAssignedStringParams retains every such parameter at bind —
    // its candidacy now covers the nullable spelling, and "writes" covers
    // both an assignment statement and a `ref`/`out` argument naming it. The
    // assignment being lowered is itself one of those writes, so the
    // parameter it targets was retained (same co-gate on the analyzed body).
    if (isOwnedStringParamSlot(sym)) return true;  // see that function
    auto* loc = dynamic_cast<sema::LocalSymbol*>(sym);
    if (!loc || !loc->decl) return false;
    const void* declNode = static_cast<const void*>(loc->decl);
    return stringBorrowAll_.count(declNode) ||
           stringLocalCandidates_.count(declNode) ||
           outVarOwnedStringRecipients_.count(declNode);  // fix #5253
}

// fix #5253 (§22.3 / §28.9, v0.313): does `sym` name a by-value `string` /
// `string?` parameter whose slot retainAssignedStringParams gave an
// independent +1 in the body being lowered? Answered from the very set that
// function filled (keyed on the body), so the drop-on-overwrite release this
// licenses always finds the bind-time retain it pairs with.
bool Emitter::isOwnedStringParamSlot(const sema::Symbol* sym) const {
    if (!sym || currentFn_ != stringReleaseEligibleFn_) return false;
    auto it = retainedStringParams_.find(currentFn_);
    return it != retainedStringParams_.end() && it->second.count(sym);
}

// fix #9039 (§27.5 / §28.9, v0.359): the closure twin of
// isOwnedStringParamSlot — does `sym` name a by-value function-typed
// parameter whose slot retainAssignedClosureParams gave an independent +1 in
// the body being lowered? Answered from the set that function filled, under
// the same analyzed-function gate it runs under.
bool Emitter::isOwnedClosureParamSlot(const sema::Symbol* sym) const {
    if (!sym || currentFn_ != closureReleaseEligibleFn_) return false;
    auto it = retainedClosureParams_.find(currentFn_);
    return it != retainedClosureParams_.end() && it->second.count(sym);
}


bool Emitter::isNullableStringExprType(const ast::Expr& target) const {
    const sema::TypeRef* tt = ctx_.exprType(target);
    return tt && tt->nullable;
}


// #429 / §4.6 / §28.9: reassign a string LOCAL/parameter slot with retain-new /
// release-old, keeping the slot's independent +1 across the overwrite. Without
// this, `x := h.Name` would make `x` alias the field's heap string WITHOUT a +1,
// so the field's disposal release (or a later overwrite) would free a value `x`
// still reads — a use-after-free. Order: load-old → retain-or-transfer-new →
// store-new → release-old (retain-before-release keeps `x := x` and `x := <alias
// of x>` safe). A +1 producer is transferred (no retain); a borrow is retained.
// Restricted to a string-typed LOCAL/parameter slot (NOT a field — that is
// lowerStringFieldStore; NOT an array element / ref-out param / static field).
// The reassigned slot keeps owning its value; the escape walk marks a reassigned
// local as escaped, so its final value is NOT auto-released at scope end and
// simply leaks (safe — never a UAF, never a double-free).
bool Emitter::lowerStringLocalReassign(const ast::Expr& target,
                                       llvm::Value* slotAddr, llvm::Type* elemTy,
                                       llvm::Value* newVal,
                                       const ast::Expr* valueExpr,
                                       bool newValIsPlusOneProducer) {
                                           LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!slotAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    // Must be an actual LOCAL/parameter slot, string-typed, a bare `ptr` slot.
    if (!localSlot(target)) return false;          // not a local/param
    if (!elemTy || !elemTy->isPointerTy()) return false;  // not a `ptr` slot
    // fix #9060 (§14.1 / §27.5 / §28.9, v0.359): a captured parameter
    // declared `T` at `string` whose cell owns every value it holds
    // (typeParamStringCellHolders_, armed in lowerLambda) is written exactly
    // as a captured `string` parameter is.
    //
    // fix #9077 (§14.1 / §22.3 / §27.5 / §28.9, v0.359): the `ref` twin — a
    // CAPTURED `ref` parameter declared by a bare type parameter the active
    // substitution binds to `string` (typeParamRefStringAliasHolders_, armed
    // in lowerLambda). The write lands in the CALLER's location (§22.3's true
    // alias), so the value it stores must be one the caller can still read:
    // the write takes a reference of its own on it, exactly as the concrete
    // `ref p: string` twin does. Without it the store is plain, the caller's
    // temporary is released at the end of the call's full expression, and the
    // caller's later read of its own `ref` local reads a freed string
    // (#9077).
    const bool refAlias =
        !isStringExprType(target) &&
        typeParamRefStringAliasHolders_.count(localSlot(target)) != 0;
    // fix-forward #10459 (§14.1, §28.9, §28.3 *Bare-type-parameter returns*
    // clause 1, v0.361): a LOCAL declared by a bare type parameter the active
    // substitution binds to `string`, whose slot OWNS a reference (the
    // `collectStringReleaseEligible` scan classified it: a producer local
    // `var g := b.Get();`, or a borrow local it admitted because the body
    // assigns a +1 into it). §14.1 makes the body at `U = string` the body
    // with `string` written for `U`, so the write is the `string` local's
    // write: transfer a producer's reference (retain a borrow), release the
    // displaced one. Declining it left a plain store, and since the #10459
    // read face hands `b.Get()` back as +1 the displaced reference AND the
    // stored one were both stranded (MEASURED on 196c5853d: `var g :=
    // b.Get(); g := b.Get(); return g;` in `F<U>` at `U = string`, 7290 B in
    // 400 allocations over 200 calls; clean on r30-c1). A `U` local that owns
    // nothing (`var g := h.S;`, never assigned a +1) keeps the plain store.
    const bool typeParamOwned =
        !isStringExprType(target) && !refAlias &&
        isTypeParamBoundToString(ctx_.exprType(target)) &&
        stringLocalSlotOwnsRef(target);
    if (!isStringExprType(target) && !refAlias && !typeParamOwned &&
        !typeParamStringCellHolders_.count(localSlot(target)))
        return false;                              // not string-typed
    // fix #5245 (§4.6 / §28.9, v0.313): a nullable `string?` target lowers to a
    // `ptr` too; retain/release are null-safe. It is admitted ONLY when the slot
    // provably owns a +1 — a `var` local the collectStringReleaseEligible walk
    // classified (producer: transferred, borrow: retained at bind) — so the
    // release-old below never drops a reference this frame does not hold. A
    // `string?` PARAMETER, the setter `value`, a for-in / pattern binding or an
    // un-pinned body's local takes no bind-time +1 (retainAssignedStringParams
    // covers the non-nullable parameter only), so those keep the plain store.
    //
    // fix #9069 (§27.5 / §28.9, v0.359): a CAPTURE CELL is the second kind of
    // slot that owns a +1 — the cell took its own reference to its content when
    // the capture site ran (the per-capture retain), or minted a seed
    // reference when it was allocated. The frame's own +1 cannot answer it
    // here: isOwnedStringParamSlot's set is keyed by the FUNCTION that
    // retained it, and a write from inside a lambda body is lowered with the
    // LAMBDA's function current. Without this arm the reassignment of a
    // nullable string through such a cell was declined outright, leaving the
    // cell's content a bare borrow of the caller's value: a heap-use-after-free
    // for an escaping closure that reads it (the cell's own reference was
    // never taken for the nullable form, and the write that displaced the
    // value took none either).
    if (isNullableStringExprType(target) &&
        !stringLocalSlotOwnsRef(target) &&
        !captureCellOwnsItsContent(target))
        return false;
    // #10767 (§19.3 / §28.9, v0.361): a pinned STRING case binding — the
    // string twin of #10758's branch in lowerClosureLocalReassign. The
    // binding's slot holds a BORROW (§19.3: "the bound name is a borrow whose
    // source is the scrutinee's source"), so the reference this write may
    // drop is the one the binding's holder owns: the PIN's
    // (pinFnCaseArmBindings), never the scrutinee's, which the source owns.
    // The pin's reference moves to the new value (a +1 producer's reference
    // is transferred into it, a borrow is retained for it), and the arm's
    // scope-end release of the pin gives that one reference back. Same order
    // as below, so `s := s;` never drops the count to 0.
    llvm::AllocaInst* pin = casePinSlotFor(target);
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), pin ? pin : slotAddr,
                                              "strl.old");
    // fix #11318 (§25.1 / §4.6 / §37.8, v0.377): the new value is a +1
    // PRODUCER when the caller says so — the §25.1 compound path's new value
    // is the OPERATOR's result, and the expression it holds is the operator's
    // OPERAND, so the fact cannot be read off `valueExpr` there. The
    // producer's reference is TRANSFERRED into the slot (no retain); a borrow
    // is retained for it.
    const bool newValIsPlusOne =
        newValIsPlusOneProducer ||
        (valueExpr && isPlusOneStringProducer(valueExpr));
    if (!newValIsPlusOne)
        refs_->emitStringRetain(newVal);
    builder_.CreateStore(newVal, slotAddr);
    if (pin) builder_.CreateStore(newVal, pin);
    // fix #9025 / #9026 / §27.5 / §28.9 (v0.359): for a CAPTURE CELL this
    // release is sound because the cell owns a reference to every value it
    // holds — including its SEED, which for a written, shared captured
    // `string` PARAMETER the cell mints when it is allocated (see
    // cellSeedRetainSlots_). #9005's skip of this release, for such a cell,
    // leaked every displaced value (#9026).
    //
    // fix #9077 (§14.1 / §22.3 / §28.9, v0.359): NOT for a `ref` ALIAS. The
    // alias names the CALLER's location, whose value the callee does not own:
    // it may be a `T` local at `string`, which takes no +1 of its own (the
    // #4980 `T`-local retain policy), so releasing the displaced value here
    // would drop a reference the callee never had. The concrete `ref p: string`
    // twin can release it, because a `string` location always owns its value;
    // the generic alias cannot know, so it retains-new only and the displaced
    // value leaks (the same trade #4965's `ref`-typed-by-a-type-parameter store
    // makes in the frame, and the one #4982's regression test records).
    if (!refAlias)
        refs_->emitStringRelease(oldVal);
    return true;
}


// fix #9372 (§28.9 / §28.11, v0.359): the DictionaryEntry-KEY twin of
// lowerStringLocalReassign — release the DISPLACED rebuilt Key at a
// reassignment of a string-keyed `DictionaryEntry<string,V>` local.
//
// THE DEFECT. §28.11's element slot policy gives the copy-out of a
// `DictionaryEntry<string,V>`'s Key the runtime-managed-reference treatment
// ("copy out (a runtime-managed reference the copy holds — a
// `DictionaryEntry<string, V>`'s `Key` — keeps §28.9's unbounded lifetime
// through every later mutation or disposal of the collection)"), and §28.9
// makes `string` runtime-managed: the local holds ONE +1 on the rebuilt Key
// (a fresh `bz.string` header plus a fresh payload, `bz_string_born`,
// refcount 1) which the compiler must discharge exactly once.
//
// A REASSIGNMENT of that local (`fe := d.Last();`) OVERWRITES the Key in TWO
// places — the local's own slot AND the capture cell's by-value copy of the
// entry (§27.5's shared storage) — so the DISPLACED Key loses its only owner
// and nothing releases it. MEASURED on the issue's own repro (r30-c1 @
// bc729a887, `agent_check.sh --probe --asan`): 35 B per iteration (the 32 B
// `bz.string` header plus the 3 B "xy" payload), 7000 B in 400 allocations
// over 200 iterations.
//
// THE ORDER (the string twin's): load-old → (the caller stores) → release-old.
// The old Key is loaded BEFORE the store overwrites it, and the release fires
// after the load, so the value released is exactly the one the slot held.
//
// THE GATE. `dictEntryKeyReassignReleaseEligible_` — the escape walk proves
// that no OTHER use of the local aliases the Key (a copy `var fe2 := fe;`, a
// call argument, a field store, a return — all still taint it), so the local
// holds the SOLE +1 on the Key it displaces and the release is exactly-once
// (no UAF, no double-free). The walk also requires every reassignment's RHS
// to be a +1 PRODUCER (a terminal call that rebuilds the Key), so the slot
// always holds exactly one +1 on its current Key.
//
// NOT a scope-end release: for a CAPTURED local the scope-end
// `dictEntryKeyRelease` is declined (#3720's documented trade-off — the
// StringEscapeWalker treats ANY capture as an escape) and the capture CELL's
// own free discharges the Key the slot holds (#4165's
// `dictEntryKeyReleaseDeferred`, #9252's owner-scope arm). This helper
// therefore discharges the DISPLACED Key only, and the cell's free discharges
// the current one — one release each, exactly once.
void Emitter::lowerDictEntryKeyReassign(const ast::Expr& target,
                                         llvm::Value* slotAddr,
                                         llvm::Type* elemTy,
                                         llvm::Value* newVal) {
    if (!slotAddr || !newVal) return;
    // The slot must be the 2-field `{K key; V value}` entry struct, with the
    // Key in field 0. The NULLABLE form (§5's `*OrNull` terminals) is a
    // different layout — the Key sits in field 0 of the tagged struct's
    // PAYLOAD — and is declined here (its own residue is #9348's family).
    if (!elemTy || !elemTy->isStructTy()) return;
    auto* st = llvm::cast<llvm::StructType>(elemTy);
    if (st->getNumElements() < 2) return;
    if (!st->getElementType(0)->isPointerTy()) return;
    if (newVal->getType() != elemTy) return;
    // The target must be the LOCAL the eligibility set names.
    const auto* id = dynamic_cast<const ast::IdentifierExpr*>(&target);
    if (!id) return;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc || !loc->decl) return;
    if (currentFn_ != dictEntryKeyReassignReleaseEligibleFn_) return;
    if (!dictEntryKeyReassignReleaseEligible_.count(
            static_cast<const void*>(loc->decl)))
        return;
    // The DISPLACED Key: field 0 of the slot's current contents.
    llvm::Value* keyAddr =
        builder_.CreateStructGEP(elemTy, slotAddr, 0, "dentry.key.addr");
    llvm::Value* oldKey = builder_.CreateLoad(ptrTy(), keyAddr,
                                              "dentry.key.old");
    // Release it. `bz_string_release` is null-safe, so a slot that holds no
    // Key yet is a no-op rather than a crash.
    refs_->emitStringRelease(oldKey);
}


// #2321 / §22.3 / §28.9: REASSIGNMENT through a string-typed `ref`/`out` PARAMETER.
// The store through the alias is an ordinary assignment to the caller's slot
// (per §22.3's "`ref` argument naming a mutable local or writable field is a
// true alias"), so §28.9 demands the same retain-new (transfer a producer) /
// release-old balance the local-slot and field-store paths emit. Without this
// the callee's `s := s + "!"` plain-stores the new heap string into the
// caller's slot: the caller's previous value is now orphaned (no release) and
// the new value's +1 leaks (the caller's slot has no other owner). lowerStringLocalReassign
// does not fire because localSlot(target) returns null for a ref-param (the
// param lives in refParams_, not locals_/paramSlots_); lowerStringFieldStore does
// not fire because the target is not a class field. Mirrors lowerStringLocalReassign
// exactly — same load-old / retain-or-transfer / store-new / release-old order,
// null-safety from bz_string_retain/release, retain-before-release keeping a
// self-assignment safe — gated on (a) target being a ref/out string-typed param
// and (b) elemTy a bare `ptr` (the !nullable restriction matches the local-
// reassign helper, to keep the surface in step with bind-time arming). The
// caller-side slot owns the +1; the callee-side refParamAddr simply points at
// it, so a store through the alias is the same kind of slot ownership change
// the local-reassign path balances.
bool Emitter::lowerStringRefParamStore(const ast::Expr& target,
                                      llvm::Value* slotAddr, llvm::Type* elemTy,
                                      llvm::Value* newVal,
                                      const ast::Expr* valueExpr) {
                                          LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!slotAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    if (!elemTy || !elemTy->isPointerTy()) return false;  // not a `ptr` slot
    // fix #4965 (§22.3 / §28.9 / §14.1, v0.307): a `ref`/`out` parameter typed
    // by a bare type parameter the active substitution binds to `string`
    // (`Put<U>(ref x: U, v: U) x := v;` at U = string). The alias may name a
    // bare-`T` class field at `string`, which now owns a +1 its specialized
    // disposer releases — so the store must retain, or that release frees a
    // value nobody minted. Retain-only, never release the old value, for the
    // reason isTypeParamBoundToString gives: whatever the alias names may be
    // a `T` local holding no +1. Worst case the old value leaks.
    const bool tpString = !isStringExprType(target) &&
                          isTypeParamBoundToString(ctx_.exprType(target));
    if (!isStringExprType(target) && !tpString)
        return false;                                       // not string-typed
    // Confirm the target is a `ref`/`out` param — a local-slot reassignment
    // would have been caught by lowerStringLocalReassign; this helper exists
    // for the ref/out alias shape specifically.
    if (!dynamic_cast<const ast::IdentifierExpr*>(&target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    if (refParams_.find(sym) == refParams_.end()) return false;
    if (tpString) {
        refs_->emitStringRetain(newVal);
        builder_.CreateStore(newVal, slotAddr);
        return true;
    }
    // fix #5253 (§22.3 / §28.9, v0.313): a `string?` target too, balanced
    // exactly as the non-nullable one (retain and release are null-safe). The
    // caller-side slots an `out` argument can name now own their value for the
    // nullable spelling as well — a `string?` borrow local (#5245), a
    // no-initializer local, an `out var` recipient (registerOutVarStringRelease
    // admits `string?`), a by-value parameter (retainAssignedStringParams
    // counts the `out` argument as a write) — so release-old drops a
    // reference the caller's slot owned. A `ref` argument naming a by-value
    // parameter is the same pre-existing gap for both spellings.
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), slotAddr, "strrp.old");
    if (!isPlusOneStringProducer(valueExpr))
        refs_->emitStringRetain(newVal);
    builder_.CreateStore(newVal, slotAddr);
    refs_->emitStringRelease(oldVal);
    return true;
}


// fix #9457 (§22.3 / §28.3 / §28.3.1 rule 5 / §28.9, v0.360): the CLOSURE
// twin of lowerStringRefParamStore — REASSIGNMENT through a FUNCTION-typed
// `ref` PARAMETER (and, fix #9551, a plain `out` one: see below).
//
// THE DEFECT. §22.3 (v0.360) makes a `ref` argument naming a mutable local or
// a writable field a TRUE ALIAS: "callee writes are visible through the
// caller's location immediately". So the callee's `x := src.F` IS a store into
// the CALLER's slot, and §28.3 (v0.360) *Function-typed holders* lists "a
// location reached through a `ref` or `out` parameter" among the holders of a
// function value. §28.3.1 (v0.360) rule 5 makes `src.F` a BORROW ("a field
// ... read is a borrow whose source is the storage's holder"), and §28.9
// (v0.360) makes the function value runtime-managed: "Runtime management
// governs the function value itself — the heap-allocated closure object that
// backs it" — so each reference to that closure is given back exactly once.
//
// The store was a PLAIN store: it took NO reference of its own to the value it
// stored. The caller's slot therefore held a pointer it did not own, and the
// value's REAL owner (the source's holder) freed it while the slot still named
// it. MEASURED on r30-c1 (074c06533), the issue's literal program verbatim
// (`scripts/agent_check.sh --probe --asan`): a heap-use-after-free — the
// closure allocated in `Bump` is freed by `bz_closure_release` (the field's
// store releasing the value it displaces) while the caller's `ref` slot still
// names it, and `main` then reads the freed cell.
//
// THE DISCIPLINE. Exactly lowerClosureFieldStore's / lowerClosureLocalReassign's
// (and the string twin lowerStringRefParamStore's): load-old →
// retain-or-transfer-new → store-new → release-old. A +1 PRODUCER (a lambda, a
// method reference, a closure-returning call) is TRANSFERRED — its single
// reference becomes the slot's; anything else (a BORROW: a field read, a local
// read, a parameter read) is RETAINED, so the slot owns a reference of its own
// and the source's holder keeps its own. Retain-before-release keeps a
// self-assignment (`x := x`) transiently safe: the count dips +1 then back,
// never 0.
//
// WHY THE CALLER-SIDE TRANSFER IS NOT ENOUGH. The caller-side transfer
// (#9249's `recordClosureFieldRefArg` / `finishClosureFieldRefArgs`) runs AFTER
// the call, so it cannot help when the callee's own body invalidates the
// source while it runs — the borrow's SOURCE is freed before the caller's
// transfer can take a reference to it. That is exactly this issue's shape, and
// the caller-side transfer is in any case admitted only for a callee whose
// whole body is a run of `x := p.G` stores with run-free loop controls.
//
// THE GATE. The two disciplines must never both fire for one store: the
// caller-side transfer retains the new value and releases the displaced one
// too, so a callee that ALSO did it would count the new value twice (a leak)
// and free the displaced value twice (an over-release, §28.9). The callee-side
// store therefore DECLINES for a callee the caller-side transfer admits —
// `refClosureParamStoresOnlyArgFieldBorrows`, the SAME predicate the transfer
// uses (a block body of nothing but `x := p.G` stores, one or two by-ref
// parameters, no run-free-violating loop control). The predicate is asked of
// the METHOD DECL, so the answer does not depend on which call site asks
// first.
bool Emitter::lowerClosureRefParamStore(const ast::Expr& target,
                                         llvm::Value* slotAddr,
                                         llvm::Type* elemTy,
                                         llvm::Value* newVal,
                                         const ast::Expr* valueExpr) {
    if (!slotAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    if (!elemTy || !elemTy->isPointerTy()) return false;  // not a `ptr` slot
    // The target must be a `ref` PARAMETER — a local-slot reassignment
    // is lowerClosureLocalReassign's, a class field's is
    // lowerClosureFieldStore's. `refParams_` membership is the by-ref
    // formal's own record.
    if (!dynamic_cast<const ast::IdentifierExpr*>(&target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    if (refParams_.find(sym) == refParams_.end()) return false;
    // fix #9551 (§22.3 / §28.3 / §28.9, v0.360): the `out` SPELLING is
    // admitted too. §28.3 (v0.360) lists "a location reached through a `ref`
    // or `out` parameter" among the holders of a function value, so the
    // value the callee leaves in an `out` slot is the one the CALLER's
    // recipient holds after the call, and it must be a reference of the
    // recipient's own: a BORROW stored there (`x := src.F`) names freed
    // memory as soon as the callee replaces the source (the issue's
    // heap-use-after-free), and an owning recipient (a class field) releases
    // it a second time when it is disposed (the over-release abort). The
    // CALLER makes every recipient able to hold that reference: the slot it
    // passes holds either a value the slot owns (a field, a local, a
    // forwarded by-ref formal that fires) or null (an `out _` discard, an
    // indexer / property bracket, an `out var` / uninitialised local), so
    // the release-old below gives back exactly the reference the slot held.
    // Whether the discipline fires is the ONE predicate both sides ask
    // (`closureRefParamStoreDisciplineFires`), as for `ref`.
    if (auto* ps = dynamic_cast<const sema::ParameterSymbol*>(sym)) {
        if (ps->modifier != "ref" && ps->modifier != "out") return false;
    }
    // The slot must hold a FUNCTION value (§28.3's function-typed holder). A
    // bare type parameter is NOT admitted: its substitution decides the slot's
    // type, and the bare-`T` field's own discipline (isTypeParamFunctionFieldLvalue
    // / lowerClosureFieldStore's generic arm) is a separate one.
    const sema::TypeRef* ty = ctx_.exprType(target);
    if (!ty || ty->kind != sema::TypeRef::Kind::Function) return false;
    // fix-forward #9457 (§22.3 / §28.3 / §28.9, v0.360): THE ONE PLACE decides
    // whether this store takes the aliased slot's own reference. The caller
    // side asks the SAME question (`closureRefParamStoreDisciplineFires`), so
    // the two can never disagree — the disagreement the non-author review of
    // 4f4a34741 measured as REGRESSION R1 (an imported callee) and R2 (an
    // interface-dispatched callee).
    {
        sema::MethodSymbol* owner = nullptr;
        std::size_t idx = 0;
        if (!closureRefParamOwner(sym, &owner, &idx)) return false;
        if (!isFnRefAliasFormal(owner, idx)) return false;
    }
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), slotAddr, "clrp.old");
    refs_->emitClosureRetain(newVal);
    builder_.CreateStore(newVal, slotAddr);
    refs_->emitClosureRelease(oldVal);
    return true;
}

// #429 / §4.6 / §28.9: emit the reference-count bookkeeping for a `var` STRING
// local at bind time and arm its scope-end release. The slot store itself is
// performed by the caller (lowerLocalDecl). The model gives EVERY string local
// an independent +1 for its current value, so a later field disposal / field
// overwrite / collection free that releases the same heap string never dangles a
// local that still aliases it (no UAF):
//   * A +1 PRODUCER initializer (`+` / interpolation / range-slice) TRANSFERS its
//     single reference into the slot (no retain). Released at scope end iff the
//     local was proven non-escaping (stringReleaseEligible_).
//   * A BORROW initializer (a field/param/call/identifier read) is RETAINED so
//     the slot owns a fresh +1. Released at scope end iff non-escaping
//     (stringBorrowRetainEligible_). An ESCAPING borrow local is retained but NOT
//     released — its +1 leaks (safe: never dangling, never double-freed).
// Only fires for an actual `string`-typed `var` local; a non-string / non-pointer
// value is left to the caller's plain store.
void Emitter::armStringLocalRefcount(const void* declNode,
                                     llvm::AllocaInst* slot, llvm::Value* v,
                                     const ast::Expr* init) {
    (void)init;
    if (!v || !v->getType()->isPointerTy()) return;
    // #9543 step P0.2 (design note 5 rule 6): a local is declared inside a
    // statement's scope or a full expression's root cleanup scope.
    if (disposeStack_.empty()) {
        reportManagedValueDefect(
            ctx_.diagnostics(), fullExprLoc_,
            "a local's cleanup is armed where no scope is open");
        return;
    }
    // Gated on the analyzed function: a body no pin names is not walked, so the
    // eligibility sets are empty for its locals — they just leak (never
    // double-freed). collectStringReleaseEligible classified THIS function's
    // `var` string locals into the three sets below; this function only acts on
    // members of those sets, so it never fires on a non-string pointer local (a
    // class/interface/box). fix #2817 (v0.240): a LAMBDA body (sync or async), a
    // sync/async ITERATOR body, a compiled CONSTRUCTOR body and an INLINED
    // constructor body are now walked and pinned like any other; what remains
    // unanalyzed is a destructor body, an expression-bodied lambda, and a
    // `finally` body replayed by an iterator's Dispose (each filed separately).
    if (currentFn_ != stringReleaseEligibleFn_) return;
    // BORROW string local (escaping or not): retain so the slot owns an
    // independent +1. A literal initializer is a sentinel — the retain is a
    // no-op. A producer-bound local is NOT in stringBorrowAll_ and so is NOT
    // retained (its single producer reference is transferred into the slot).
    if (stringBorrowAll_.count(declNode))
        refs_->emitStringRetain(v);
    // Release at scope end iff the local was proven NON-escaping — producers via
    // stringReleaseEligible_ (transfer + release), borrows via
    // stringBorrowRetainEligible_ (retain + release). An escaping local is in
    // neither set, so its +1 (the producer's, or the just-emitted borrow retain)
    // simply leaks — safe (never dangling, never double-freed).
    if (stringReleaseEligible_.count(declNode) ||
        stringBorrowRetainEligible_.count(declNode)) {
        Disposal d{slot, nullptr};
        d.stringRelease = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // fix #9696 (§28.9, §27.5, v0.360): a string local that a non-escaping
    // lambda captures is "escaping" to the walk above (any capture is), so no
    // scope-end release is armed for it; its one reference is handed to the
    // capture cell, whose content release `lowerLambda` defers to this scope
    // (`capturedCellContentRelease`) - but only from the capture site on. An
    // exit lowered before that site (an early `return`, the other arm of an
    // `if`) never saw the entry and leaked the value. Register the entry HERE,
    // where the reference is minted, so every exit of the scope carries it; the
    // capture site converts it, or removes it when it does not defer.
    // The locals this declines keep today's behaviour: a local returned by name
    // (its return transfers the reference, #4198), one whose captures are not
    // all non-escaping, and anything that does not own a reference here.
    // fix #9714 (§28.9, §27.5, §30.1, v0.360): a STATE-MACHINE frame (an async
    // or iterator method) is admitted too. The local's pre-boxing alloca is a
    // suspend-local that round-trips the frame at every await / yield (its own
    // field before the capture site, the #3484 pre-box field after it), so the
    // pending release reads the right value on every resumed path.
    // fix #9754 (§27.5, §28.9, v0.360): a local an ESCAPING lambda captures
    // and the body returns by name keeps the frame's reference in an entry
    // slot of its own, which the capture never rebinds or redirects, released
    // on every exit of this scope - see capturedStringReturnedEscaping.
    if (capturedStringReturnedEscaping(declNode)) {
        llvm::AllocaInst* frameRef = allocCleanupSlot();
        builder_.CreateStore(v, frameRef);
        Disposal d{frameRef, nullptr};
        d.stringRelease = true;
        d.nullSlotAfterRelease = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // fix #9772 (§27.5, §28.9, v0.360): its written / state-machine twin. The
    // frame's reference is the slot's until the capture moves it into the
    // cell, which then owns it (capturedStringCellOwned): an exit
    // lowered before the capture site releases the slot, and once the
    // capture rebinds this entry onto the cell holder it releases nothing
    // (#9773) - the frame's counted cell release gives the content back.
    //
    // Only for a local that is returned by name; the exits of any other are
    // settled from the cell's own entry (settleEarlyExitsOfCells).
    if (capturedStringCellOwned(declNode) &&
        returnedCaptureVars_.count(declNode)) {
        Disposal d{slot, nullptr};
        d.stringRelease = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // fix #9824 (§27.5, §28.9, v0.360): a local an ESCAPING lambda captures
    // (not cellFreeEligible_, so no pending entry below) may take the #9774 /
    // #9736 arm of lowerLambda: the first capture takes its own reference and
    // the frame's reference is released by this scope. That arm used to store
    // the frame's reference into its entry slot AT the capture site, so a path
    // that skipped the site (a loop that runs zero times, an arm not taken)
    // reached the scope's exits with a null entry and leaked the value.
    // Store it here, at the declaration, where every path passes. The slot is
    // dead unless the arm registers its release (a plain store otherwise).
    capturedFrameRefEntry_.erase(declNode);
    if (!smStateStruct_ && currentFn_ == boxCaptureLocalsFn_ &&
        !cellFreeEligible_.count(declNode) &&
        (singleCaptureLocals_.count(declNode) ||
         multiCaptureLocals_.count(declNode)) &&
        (stringLocalCandidates_.count(declNode) ||
         stringBorrowAll_.count(declNode)) &&
        !assignedCaptureVars_.count(declNode) &&
        !closureEscapingScopeEndRelease_.count(declNode) && init &&
        isStringTypeRefNonNull(ctx_.exprType(*init))) {
        llvm::AllocaInst* frameRef = allocCleanupSlot();
        builder_.CreateStore(v, frameRef);
        capturedFrameRefEntry_[declNode] = frameRef;
        return;
    }
    if (currentFn_ != cellFreeEligibleFn_ ||
        currentFn_ != boxCaptureLocalsFn_ ||
        !cellFreeEligible_.count(declNode))
        return;
    if (!stringLocalCandidates_.count(declNode) &&
        !stringBorrowAll_.count(declNode))
        return;
    const sema::TypeRef* rt = init ? ctx_.exprType(*init) : nullptr;
    // fix #9727 (§28.9, §27.5, v0.360): a local returned by name that this
    // frame can keep owning (`capturedStringReturnedOwned`) is armed too.
    if (!isStringTypeRefNonNull(rt) ||
        (capturedLocalReturnedByName(declNode, rt) &&
         !capturedStringReturnedOwned(declNode)))
        return;
    Disposal d{slot, nullptr};
    d.capturedCellContentRelease = true;
    d.capturedCellContentString = true;
    d.capturedCellFallbackSlot = slot;
    d.capturedCellPending = true;
    disposeStack_.back().push_back(d);
}


// fix #9740 / #9747 (§27.5 / §28.9, v0.360): the closure twin of the pending
// owner-scope release `armStringLocalRefcount` registers for a captured string
// local (#9696). A function-typed local that a lambda captures gets no ordinary
// scope-end release (the escape walk reads any capture as a way out): its one
// reference is handed to the first capturing env, or, when the capture site
// defers the content release to this scope, to the owner scope's entry. Both
// start AT THE CAPTURE SITE, so an exit lowered before it (an early `return`,
// the arm of an `if` that does not form the lambda) never carried a release,
// and a path that never ran the site left the closure in the pre-boxing slot
// with nobody to give it back: its 64 B closure, its env and its cell leaked.
//
// Register the entry HERE, where the reference is minted, so every exit of the
// scope carries it; the first capture site converts it (the deferred content
// release of the owner scope, rebound to the cell holder), keeps it as the
// frame's own release (the escaping arm of lowerLambda, whose env takes a
// reference of its own), or removes it (the env destructor gives the
// reference back).
//
// Declined, so today's behaviour stands (a bounded leak, never a double
// release): a local another walk already gave a scope-end release, one
// written after its declaration, one returned by name (#4198: the return
// transfers the reference), one that is not captured at all, and a value the
// slot does not own a reference of (a forwarded bind).
//
// fix #9788 (§27.5 / §28.9 / §29.7 / §30.1, v0.360): a STATE-MACHINE frame
// (an async or iterator method) is admitted too, as #9714 admitted it for the
// string twin. The pre-boxing alloca is a suspend-local that round-trips the
// frame at every await / yield, so an exit lowered before the capture site
// reads the reference the local holds. At the capture site the escaping arm
// of lowerLambda keeps the frame's reference in that slot itself (#9745's
// smFrameRefInPreBox entry, which skips this pending entry) and the pending
// entry comes off, exactly as when the env inherits the reference.
void Emitter::armClosureLocalPendingRelease(const void* declNode,
                                            llvm::AllocaInst* slot,
                                            const ast::Expr* init,
                                            const ast::Type* declType) {
    if (!slot || !init || disposeStack_.empty()) return;
    if (currentFn_ != boxCaptureLocalsFn_ ||
        currentFn_ != closureReleaseEligibleFn_)
        return;
    if (!singleCaptureLocals_.count(declNode) &&
        !multiCaptureLocals_.count(declNode))
        return;
    if (closureReleaseEligible_.count(declNode) ||
        closureEscapingScopeEndRelease_.count(declNode) ||
        assignedCaptureVars_.count(declNode) ||
        closureLocalReassigned_.count(declNode))
        return;
    const sema::TypeRef* rt =
        declType ? ctx_.resolvedType(*declType) : ctx_.exprType(*init);
    if (!rt || rt->kind != sema::TypeRef::Kind::Function || rt->nullable)
        return;
    if (capturedLocalReturnedByName(declNode, rt)) return;
    if (!closureAliasOwned_.count(declNode)) return;
    Disposal d{slot, nullptr};
    d.capturedCellContentRelease = true;
    d.capturedCellContentString = false;
    d.capturedCellFallbackSlot = slot;
    d.capturedCellPending = true;
    disposeStack_.back().push_back(d);
}


// fix #2714 (§27.5 / §28.9, v0.286): the closure twin of `armStringLocalRefcount`
// — bind-time retain + scope-end release registrar for a `var` closure
// (function-typed) local whose initializer is NOT a +1 closure producer (i.e.,
// the BORROW side). Mirrors `armStringLocalRefcount` line-for-line:
//   * BORROW closure local (escaping or not): retain so the slot owns an
//     independent +1. (A null initializer — the #2434 degraded slot — is left
//     alone; the retain is null-safe via emitClosureRetain.)
//   * Release at scope end iff the local was proven NON-escaping via the
//     `closureBorrowRetainEligible_` subset. An escaping local is in
//     `closureBorrowAll_` but NOT `closureBorrowRetainEligible_`, so its +1
//     (the just-emitted retain) simply leaks — safe.
//
// The producer side (`closureReleaseEligible_`) is already handled by the
// dedicated block immediately above `armStringLocalRefcount` in `lowerLocalDecl`
// (with its `consumeLastLambdaCapturedCells()` ordering with the captured-cell
// dispose); this helper handles ONLY the borrow side. Both share the same
// `closureReleaseEligibleFn_` token gate so a body the collector did not walk
// stays inert — its locals just leak (never double-freed). A producer-bound
// local is NOT in `closureBorrowAll_` and so is NOT retained here (its single
// producer reference is transferred into the slot, the existing producer arm
// releases it). Disjoint with the producer arm by construction.
//
// Reassign edge: a `var` may be overwritten by a later `:=`. That is the same
// edge the producer side handles (and the string side before it) — the
// existing `closureReleaseEligible_` arm in `lowerLocalDecl` does NOT arm a
// reassign-time release either, so a reassigned borrow local's drop-on-overwrite
// also relies on the slot's bind-time retain being the +1 reference the envdtor
// sees. Leaving this gap closed-but-not-overwritten is consistent with the
// sibling producer / string paths.
void Emitter::armClosureLocalRefcount(const void* declNode,
                                     llvm::AllocaInst* slot, llvm::Value* v) {
    if (!v || !v->getType()->isPointerTy()) return;
    // #9543 step P0.2: as in armStringLocalRefcount.
    if (disposeStack_.empty()) {
        reportManagedValueDefect(
            ctx_.diagnostics(), fullExprLoc_,
            "a local's cleanup is armed where no scope is open");
        return;
    }
    // Gated on the analyzed function: a body no pin names is not walked, so the
    // eligibility sets are empty for its locals — they just leak (never
    // double-freed). `collectClosureReleaseEligible` classified THIS function's
    // `var` closure locals into the two sets (`closureBorrowAll_` for the
    // borrow side, `closureReleaseEligible_` for the producer side); this helper
    // only acts on members of the borrow-side set, so it never fires on a
    // producer-bound closure local or a non-closure pointer local. Mirrors
    // `armStringLocalRefcount`'s gating on `stringReleaseEligibleFn_` exactly.
    if (currentFn_ != closureReleaseEligibleFn_) return;
    // BORROW closure local: retain so the slot owns an independent +1. A
    // producer-bound local is NOT in closureBorrowAll_ and so is NOT retained
    // here (its single producer reference is transferred into the slot, and the
    // dedicated producer arm in lowerLocalDecl releases it at scope end).
    if (closureBorrowAll_.count(declNode))
        refs_->emitClosureRetain(v);
    // Release at scope end iff the local was proven NON-escaping via
    // closureBorrowRetainEligible_. An escaping borrow local is in
    // closureBorrowAll_ (it was just retained above) but NOT in
    // closureBorrowRetainEligible_ — its +1 simply leaks, safe.
    if (closureBorrowRetainEligible_.count(declNode)) {
        Disposal d{slot, nullptr};
        d.closureRelease = true;
        disposeStack_.back().push_back(d);
    }
}


void Emitter::armValueLikeChoiceStrRelease(const void* declNode,
                                           llvm::AllocaInst* slot,
                                           const ast::Node* ld) {
    // fix #2115 / §28.9 / §35.4: register the scope-end managed-payload release
    // of a value-like choice local. The slot store itself is performed by the
    // caller (lowerLocalDecl). Eligibility has TWO gates, both pre-computed by
    // collectStringReleaseEligible for THIS function body:
    //   (1) valueLikeChoiceLocalMintsStringPayload — the local is a value-like
    //       choice whose initializer is a choice construction every string
    //       payload arg of which is a +1 producer or a literal (the slot owns
    //       +1 on the active case's strings); and
    //   (2) the StringEscapeWalker proved the value never escapes (no copy /
    //       return / capture / case-match / arg-pass — a second release through
    //       an alias would double-free), recorded in
    //       valueLikeChoiceStrReleaseEligible_.
    // Gated on stringReleaseEligibleFn_ (the same analyzed-function contract as
    // the string set): a body no pin names is not walked, so its choice locals
    // just leak (never double-freed — the safe direction). fix #2817 widened the
    // set of pinned bodies; see stringReleaseEligibleFn_'s declaration.
    if (!slot || !ld) return;
    // fix #6170 step 2 (§28.9 / §35.4, v0.338): an armed COPY (`var b := a;`)
    // retains the whole value at bind, so it owns its own reference and the
    // source's escape walk treats the copy as a read (`choiceOwnerAliases`).
    // Emitted BEFORE every arming gate below and keyed on set membership
    // alone: if a gate then declines to register the release, the retain is a
    // leak, never a release without a retain.
    //
    // fix #7316 / §28.10 (v0.344): the retain-at-bind of the `using var`
    // SPELLING of that copy (`using var b := a;`). The classification call
    // takes the `allowUsingVar` opt-in, exactly as the scope-end registration
    // below does, so the two spellings of the copy retain and release
    // symmetrically — §28.10: "the only effect is the reassignability
    // restriction" (spec §28.10), so the runtime lifetime of the
    // `using var` copy must be the plain-`var` copy's. The `await using var`
    // spelling stays refused: the mint refuses it (§28.12 owns that spelling,
    // #7306), and the eligibility membership gate above never admits it.
    if (valueLikeChoiceStrReleaseEligible_.count(declNode) &&
        valueLikeChoiceLocalIsCopy(ld)) {
        if (const sema::TypeRef* crt =
                valueLikeChoiceLocalMintsStringPayload(
                    ld, /*retainedArgs=*/nullptr, /*allowUsingVar=*/true);
            crt && crt->declaration)
            emitValueLikeChoiceActiveCaseStrRelease(slot, crt->declaration,
                                                    crt, /*retain=*/true);
    }
    if (disposeStack_.empty()) return;
    if (emittingDisposerBody_) return;  // a disposer walks fields directly
    if (currentFn_ != stringReleaseEligibleFn_) return;
    if (!valueLikeChoiceStrReleaseEligible_.count(declNode)) return;
    // fix #7305 / §28.10 (v0.344): `allowUsingVar` — the `using var` SPELLING
    // of a value-like choice local is armed here exactly as its plain-`var`
    // twin is (§28.10: "the only effect is the reassignability restriction" —
    // the runtime lifetime must be the same). The membership gate above is
    // what admits the spelling: a `using var` local that the escape walk did
    // not clear never reaches this line.
    const sema::TypeRef* rt = valueLikeChoiceLocalMintsStringPayload(
        ld, /*retainedArgs=*/nullptr, /*allowUsingVar=*/true);
    if (!rt || !rt->declaration) return;  // defensive — eligibility is stale
    Disposal d{slot, nullptr};
    d.valueLikeChoiceStrRelease = true;
    d.valueLikeChoiceStrReleaseTy = rt->declaration;
    d.valueLikeChoiceStrReleaseRef = rt;  // instantiated (genericArgs) — for the
                                          // specialized-struct substitution
    disposeStack_.back().push_back(d);
}

// fix #6170 step 2 (§28.9 / §35.4, v0.338): make a freshly lowered §35.3
// case construction `nv` (of `e`) an owner of its strings with the fewest
// retains: a +1 producer or a literal argument already is one, so only the
// remaining (borrowed) string payload arguments are retained, read straight
// out of the constructed value. Returns false (nothing emitted) when `e` is
// not a positional construction of `rt`'s choice, so the caller retains the
// whole value instead. Mirrors valueLikeChoiceLocalMintsStringPayload's
// classification of the same arguments.
bool Emitter::retainValueLikeChoiceConstructionBorrows(
        const ast::Expr* e, llvm::Value* nv, const sema::TypeRef* rt) {
            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    auto* call = dynamic_cast<const ast::CallExpr*>(e);
    if (!call || !call->callee || !nv || !rt || !rt->declaration) return false;
    auto* cc = dynamic_cast<sema::ChoiceCaseSymbol*>(
        ctx_.exprSymbol(*call->callee));
    if (!cc || !cc->caseDecl || cc->parent != rt->declaration) return false;
    for (const auto& a : call->args)
        if (!a.name.empty()) return false;
    std::size_t tag = 0;
    if (!choiceCaseByName(rt->declaration, cc->name, &tag)) return false;
    for (std::size_t i = 0; i < cc->caseDecl->payload.size(); ++i) {
        const ast::Param& pf = cc->caseDecl->payload[i];
        if (!pf.type) continue;
        const sema::TypeRef* ft = common::substitutedChoicePayloadType(
            pf, rt->declaration, rt, ctx_);
        if (!ft || ft->kind != sema::TypeRef::Kind::Primitive ||
            ft->primitive != sema::PrimitiveType::String)
            continue;
        const ast::Expr* arg = i < call->args.size() && call->args[i].value
                                   ? call->args[i].value.get()
                                   : nullptr;
        if (arg && (isPlusOneStringProducer(arg) ||
                    dynamic_cast<const ast::StringLiteralExpr*>(arg) ||
                    dynamic_cast<const ast::VerbatimStringExpr*>(arg)))
            continue;
        refs_->emitStringRetain(builder_.CreateExtractValue(
            nv, {1 + (unsigned)tag, (unsigned)i}, "vlcrb.str"));
    }
    return true;
}

// fix #6170 step 2 (§28.9 / §35.4, v0.338): `x := e;` where x is an ARMED
// value-like choice local (an owner, valueLikeChoiceStrReleaseEligible_). The
// slot owns +1 on its active case's strings, so a reassignment must give the
// new value its own references and drop the old ones: lower e, retain the new
// value's active-case strings, release the old value's, then store. The order
// keeps `x := x;` and `x := P.Ok(<payload of x>)` sound (the retain lands
// before the release). The escape walk admits exactly these assignments
// (`choiceOwnerAliases`: plain `:=`, outside a lambda), so this must fire for
// every one of them — a membership hit with no usable slot is reported as an
// internal error instead of falling back to a store without the retain.
bool Emitter::lowerValueLikeChoiceLocalReassign(const ast::AssignmentStmt& as) {
    if (as.op != ":=" || !as.target || !as.value) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(as.target.get());
    if (!id) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc || !loc->decl) return false;
    const void* declNode = static_cast<const void*>(loc->decl);
    if (!valueLikeChoiceStrReleaseEligible_.count(declNode)) return false;
    const sema::TypeRef* rt = valueLikeChoiceLocalMintsStringPayload(loc->decl);
    if (!rt || !rt->declaration) return false;  // not a choice owner local
    llvm::AllocaInst* slot = localSlot(*as.target);
    if (!slot) {
        ctx_.diagnostics().report(
            Severity::Error, as.span.begin,
            "internal: value-like choice owner local has no slot (#6170)");
        return true;
    }
    const ast::Expr* const outerConstruction =
        std::exchange(ownerTakenConstruction_, as.value.get());
    llvm::Value* nv = lowerExpr(*as.value);
    ownerTakenConstruction_ = outerConstruction;
    if (!nv) return true;  // lowering already reported
    retainValueLikeChoiceValue(as.value.get(), nv, rt);
    emitValueLikeChoiceActiveCaseStrRelease(slot, rt->declaration, rt,
                                            /*retain=*/false);
    builder_.CreateStore(nv, slot);
    return true;
}

// fix #6170 step 2/3 (§28.9 / §35.4, v0.338): give the value `nv` (lowered
// from `e`) its own references. A positional construction already owns its +1
// producers and literals, so only its borrowed string args are retained;
// anything else (a copy, a field read, a call result) is retained whole.
void Emitter::retainValueLikeChoiceValue(const ast::Expr* e, llvm::Value* nv,
                                         const sema::TypeRef* rt) {
    if (!nv || !rt || !rt->declaration) return;
    if (retainValueLikeChoiceConstructionBorrows(e, nv, rt)) return;
    llvm::AllocaInst* tmp = entryAlloca(nv->getType());
    builder_.CreateStore(nv, tmp);
    emitValueLikeChoiceActiveCaseStrRelease(tmp, rt->declaration, rt,
                                            /*retain=*/true);
}

// fix #6170 step 3 (§28.9 / §35.4, v0.338) — see the declaration. The field a
// bare name or member access reads, when it is a candidate of the scan.
const sema::Symbol* Emitter::valueLikeChoiceFieldCandidateOf(
        const ast::Expr* e) {
    if (!e) return nullptr;
    if (!dynamic_cast<const ast::IdentifierExpr*>(e) &&
        !dynamic_cast<const ast::MemberAccessExpr*>(e))
        return nullptr;
    auto* fs = dynamic_cast<const sema::FieldSymbol*>(ctx_.exprSymbol(*e));
    if (!fs) return nullptr;
    if (!valueLikeChoiceFieldScanDone_) collectValueLikeChoiceFieldOwners();
    return valueLikeChoiceFieldCandidates_.count(fs) ? fs : nullptr;
}

const sema::TypeRef* Emitter::valueLikeChoiceFieldOwnerType(
        const sema::Symbol* m) {
    if (!m) return nullptr;
    if (!valueLikeChoiceFieldScanDone_) collectValueLikeChoiceFieldOwners();
    if (!valueLikeChoiceFieldOwners_.count(m)) return nullptr;
    const sema::TypeRef* rt = resolveTypeParamRef(recordMemberType(m));
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration)
        return nullptr;
    return rt;
}

const sema::TypeRef* Emitter::valueLikeChoiceFieldOwnerRead(
        const ast::Expr* e) {
    const sema::Symbol* m = valueLikeChoiceFieldCandidateOf(e);
    return m ? valueLikeChoiceFieldOwnerType(m) : nullptr;
}

// fix #6170 step 3 (§28.9 / §35.4, v0.338): `<field> := v` on an admitted
// field. The field owns its value's strings: retain the new value (its
// borrowed construction args only, or the whole value), release the value the
// slot held, store. Retain-before-release keeps `F := F` sound. The scan
// admits a field only when every write to it is an assignment statement or
// its declaration initializer, so this is the only store an admitted field's
// slot ever receives after construction (the slot starts zeroed, which the
// release walk reads as tag 0 with null strings — a no-op).
bool Emitter::lowerValueLikeChoiceFieldStore(const ast::Expr& target,
                                             llvm::Value* fieldAddr,
                                             llvm::Value* newVal,
                                             const ast::Expr* valueExpr) {
    if (!fieldAddr || !newVal) return false;
    const sema::Symbol* m = valueLikeChoiceFieldCandidateOf(&target);
    const sema::TypeRef* rt = valueLikeChoiceFieldOwnerType(m);
    if (!rt) return false;
    {
        TypeSubstitution::Scope subst(subst_, recordBindings(rt));
        if (newVal->getType() != choiceStruct(rt->declaration)) {
            ctx_.diagnostics().report(
                Severity::Error, target.span.begin,
                "internal: value-like choice field store has an unexpected "
                "value type (#6170)");
            return true;
        }
    }
    retainValueLikeChoiceValue(valueExpr, newVal, rt);
    emitValueLikeChoiceActiveCaseStrRelease(fieldAddr, rt->declaration, rt,
                                            /*retain=*/false);
    builder_.CreateStore(newVal, fieldAddr);
    return true;
}

// #422 / §27.5 / §28.9: is `init` a codegen-internal +1 closure producer?
// A LambdaExpr, or a method reference used as a VALUE (a bare IdentifierExpr or
// a MemberAccessExpr whose resolved symbol is a MethodSymbol, where the static
// type of the expression is a function type — i.e. the method is referenced, not
// called). Both lower to a fresh calloc'd rc=1 closure cell (lowerLambda /
// makeMethodThunk) that codegen owns end-to-end, so binding the result to a
// local consumes its single reference. A closure-returning CALL is deliberately
// NOT included: the callee may hand back a function value WITHOUT a fresh +1
// (e.g. returning a closure stored in a field, or a method-reference parameter),
// so caller-side release of a call result could free a value the callee still
// references (UAF). Restricting to lambda/method-reference producers keeps the
// producer/consumer balance entirely inside codegen.
// fix #3402 (§21.1 / §27.5 / §28.9, v0.283): see the declaration in
// LlvmBackend_impl.hpp. The one place the LocalDecl / LocalConstDecl split is
// decoded. §21.1 gives a runtime `const` its own AST node (LocalConstDecl) with
// differently-named fields (`value` where a `var` has `initializer`), and no
// `isUsing` at all — a `const` is never a `using var`, by grammar (A.6) and by
// §21.1's ownership rule, so the view reports isUsing=false for it. Any other
// node yields an all-null view.
Emitter::LocalDeclInitView Emitter::localDeclInitView(const ast::Node* n) {
    if (auto* ld = dynamic_cast<const ast::LocalDecl*>(n))
        return {ld->initializer.get(), ld->type.get(), ld->isUsing};
    if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(n))
        return {lc->value.get(), lc->type.get(), false};
    return {};
}


// fix #8763 (follow-up, §27.5 / §28.9, v0.359): the SHARED predicate for
// "a read of this property hands the reader a +1 closure reference".
//
// #8763 gave the FUNCTION-TYPED block getter a protocol: the getter's
// `return` either TRANSFERS the returned local's +1 to the reader or
// RETAINS one reference for the reader (a BORROW — a field's closure), and
// the reader's own scope-end release is what discharges it. This predicate is
// the ONE place that decides whether a given property read is on that
// protocol, so the producer side (`isPlusOneClosureProducer` — "the reader
// owns this reference") and the discharge side (the read sites that must
// GIVE the reference back: a direct call, a discarded read) can never
// disagree.
//
// The GATES are the ones #8763 established, unchanged:
//   * not an indexer (an indexer getter is a different emitter);
//   * not slot-dispatched (`propGetSlot_` / `ifacePropertyGetIndex_`): a
//     virtual or interface read runs the OVERRIDE's getter, a different body,
//     whose mint this classification cannot see;
//   * the declared type is a non-nullable function type (the getter's own
//     mint is keyed on the same resolved type);
//   * the getter is the BLOCK form, whose body is emitted out of line. The
//     EXPRESSION-bodied form is lowered in the READER's frame and keeps the
//     borrow classification (its read face is not this getter's out-of-line
//     protocol).
bool Emitter::blockGetterMintsClosureRef(
        const sema::PropertySymbol* ps) const {
    if (!ps || ps->isIndexer) return false;
    if (propGetSlot_.count(ps) || ifacePropertyGetIndex_.count(ps))
        return false;
    // fix #8763 (fix-forward 2, §28.9, v0.359): the AST side of the property
    // comes from the SHARED accessor `propertyDeclOf`
    // (LlvmBackend_Assign.cpp), which is where this TU's own class-3 read
    // (`dynamic_cast<const ast::PropertyDecl*>(ps->decl)`) lives — so the
    // imported-symbol ratchet (`scripts/check_imported_symbol_reads.py`,
    // umbrella #3152) does not count a SECOND one here. That ratchet
    // baselines the count PER FILE, and the #8763 pair's own copy of this
    // predicate pushed `LlvmBackend_Setup.cpp` one read over its baselined
    // count (16 → 17) with no `// SEAM-DEBT` marker to justify the rise;
    // going through the shared accessor keeps the count at 16 and adds no
    // debt.
    const ast::PropertyDecl* pd = propertyDeclOf(ps);
    if (!pd || !pd->type) return false;
    const sema::TypeRef* pty = ctx_.resolvedType(*pd->type);
    if (!pty || pty->kind != sema::TypeRef::Kind::Function || pty->nullable)
        return false;
    bool sawBlockGetter = false;
    for (const auto& acc : pd->accessors) {
        if (acc.isSet) continue;
        if (acc.bodyKind != ast::PropertyAccessorBodyKind::Block)
            return false;
        sawBlockGetter = true;
    }
    return sawBlockGetter;
}

// fix #8981 (§23.2, v0.359): the getter BODY of an EXPRESSION-bodied
// function-typed property — the property-level `property P: T => expr;` of
// §23.2, or an accessor's `get => expr;` inside a block-form property.
// Null for a BLOCK-bodied getter (that is `blockGetterOf`'s body) and for an
// abstract accessor (no body at all).
static const ast::Expr* exprGetterBodyOfDecl(const ast::PropertyDecl* pd) {
    if (!pd) return nullptr;
    if (pd->bodyKind == ast::PropertyBodyKind::Expression)
        return pd->exprBody.get();
    if (pd->bodyKind == ast::PropertyBodyKind::Block) {
        for (const auto& acc : pd->accessors) {
            if (acc.isSet) continue;
            if (acc.bodyKind == ast::PropertyAccessorBodyKind::Expression)
                return acc.exprBody.get();
            // A BLOCK-bodied accessor is the other predicate's business.
            return nullptr;
        }
    }
    return nullptr;
}

// fix #8763 (follow-up, §27.5 / §28.9, v0.359): the READ-SIDE twin of
// `blockGetterMintsClosureRef` — "this EXPRESSION is a property read whose
// getter hands the reader a +1 reference".
//
// Both spellings of the read are admitted: the qualified `obj.P`
// (MemberAccessExpr) and the BARE / implicit-`this` `P` (IdentifierExpr).
// The `?.` spelling (NullCondMemberExpr) is admitted for the
// EXPRESSION-bodied getter ONLY (fix #8981, below): the `?.` read of a
// BLOCK-bodied getter is a BORROW — that getter is emitted out of line and
// its `mintReaderRef = false` variant does not mint the reader's reference
// at all (#8763's fix-forward 2) — so admitting that spelling would release
// a reference nobody minted.
//
// fix #8981 (§23.2 / §27.5 / §28.9, v0.359): the EXPRESSION-bodied getter
// joins the protocol, and with it the `?.` spelling of THAT form.
//
// THE DEFECT. #8763's protocol covers the BLOCK-bodied getter, whose body is
// emitted OUT OF LINE (`ensurePropertyBlockGetter`): the getter hands the
// reader ONE reference and the read sites give it back. The
// EXPRESSION-bodied getter (§23.2 `property P: T => expr;`) has no frame of
// its own — §23.2's body is INLINED in the READER's frame
// (`computedGetterOf` → `lowerExpr(*getter)`, LlvmBackend_Exprs.cpp) — so a
// LAMBDA-LITERAL body allocates its closure cell THERE, in the reader. The
// reader therefore holds a +1 that no read site gave back: the binding local
// is not a producer candidate (no scope-end release), the discarded-read
// sites did not fire, and the direct-call site did not fire.
//
// MEASURED on this fix's parent (b916d130b), 200 reads of
// `property EP: (int) -> int => lambda(x: int) => x + 2;`:
// "SUMMARY: AddressSanitizer: 14400 byte(s) leaked in 400 allocation(s)" —
// 72 B per read (the 64 B cell + its 8 B env), one per read, unbounded. The
// BLOCK-bodied twin of every one of those probes is clean.
//
// WHY THE `?.` SPELLING JOINS **THIS** FORM ONLY. The `?.` read of a
// BLOCK-bodied getter is a BORROW: that getter is emitted out of line and
// `ensurePropertyBlockGetter`'s `mintReaderRef = false` variant does not
// mint the reader's reference at all (#8763's fix-forward 2), so admitting
// the `?.` spelling there would release a reference nobody minted. The
// EXPRESSION-bodied getter has no such variant: its production happens in the
// reader's own frame, so the reader's +1 is the reader's to give back,
// whichever spelling produced it. §7.5's lift makes the VALUE nullable, and
// the nullable function value is a PLAIN pointer in the generated IR
// (null = null), so the discharge sites release it exactly as they release
// the non-nullable one.
//
// The `?.` READ's own value is nullable, so the binding local that takes it
// owns a NULLABLE function value; the closure-local candidate walk admits a
// producer-initialized local of any function type (the nullable gate is on
// the BORROW arm, not on the producer arm), and `bz_closure_release` is
// null-safe — so the `?.` read's reference is discharged exactly once.
bool Emitter::propertyReadMintsClosureRef(const ast::Expr* e) const {
    if (!e) return false;
    const bool safeNav =
        dynamic_cast<const ast::NullCondMemberExpr*>(e) != nullptr;
    if (!safeNav && !dynamic_cast<const ast::MemberAccessExpr*>(e) &&
        !dynamic_cast<const ast::IdentifierExpr*>(e))
        return false;
    auto* ps = dynamic_cast<sema::PropertySymbol*>(ctx_.exprSymbol(*e));
    if (!ps) return false;
    // The BLOCK form's out-of-line protocol — the `?.` spelling does NOT
    // read it (that getter does not mint; see the header above).
    if (!safeNav && blockGetterMintsClosureRef(ps)) return true;
    // fix #8981: the EXPRESSION-bodied form's inlined production — "this
    // property's getter is an EXPRESSION whose value is a fresh +1 closure
    // production, and the read hands the reader that reference".
    //
    // WHY IT IS A SEPARATE QUESTION. The BLOCK form's reference is minted by
    // the getter, OUT OF LINE, and handed over (`blockGetterMintsClosureRef`).
    // The EXPRESSION form's reference is minted by the getter's BODY, IN LINE,
    // in the reader's own frame — §23.2's body is lowered by `lowerExpr` in
    // the reader (`computedGetterOf` → `lowerExpr(*getter)`,
    // LlvmBackend_Exprs.cpp). The reader owns it either way, so the
    // reader-side discharge is the same question in both forms; only the
    // place the cell is allocated differs.
    //
    // THE GATES (the BLOCK form's, unchanged):
    //   * not an indexer (an indexer getter is a different emitter);
    //   * not slot-dispatched (`propGetSlot_` / `ifacePropertyGetIndex_`): a
    //     virtual or interface read runs the OVERRIDE's getter, a different
    //     body, whose mint this classification cannot see;
    //   * the declared type is a function type. A NULLABLE function type is
    //     admitted for THIS form (fix #9307, below); the BLOCK form's own
    //     nullable gate lives in `blockGetterMintsClosureRef` and is not
    //     touched.
    // Plus the two that make this form ITS OWN:
    //   * the getter body is an EXPRESSION (the property-level `=> expr` of
    //     §23.2 or an accessor's `get => expr`), not a block body (that is
    //     the other predicate's business);
    //   * that body is a +1 closure PRODUCTION — a lambda literal, a method
    //     reference, or a call to a user method whose declared return type is
    //     a function type. A body that reads a FIELD's closure is a BORROW:
    //     the field keeps that reference and the read mints nothing, so
    //     admitting it here would release a reference the field owns.
    if (ps->isIndexer) return false;
    if (propGetSlot_.count(ps) || ifacePropertyGetIndex_.count(ps))
        return false;
    const ast::PropertyDecl* pd = propertyDeclOf(ps);
    if (!pd || !pd->type) return false;
    const sema::TypeRef* pty = ctx_.resolvedType(*pd->type);
    // fix #9307 (§28.9 / §27.5 / §7.5, v0.359): the declared type MAY be a
    // NULLABLE function type. The EXPRESSION-bodied getter is inlined in the
    // reader's frame, so a lambda-literal body allocates its closure cell
    // THERE and the reader owns that +1 whatever the declared nullability is
    // (§28.9: every function value holder releases exactly one reference). The
    // "no owner for a closure reference" reason of #8763's fix-forward 2 is
    // the BLOCK getter's (its `mintReaderRef = false` variant), which returned
    // above and never reaches this line. The nullable function value is a
    // plain pointer (null = null) and `bz_closure_release` is null-safe, so
    // the discharge sites release it exactly as they release the non-nullable
    // one (the `?.` comment above says the same).
    if (!pty || pty->kind != sema::TypeRef::Kind::Function) return false;
    const ast::Expr* body = exprGetterBodyOfDecl(pd);
    if (!body) return false;
    // fix-forward #8981 (§23.2, §28.9, v0.359): a getter body that reads a
    // function-typed property reaches this predicate again through
    // `isPlusOneClosureProducer`; a cycle (A => B, B => A, or a guarded
    // self-read) must terminate. A property already being classified answers
    // "does not mint": the conservative side (at worst a leak, never a
    // double free).
    if (!mintsClassifying_.insert(ps).second) return false;
    const bool r =
        isPlusOneClosureProducer(body) || isUserMethodClosureReturnCall(body);
    mintsClassifying_.erase(ps);
    return r;
}

bool Emitter::isMixedArmClosureConditional(
        const ast::ConditionalExpr* cond) const {
    if (!cond || !cond->thenValue || !cond->elseValue) return false;
    // The MERGE must be a function value: §27.6 (v0.359) forms a method
    // reference as a function value and §28.9 (v0.359) puts the backing
    // closure object under the runtime's lifetime, so only a function-typed
    // result carries a closure cell to discharge.
    const sema::TypeRef* rt = ctx_.exprType(*cond);
    if (!rt || rt->kind != sema::TypeRef::Kind::Function) return false;
    const bool thenP = isPlusOneClosureProducer(cond->thenValue.get());
    const bool elseP = isPlusOneClosureProducer(cond->elseValue.get());
    // MIXED means EXACTLY ONE arm mints a fresh +1 cell. Both producers is
    // #9170's shape (already a producer); neither producer is a pure borrow
    // merge (no cell to discharge).
    if (thenP == elseP) return false;
    // The NON-producer arm must be a shape that carries NO reference of its
    // own, so that retaining it in its own block mints exactly the one +1 the
    // merge needs:
    //   * a `throw` arm — it DIVERGES, so it produces no value at all and the
    //     merge is the producer arm's +1 on every path;
    //   * a `null` literal — its value is null and `bz_closure_retain` is
    //     null-safe, so the retain is a no-op and the merge is "null or the
    //     producer's +1";
    //   * a closure-typed BORROW — a read of a LOCAL, a PARAMETER or a FIELD.
    //     The source owns the reference and the merge borrows it, so the
    //     retain mints the merge's own +1 and the source's reference is
    //     untouched.
    // A closure-returning CALL is NOT admitted: `isUserMethodClosureReturnCall`
    // / `isLambdaClosureReturnCall` / `isAwaitedClosureReturnCall` say the
    // callee mints +1 ON RETURN, so retaining it here would mint a second +1
    // the consumer never discharges (a leak). That shape is #8175's.
    //
    // A PROPERTY read is NOT admitted either: what a function-typed property's
    // getter hands over is NOT uniform today — a getter returning a stored
    // value yields a BORROWED pointer, a getter returning a fresh lambda
    // yields a +1 minted in the READER's frame (#8481's open seam, tracked
    // there). Retaining such a read would mint a reference the read may not
    // own. The borrow arm this fix admits is therefore exactly the shape
    // #9257 names: a function-typed local, a parameter, a field, a `null`
    // literal, or a diverging `throw`.
    const ast::Expr* borrowArm =
        thenP ? cond->elseValue.get() : cond->thenValue.get();
    // fix-forward #9257 (§17.12, v0.359): the null-forgiving `!` is
    // transparent — `gq!` yields `gq`'s own pointer (a borrow of the same
    // reference, null-checked), so a `!`-wrapped local / parameter / field
    // is the same borrow arm and takes the same per-arm retain.
    // fix #9479 (§28.9 / §28.14, v0.360): the `!` is peeled by the ONE shared
    // helper (`peelPostfixBang`), the same helper the new
    // `isPlusOneClosureProducerPeelingBang` uses — so the discharge sites
    // cannot drift apart in the one thing they must agree on.
    borrowArm = expr_queries::peelPostfixBang(borrowArm);
    if (!borrowArm) return false;
    if (dynamic_cast<const ast::ThrowExpr*>(borrowArm)) return true;
    if (dynamic_cast<const ast::NullLiteralExpr*>(borrowArm)) return true;
    if (isUserMethodClosureReturnCall(borrowArm) ||
        isLambdaClosureReturnCall(borrowArm) ||
        isAwaitedClosureReturnCall(borrowArm))
        return false;
    if (!dynamic_cast<const ast::IdentifierExpr*>(borrowArm) &&
        !dynamic_cast<const ast::MemberAccessExpr*>(borrowArm))
        return false;
    sema::Symbol* sym = ctx_.exprSymbol(*borrowArm);
    if (!sym) return false;
    if (!dynamic_cast<sema::LocalSymbol*>(sym) &&
        !dynamic_cast<sema::ParameterSymbol*>(sym) &&
        !dynamic_cast<sema::FieldSymbol*>(sym))
        return false;
    const sema::TypeRef* at = ctx_.exprType(*borrowArm);
    return at && at->kind == sema::TypeRef::Kind::Function;
}

// fix-forward #9257 (§28.9 / §28.3.11, v0.359): see the declaration. A
// conditional that `isPlusOneClosureProducer` calls a producer OWNS one
// reference on every path (a producer arm's fresh cell, or a mixed shape's
// per-arm retain of its borrow arm), and §28.9 puts that closure object under
// the runtime's lifetime: an expression that only USES the merge — invokes
// it, or compares it — must release it once used, as the chain-call arm
// already releases a closure-returning call's result.
//
// fix-forward 2 #9257: the question is the PRODUCER question, not the
// narrower "is it mixed?" one. A mixed conditional is itself a producer, so a
// conditional with a mixed conditional as one arm and a producer as the other
// — `(if c then P else (if d then Q else g))` — is a BOTH-PRODUCER merge,
// which is not "mixed". Its inner arm still retains `g` on the borrow path,
// so asking "mixed?" here left that retain unreleased. MEASURED on the first
// fix-forward (`bezelc --sanitize=address`, 200 iterations, `g` minted per
// iteration): the direct invocation leaked 200 allocations where the base
// leaked 0; the `= g` comparison likewise. Asking the producer question also
// releases a plain both-producer merge `(if c then P else Q)(5)`, whose fresh
// cell nothing released before (#8892's direct-call shape).
// fix #9479 (§28.9 / §28.14, v0.360): the `!` is peeled by the ONE shared
// helper (`peelPostfixBang`), the same helper the new
// `isPlusOneClosureProducerPeelingBang` uses — so the discharge sites cannot
// drift apart in the one thing they must agree on.
bool Emitter::isPlusOneClosureConditionalOperand(const ast::Expr* e) const {
    e = expr_queries::peelPostfixBang(e);
    // fix #9639 (§19.2 / §28.9, v0.360): a producer `case` join is the same
    // kind of operand (one merged reference the consumer discharges once).
    if (auto* ce = dynamic_cast<const ast::CaseExpr*>(e))
        return isPlusOneClosureProducer(ce);
    auto* cond = dynamic_cast<const ast::ConditionalExpr*>(e);
    return cond && isPlusOneClosureProducer(cond);
}

// fix #9479 (§28.9 / §28.14, v0.360): the PRODUCER question, asked THROUGH the
// null-forgiving `!`.
//
// THE `!` IS TRANSPARENT (§17.12): `e!` yields `e`'s own pointer (a
// null-checked borrow of the same reference), so a producer behind a `!` is
// the producer it wraps. #9257 (v0.359) NORMALIZED the mixed merge to +1 —
// `lowerConditional` RETAINS the borrow arm in its own block — so the merge
// carries one reference of its OWN on every path, and a CONSUMER discharges
// it once. Three discharge sites asked a `!`-peeping question
// (`isPlusOneClosureConditionalOperand`); the ARGUMENT position asked the
// PLAIN `isPlusOneClosureProducer`, which does not peel — so a `!`-wrapped
// mixed merge passed as a call argument was never recognized as a producer
// and its reference was stranded (issue #9479: 12800 B / 200 allocations over
// 200 iterations of the issue's own repro).
//
// ONE PEEL, FOUR SITES. The peel itself is the shared helper
// (`peelPostfixBang`) that `isPlusOneClosureConditionalOperand`, this
// predicate and `isMixedArmClosureConditional` all use, so the four
// discharge sites cannot drift apart in the one thing they must agree on —
// whether the `!` is there at all (the #5672 "sibling trap" the codebase's
// own notes warn about).
bool Emitter::isPlusOneClosureProducerPeelingBang(const ast::Expr* e) const {
    e = expr_queries::peelPostfixBang(e);
    return isPlusOneClosureProducer(e);
}

// fix #9553 (§28.9 / §28.3.11 / §28.14, v0.360): the ARGUMENT-position
// question "does this argument expression mint a fresh +1 closure cell that
// the CALL SITE must give back once the call returns?". It is the union of
// the producer predicate (a lambda literal, a method reference, a producer
// conditional/join — `isPlusOneClosureProducerPeelingBang`) and the two
// closure-RETURNING-CALL recognizers (`isUserMethodClosureReturnCall`, a call
// to a user method whose declared return is a function type, and its lambda
// twin `isLambdaClosureReturnCall`) — the same union the closure-local bind
// walk and `exprMintsClosureCell` already read, minus the awaited family
// (its own discharge, #9547).
//
// WHY THE CALL RESULT IS THE CALLER'S TO DROP. A closure-returning call's
// callee transfers its single +1 to the caller (§27.5 / §28.9), exactly as a
// lambda literal's formation does; used directly as an argument it is bound to
// nothing, so it is an unbound owned temporary (§28.3.11) that no scope-end
// release will ever see. The call-bounded, `scoped`, and iterator-callee arms
// of `prepareCallClosureArgRelease` already drop a PRODUCER argument's +1 on
// the grounds that the callee keeps no reference of its own (§28.14: a
// call-bounded callee may not store or return the callback; a `scoped` store
// takes its own retain; an iterator frame takes its own retain), and none of
// those grounds depends on HOW the argument's +1 was minted. A NAMED local is
// an IdentifierExpr, never a CallExpr, so a bound closure is not matched here
// and the local's own scope-end release keeps sole ownership.
bool Emitter::isClosureArgTemporaryPeelingBang(const ast::Expr* e) const {
    e = expr_queries::peelPostfixBang(e);
    return isPlusOneClosureProducer(e) || isUserMethodClosureReturnCall(e) ||
           isLambdaClosureReturnCall(e);
}

bool Emitter::isPlusOneClosureProducer(const ast::Expr* init) const {
    if (!init) return false;
    if (dynamic_cast<const ast::LambdaExpr*>(init)) return true;
    // fix #9811 (§27.6, v0.360): a type-qualified property reference
    // (`string.Length`) lowers as the getter lambda sema formed for it, so it
    // mints exactly the +1 closure a written lambda does.
    if (ctx_.typeQualifiedPropertyRef(init)) return true;
    // fix #8763 (§27.5 / §28.9, v0.359): a read of a FUNCTION-TYPED property
    // whose getter is a BLOCK body yields a +1 closure that the READER owns.
    //
    // The getter is emitted out of line (`ensurePropertyBlockGetter` ->
    // `bz$prop$<name>$get`) and publishes its own declared return type, so
    // its `return` mints the reader's reference exactly as a method's return
    // mints its caller's: the reference either TRANSFERS out of the getter
    // (the returned local owns it — `returnedClosureLocalOwnsPlusOne`) or is
    // RETAINED for the reader (the returned value is a borrow). Either way
    // the reader holds one reference, and the reader's own scope-end release
    // is what discharges it — the protocol the METHOD twin already follows
    // (`isUserMethodClosureReturnCall`), and the one §28.9 leaves open for
    // an accessor ("the implementation reclaims the production; how is not
    // specified").
    //
    // The GATES that keep the two sides in lockstep live in the SHARED
    // predicate `propertyReadMintsClosureRef` (defined above), so the producer
    // side (here) and the discharge side (the read sites that must give the
    // reference back — a direct call, a discarded read) ask the SAME question
    // and cannot disagree.
    //
    // fix #8981 (§23.2 / §28.9, v0.359): that SHARED question is now the
    // UNION of the two getter forms — the BLOCK-bodied getter, whose body is
    // emitted out of line and mints the reader's reference there, and the
    // EXPRESSION-bodied getter (§23.2), whose body is INLINED in the reader's
    // own frame and mints the reader's reference THERE. The read side asks
    // `propertyReadMintsClosureRef`; the producer side asks the SAME
    // predicate (below), so neither side can drift from the other.
    // fix #4040 (§17/§20 if-expression / §28.3 producers arm-meet, v0.294):
    // a `(if c then v1 else v2)` whose two branches are themselves +1 closure
    // producers lowers to a PHI of the two arms' closure pointers
    // (lowerConditional, LlvmBackend_Exprs2.cpp); only the runtime-selected
    // arm's lambda cell is allocated, so the merged value carries exactly one
    // reference. Recognizing this conditional as a single +1 producer lets the
    // LocalDecl's scope-end arming register one `bz_closure_release` for the
    // selected cell, instead of leaking it (issue #4040: 40 B per occurrence,
    // regardless of which arm is selected or whether the local is ever called).
    // The recognition is the closure twin of the `string` `ConditionalExpr` row
    // above — same arm-meet logic, same non-nullable result-type guard
    // (mirroring isPlusOneStringProducer's `rt->nullable` arm gate), same
    // recursive recursion into both arms.
    //
    // Soundness:
    //  (a) only the runtime-selected arm's LambdaExpr runs; the unselected arm
    //      does not allocate a cell, so there is exactly one live reference at
    //      the join;
    //  (b) the consumer (return / assign / bind) treats the merged value as a
    //      single +1 (no extra retain), and the scope-end release fires once
    //      for it — no double-free, no leak;
    //  (c) a nullable result type is declined: the merge of null + closure
    //      pointer is not a uniform +1, and a per-branch release decision is
    //      not what the scope-end arm fires (it fires once for the merged
    //      value). Same gate as the string `ConditionalExpr` row, line for
    //      line; the original #4005 rejection test's "else" arm uses an
    //      owned-borrow lambda and is unaffected because the conditional here
    //      has two +1 producer arms.
    //  (d) the case where ONE arm is a +1 producer and the other is a borrow
    //      (e.g. `(if c then lambda() => new R() else lambda() => b)`) is
    //      rejected by #4005 itself at compile time — the borrow arm makes the
    //      whole conditional non-producer — so by the time we get here, sema
    //      has rejected programs that would be unsound; this predicate's
    //      recursion still recurses through both arms and answers false, in
    //      lockstep with the rule itself.
    // fix #9170 (§27.6 / §28.9 / §20 / §28.3, v0.359): the RESULT-TYPE gate
    // below was too strong for a conditional whose arms are BARE method
    // references. §27.6 forms a method reference as a FUNCTION VALUE, but
    // sema DEFERS a bare method reference's Function type to the
    // call-resolution slice (`ExprTC::resolveOverload` leaves exprType unset
    // for a bare reference — see the MethodSymbol arm below), and §20's
    // `typeConditional` takes each arm's type: both arms' types are unset, so
    // `(if c then P else Q)` has NO expression type AT ALL. The gate therefore
    // declined the whole shape, and the consumer that owns the merged cell —
    // the eager §5 operator's call-site release, the local's scope-end
    // release, a call-bounded function-typed formal's post-call release — never
    // discharged it. MEASURED on r30-c1 @ 026db0dab (`bezelc
    // --sanitize=address`, the issue's own repro over 200 iterations):
    // "AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)" — one
    // 64 B cell per call, with the program's OUTPUT correct (4400).
    //
    // WHY THE ARMS DECIDE WHEN THERE IS NO TYPE. A conditional of two +1
    // producers MINTS EXACTLY ONE CELL: only the runtime-selected arm runs,
    // so only its cell is allocated, and lowerConditional merges the two arms'
    // closure pointers into that one value (the #4040 note above). The merged
    // value is therefore a closure pointer whatever the conditional's STATIC
    // type says — and for two bare method references the static type says
    // NOTHING (§20's "no branch-level target-typing" plus §27.6's deferral).
    // The TYPE-PRESENT branches of the gate are kept unchanged: a nullable
    // result is not a uniform +1, and a non-Function result is not a closure
    // at all.
    //
    // WHY IT CANNOT OVER-RELEASE. Both arms must be producers, so exactly one
    // cell is live at the join and the consumer that owns it discharges it
    // once. A conditional that mixes a producer with a borrow (a
    // function-typed local, a `null` literal, a `throw` arm) answers false
    // here, exactly as it did before — the arms' recursion is unchanged.
    //
    // fix #9257 (§27.6 / §28.9 / §20 / §28.3, v0.359) SUPERSEDES that last
    // sentence for the MIXED shape: a conditional that mixes a producer with a
    // borrow is now a producer too, because `lowerConditional` NORMALIZES its
    // merge to +1 (the borrow arm is retained in its own block, the #1948 /
    // #2200 per-arm mint the `string` result already uses) — so BOTH paths
    // yield the same ownership and the consumer discharges the merge once.
    // The mixed shape's arms' recursion is unchanged; what changed is the
    // MERGE's uniformity, and with it this answer.
    if (auto* cond = dynamic_cast<const ast::ConditionalExpr*>(init)) {
        // fix #9257 (§27.6 / §28.9 / §20 / §28.3, v0.359): a conditional whose
        // arms MIX a +1 producer with a borrow (a closure-typed local, a `null`
        // literal, a diverging `throw`) — see `isMixedArmClosureConditional`.
        // The mixed shape's merge is NORMALIZED to +1 by `lowerConditional`'s
        // per-arm retain (the borrow arm is retained in its own block, exactly
        // as `lowerConditional` retains a borrow arm of a `string` result), so
        // BOTH paths yield the same ownership and this predicate may answer
        // "producer" for it. The per-arm retain and this answer are driven by
        // the SAME helper, so the two halves cannot disagree.
        if (isMixedArmClosureConditional(cond)) return true;
        const sema::TypeRef* rt = ctx_.exprType(*cond);
        // fix-forward 2 #9257 (§28.9 / §17.12, v0.359): a NULLABLE merge of
        // two producers is still one reference when an arm is itself a
        // producer CONDITIONAL — a mixed conditional whose borrow arm is a
        // NULLABLE local or a `null` literal (its type makes this merge
        // nullable) is "null or +1" on every path, and every discharge
        // (`bz_closure_release`) is null-safe. Declining it here left that
        // inner arm's per-arm retain of the borrow (the mixed shape's own
        // mint) unreleased on the borrow path: MEASURED on the first
        // fix-forward, `var f: ((int) -> int)? := (if c then P else
        // (if d then Q else gq))` with `gq` a nullable local leaked one
        // allocation per iteration where the base leaked none. The #4040
        // nullable gate is unchanged for every other both-producer merge.
        const bool armIsProducerConditional =
            dynamic_cast<const ast::ConditionalExpr*>(cond->thenValue.get()) ||
            dynamic_cast<const ast::ConditionalExpr*>(cond->elseValue.get());
        if (rt) {
            if (rt->nullable && !armIsProducerConditional)
                return false;                            // non-nullable only
            if (rt->kind != sema::TypeRef::Kind::Function) return false;
        }
        return isPlusOneClosureProducer(cond->thenValue.get()) &&
               isPlusOneClosureProducer(cond->elseValue.get());
    }
    // fix #9639 (§19.2 / §28.3.4 / §28.9 / §27.6, v0.360): an expression-
    // position `case` whose arms are +1 closure PRODUCERS (a fresh closure
    // literal, a method reference) and BORROWS (a closure-typed local /
    // parameter / field read, an element read of a built-in collection, a
    // `null` literal, a diverging `throw`) is itself a +1 producer — the
    // `case` twin of #9257's mixed `if` conditional.
    //
    // §19.2: "the ownership of the `case` result follows the arm-meet rule of
    // §28.3's producers table — identical to `??` and the `if` expression".
    // The `if` expression's mixed shape is normalized to +1 by a per-arm
    // retain of its borrow arm (`isMixedArmClosureConditional`), so every
    // path yields ONE reference the consumer discharges once. The `case`
    // path had no such answer: a producer arm's fresh 64 B cell was never
    // discharged (a leak), and a borrow arm's value reached the bound local
    // as a bare alias that took no reference of its own, so a read after the
    // source collection's `Clear()` was a heap use-after-free.
    //
    // `lowerCaseExpr` retains every non-producer arm in its own block
    // (the SAME per-arm mint `lowerConditional` applies), and asks THIS
    // predicate for the decision, so the mint and the discharge cannot drift.
    // Every arm must be an expression-bodied arm; an arm whose shape is
    // anything else (a closure-returning call, a property read, a block body)
    // keeps the whole `case` a non-producer, as before.
    if (auto* ce = dynamic_cast<const ast::CaseExpr*>(init)) {
        if (ce->arms.empty()) return false;
        const sema::TypeRef* rt = ctx_.exprType(*ce);
        if (!rt || rt->kind != sema::TypeRef::Kind::Function) return false;
        size_t producers = 0;
        bool nestedJoinArm = false;
        for (const auto& arm : ce->arms) {
            if (arm.bodyKind != ast::CaseArmBodyKind::Expression ||
                !arm.exprBody)
                return false;
            const ast::Expr* body = arm.exprBody.get();
            if (isPlusOneClosureProducer(body)) {
                ++producers;
                if (dynamic_cast<const ast::CaseExpr*>(body) ||
                    dynamic_cast<const ast::ConditionalExpr*>(body))
                    nestedJoinArm = true;
                continue;
            }
            // A non-producer arm must carry NO reference of its own, so the
            // per-arm retain mints exactly the one +1 the merge needs.
            const ast::Expr* b = expr_queries::peelPostfixBang(body);
            if (!b) return false;
            if (dynamic_cast<const ast::ThrowExpr*>(b) ||
                dynamic_cast<const ast::NullLiteralExpr*>(b))
                continue;
            if (isUserMethodClosureReturnCall(b) ||
                isLambdaClosureReturnCall(b) || isAwaitedClosureReturnCall(b))
                return false;
            if (dynamic_cast<const ast::IndexExpr*>(b)) {
                // An element of a built-in collection; a user indexer is a
                // call, which mints its own reference.
                if (ctx_.exprSymbol(*b) != nullptr) return false;
            } else if (dynamic_cast<const ast::IdentifierExpr*>(b) ||
                       dynamic_cast<const ast::MemberAccessExpr*>(b)) {
                sema::Symbol* sym = ctx_.exprSymbol(*b);
                if (!dynamic_cast<sema::LocalSymbol*>(sym) &&
                    !dynamic_cast<sema::ParameterSymbol*>(sym) &&
                    !dynamic_cast<sema::FieldSymbol*>(sym))
                    return false;
            } else {
                return false;
            }
            const sema::TypeRef* at = ctx_.exprType(*b);
            if (!at || at->kind != sema::TypeRef::Kind::Function) return false;
        }
        if (producers == 0) return false;
        // A NULLABLE merge of ONLY producers is not a uniform +1 (the #4040
        // gate the conditional keeps), except when an arm is itself a
        // producer join (`case`/`if`) — its "null or +1" shape is what makes
        // the merge nullable.
        if (producers == ce->arms.size() && rt->nullable && !nestedJoinArm)
            return false;
        return true;
    }
    // fix #9531 (§28.3.4 / §28.9 / §7.7, v0.360): a NULL-COALESCING join
    // (`a ?? b`) whose LEFT operand is a +1 CLOSURE PRODUCER (a method
    // reference, §27.6) is ITSELF a +1 producer.
    //
    // WHAT THE DOCUMENTS REQUIRE.
    //   * §28.3.4 (v0.360) *Producers*, the `a ?? b` row: the result is "the
    //     **meet** of the ownership states of `a` and `b`" per K7 — "owned ⊓
    //     owned = **owned**, exactly one arm's value produced and discharged".
    //   * §7.7 (v0.360) *Evaluation*: "the right operand is evaluated only
    //     when the left operand's value is `null` — when the left is
    //     non-null the right operand expression does not run at all, and none
    //     of its calls, allocations, side effects, or faults occur … no
    //     operand's value is ever produced and then discarded … The
    //     ownership meet above needs no rule about unselected producers for
    //     that reason — an owned right operand that is not selected was never
    //     produced."
    //   * §28.9 (v0.360): a function-typed value is runtime-managed and
    //     "Runtime management governs the *function value itself* — the
    //     heap-allocated closure object that backs it" — so every reference
    //     to that object is given back exactly once, by the holder that took
    //     it.
    //
    // THE DEFECT (issue #9531, MEASURED on the base `r30-c1` @ 577ecfcba, the
    // issue's own repro over 200 iterations, `bezelc --sanitize=address`):
    //
    //     var r: ((int) -> int)? := P ?? G;
    //
    // ⇒ "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200
    // allocation(s)" — one 64 B cell per iteration: the method reference
    // `P`'s. The program's OUTPUT is correct (`0`).
    //
    // WHY THE JOIN CARRIES EXACTLY ONE +1. `lowerCoalesce`
    // (LlvmBackend_Exprs2.cpp) lowers the LEFT operand and, when it is
    // non-null, returns THAT value — the producer's own cell. A producer's
    // cell is never null (§27.6's formation callocs it, rc = 1), so the join
    // takes the LEFT arm's fresh +1 and the RIGHT arm's cell is NEVER
    // FORMED: exactly one reference is live at the join, on every path.
    // That is §28.3.4's `owned ⊓ owned = owned` meet, expressed in §28.9's
    // reference count — and §7.7's "an owned right operand that is not
    // selected was never produced" is what makes the unselected arm cost
    // nothing.
    //
    // WHY THE PREDICATE MUST ANSWER TRUE. This predicate is the ONE gate
    // every discharge site asks ("does this expression mint a fresh +1
    // closure cell that the consumer must release?"), so a "not a producer"
    // answer left the cell unowned: the scope-end release of a function-
    // typed LOCAL (`collectClosureReleaseEligible`'s candidate walk) was
    // never armed, `lowerClosureFieldStore` retained the field's own
    // reference ON TOP of the producer's, and the call-site release of a
    // producer ARGUMENT never fired. Every one of those sites is a
    // DISCHARGE site: the answer "producer" hands the single +1 to the
    // consumer, which gives it back exactly once.
    //
    // WHY IT CANNOT OVER-RELEASE. The join's value carries the LEFT arm's
    // fresh +1 and nothing else, on every path (the RIGHT arm never runs),
    // so the reference the consumer discharges is the producer's own, once.
    // The RIGHT arm's state is deliberately NOT consulted: it is dead code.
    // The exception is a LEFT producer whose value MAY BE NULL (a `?.` read,
    // a nested `??` join, a "null or +1" conditional — fix-forward #9531,
    // the recursive `neverNull` below): there the RIGHT arm's state IS
    // consulted, and the join is admitted only when that arm is a producer
    // too, so the join is +1 on every path.
    //
    // THE `null` LEFT ARM. A `null` LITERAL is §28.3.4's absorbing arm
    // (K7.5 — "a `null`-literal or bottom-typed (`throw`) arm absorbs to the
    // other arm's state"), so `null ?? P` is the producer's own production:
    // the LEFT is null, the RIGHT always runs, and the RIGHT's fresh +1 is
    // the join's. A `throw` arm is NOT admitted: it DIVERGES, so the join
    // produces no value at all and there is nothing to discharge.
    if (auto* bin = dynamic_cast<const ast::BinaryExpr*>(init)) {
        if (bin->op != "??") return false;
        if (!bin->left || !bin->right) return false;
        // The `!` is TRANSPARENT (§17.12): `e!` yields `e`'s own pointer (a
        // null-checked borrow of the same reference), so a producer behind a
        // `!` is the producer it wraps — and a `!`-checked value is never
        // null (it raises instead), so the RIGHT arm never runs after it.
        const ast::Expr* lhs = expr_queries::peelPostfixBang(bin->left.get());
        // fix-forward #9531 (§7.7 / §28.3.4 / §28.9, v0.360): "may the LEFT
        // arm evaluate to null?" is a RECURSIVE question, not a
        // `NullCondMemberExpr` test of the direct arm. A +1 producer can be
        // null in more than one spelling: the `?.` read (#8981), a nested
        // `??` join whose both arms may be null (`n1?.EP ?? n2?.EP`,
        // `null ?? hn?.EP`), and a producer conditional with a `null`, a
        // nullable-borrow or a `?.` arm (#9257's "null or +1" merge). When
        // the LEFT is null, §7.7 runs the RIGHT, and the join's value IS the
        // RIGHT arm's — so a BORROWED right arm (`h.F`, a local `g`) would be
        // released by the consumer as if it were +1. MEASURED on 23191a3ef:
        // `var r := (n1?.EP ?? n2?.EP) ?? h.F;` (both receivers null) and
        // `(null ?? hn?.EP) ?? g` abort with "refcount over-release
        // (closure)" (plain and ASan), where the base ran clean.
        //
        // So a value is NEVER NULL only when it is one by construction: a
        // `!`-checked value (§17.12 raises on null), a lambda literal, a
        // method reference (§27.6 callocs the cell), a diverging `throw`,
        // a conditional whose BOTH arms are never null, a `??` join with
        // EITHER arm never null (§7.7: the join is null only when both
        // are) — or, for any other read, a NON-NULLABLE static type. A `?.`
        // read and a `null` literal may always be null; an unknown type is
        // treated as "may be null" (the conservative answer: the join is
        // then not admitted, which can leak but never over-release).
        auto neverNull = [this](auto& self, const ast::Expr* e) -> bool {
            if (!e) return false;
            if (dynamic_cast<const ast::PostfixBangExpr*>(e)) return true;
            if (dynamic_cast<const ast::LambdaExpr*>(e)) return true;
            if (dynamic_cast<const ast::ThrowExpr*>(e)) return true;
            if (dynamic_cast<const ast::NullLiteralExpr*>(e)) return false;
            if (dynamic_cast<const ast::NullCondMemberExpr*>(e)) return false;
            if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e))
                return self(self, c->thenValue.get()) &&
                       self(self, c->elseValue.get());
            if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
                if (b->op == "??")
                    return self(self, b->left.get()) ||
                           self(self, b->right.get());
            }
            if (dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*e)) &&
                (dynamic_cast<const ast::MemberAccessExpr*>(e) ||
                 dynamic_cast<const ast::IdentifierExpr*>(e)))
                return true;
            const sema::TypeRef* t = ctx_.exprType(*e);
            return t && !t->nullable;
        };
        // fix #9577 (§28.9 / §28.3.4 / §7.7, v0.360): the LEFT arm's producer
        // test is the UNION the discharge sites already read — the codegen
        // producer predicate OR a closure-RETURNING CALL (a user method whose
        // declared return is a function type, or a call of a lambda-typed
        // local, whose callee transferred its single +1 to the caller,
        // §27.5). The join was classified with `isPlusOneClosureProducer`
        // ALONE, so `Mk() ?? G` was not a producer: the local receiving it
        // never armed its scope-end release and the call's 64 B cell leaked
        // (12800 B / 200 iterations). A closure-returning call's declared
        // type is a function type, so `neverNull` below answers by its
        // NON-NULLABLE static type and the RIGHT arm is dead code (§7.7); a
        // call whose declared type is nullable is admitted only with a
        // producer RIGHT arm, exactly as a `?.` read is. The awaited family
        // is not admitted here (its own discharge, #9547).
        if (isPlusOneClosureProducer(lhs) || isUserMethodClosureReturnCall(lhs) ||
            isLambdaClosureReturnCall(lhs)) {
            // A LEFT producer that is never null makes the RIGHT arm dead
            // code (§7.7), so the join is the LEFT's +1. A LEFT producer that
            // MAY be null hands the join to the RIGHT arm on the null path:
            // admit it only when the RIGHT arm is a producer too, so the
            // join is "+1" (or "null or +1", which the null-safe release
            // discharges) on EVERY path.
            if (neverNull(neverNull, bin->left.get())) return true;
            return isPlusOneClosureProducer(bin->right.get());
        }
        // A `null` LITERAL is the absorbing arm (K7.5 — see the header): the
        // LEFT is null, so the RIGHT always runs and the RIGHT's fresh +1 is
        // the join's.
        if (dynamic_cast<const ast::NullLiteralExpr*>(lhs))
            return isPlusOneClosureProducer(bin->right.get());
        return false;
    }
    // A method reference used as a VALUE: a bare IdentifierExpr (a method of
    // the current type — static, or an instance one bound to the implicit
    // `this`) or a MemberAccessExpr `T.M` / `obj.M` whose resolved
    // symbol is a MethodSymbol — the exact shape codegen lowers to a fresh +1
    // closure cell via makeMethodThunk (LlvmBackend_Exprs.cpp's
    // `Emitter::lowerExprInner`, LlvmBackend_Layout.cpp makeMethodThunk). A method *call* is a distinct
    // CallExpr node (never an IdentifierExpr / MemberAccessExpr), so this cannot
    // misfire on a call. (Sema defers a method reference's Function type to the
    // call-resolution slice — `ExprTC::resolveOverload` leaves exprType unset
    // for a bare reference — so we key off the symbol kind, which sema DOES set,
    // matching codegen exactly.) A property/field reference has a
    // Property/Field symbol, not a MethodSymbol, so it is not treated as a
    // closure-cell producer here (it lowers differently) and stays leaked —
    // safe.
    if (dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*init))) {
        // A MemberAccessExpr method reference (`T.M` / `obj.M`) is lowered to a
        // cell for either callee kind.
        if (dynamic_cast<const ast::MemberAccessExpr*>(init)) return true;
        // fix #9216 (§27.6 / §28.9, v0.359): a BARE method-group identifier is
        // lowered to a cell for BOTH callee kinds, and this arm used to admit
        // only the STATIC one. The gate it mirrored was STALE: the emitter's
        // bare-identifier arm (`Emitter::lowerExprInner`,
        // src/codegen/LlvmBackend_Exprs.cpp) forms a cell for a STATIC group
        // (`makeMethodThunk(emitMs, nullptr, nullptr, &e)`) AND for an
        // INSTANCE group of the enclosing class — the IMPLICIT-`this` BOUND
        // reference, `makeMethodThunk(emitMs, currentThis_, nullptr, &e)`, the
        // #880/#881 path. §27.6 (v0.359) is what the emitter implements: "the
        // instance is captured at formation" — and the BARE spelling of an
        // enclosing-class instance method is the same reference the QUALIFIED
        // spelling `this.M` forms (§2.7's bare-name lookup finds the
        // enclosing type's own member).
        //
        // WHY THE MISSING ADMISSION LEAKED. The cell is a fresh +1 (a 64 B
        // cell plus an 8 B receiver-capture env block — `buildMethodClosureCell`),
        // and §28.9 (v0.359) puts it under the runtime's lifetime: "Runtime
        // management governs the *function value itself* — the heap-allocated
        // closure object that backs it" — so it must be released exactly once.
        // This predicate is the ONE gate every discharge site asks, so a
        // "not a producer" answer left the cell unowned:
        //   * the scope-end release of a function-typed LOCAL
        //     (`collectClosureReleaseEligible`'s candidate walk) was never
        //     armed;
        //   * `lowerClosureFieldStore`'s retain-vs-transfer decision RETAINED
        //     the field's own reference and left the producer's +1 un-dropped;
        //   * the call-site release of a producer ARGUMENT
        //     (`releaseCallClosureArgs`) never fired.
        // MEASURED on the base (r30-c1 @ d3f56e723, `bezelc --sanitize=address`):
        // every formation leaked 72 B (a 64 B cell + an 8 B env) — the local
        // spelling, the field-store spelling, the call-argument spelling, the
        // inherited-base spelling, the interface-implementing spelling, the
        // spelling inside a lambda, the async spelling and the record spelling
        // all leaked; the QUALIFIED twins of the first two were clean.
        //
        // WHY NO "IS THERE A `this`?" GATE IS NEEDED. A bare name that
        // resolves to an INSTANCE member is resolvable only in a body that
        // binds `this`: sema refuses the other two contexts outright — a
        // static body ("`Get` is an instance member of the enclosing type; a
        // static body has no `this` to reach it through", §2.7) and a field
        // initializer ("a field initializer may not reference instance member
        // `Get`", §22.8) — so an ACCEPTED program that reaches this arm always
        // has the receiver the emitter binds. And even a hypothetical frame
        // without one is harmless: the emitter's bare arm then forms NO cell,
        // the initializer lowers to null, and every discharge of a null cell is
        // null-safe (`bz_closure_release`) — over-arming leaks nothing and
        // frees nothing, while under-arming (the pre-fix state) leaks.
        if (dynamic_cast<const ast::IdentifierExpr*>(init)) return true;
    }
    // fix #4151 (§27.6 / §27.7.1, v0.298+): a PROPERTY reference used in
    // function-value position (`var f: () -> int := o.P;`, §27.6) is a +1
    // closure-cell producer — `lowerExpr` (LlvmBackend_Exprs.cpp ~5643-5680)
    // calls `makePropertyThunk` → `buildPropertyClosureCell`, which calloc's a
    // 40-byte cell with rc=1 and (for a non-null receiver) an 8-byte env
    // block — exactly the shape the method-reference branch above recognises.
    // The predicate here deliberately missed the PropertySymbol case ("A
    // property/field reference … lowers differently" — superseded), so the
    // cell was NEVER armed for scope-end `bz_closure_release` and leaked on
    // every `var f := o.P` (96 B / 2 references = 2 cells × 40 B + 2 envs ×
    // 8 B on the read-twice repro). Mirror the MethodSymbol branch's exact
    // shape — `MemberAccessExpr` is the only AST node that reaches
    // `makePropertyThunk` (the property-as-function-value gate is keyed off a
    // MemberAccessExpr in LlvmBackend_Exprs.cpp's `Emitter::lowerExprInner`) —
    // AND the
    // producer-emission gates that code applies: the property reference's
    // exprType must be Function (target-typed promotion, §27.6 — sema
    // retypes `o.N` to `() -> T` when the bound slot is function-typed; a
    // value-position read typed as the property's own type does NOT allocate
    // a cell); a non-indexer property whose declared type is NOT itself a
    // function (a function-typed declared property's read is an ordinary
    // value, not a thunk promotion; the cell never allocates). Indexer and
    // declared-function properties lower differently and stay leaked (safe
    // direction; same as the prior text). The exprType==Function gate is the
    // load-bearing line — omitting it over-fires for ordinary value-position
    // property reads (e.g. `var a := o.N;` where N:int, no thunk allocated)
    // and arms a `bz_closure_release` on a non-closure local, which crashes
    // when the local falls out of scope (see #4151 follow-up).
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(init)) {
        if (auto* ps = dynamic_cast<sema::PropertySymbol*>(ctx_.exprSymbol(*init))) {
            const sema::TypeRef* et = ctx_.exprType(*init);
            if (!et || et->kind != sema::TypeRef::Kind::Function) return false;
            if (ps->isIndexer) return false;
            bool declaredFunc = false;
            if (const auto* pd =
                    // SEAM-DEBT: #4151 — class-3 read on ps->decl via the
                    // MemberAccessExpr spelling of the property-reference
                    // read; the declared-function gate (`pd->type`) requires
                    // walking the AST through the imported decl.
                    dynamic_cast<const ast::PropertyDecl*>(ps->decl)) {
                if (pd->type && pd->type->kind == ast::TypeKind::Function) {
                    declaredFunc = true;
                } else if (pd->type && ps->parent && ma && ma->target) {
                    // fix #5432 (§14.1 / §23.1 / §27.6 / §28.9, v0.314): at a
                    // GENERIC instantiation the DECLARED type is not the last
                    // word. A bare-`T` property of `Holder<T>` read as `h.v` on
                    // a `Holder<() -> int>` has SUBSTITUTED type `() -> int`, and
                    // `lowerExpr`'s §27.6 gate (LlvmBackend_Exprs.cpp, fix
                    // #5283) therefore takes the ORDINARY value read: the
                    // getter already yields the stored closure cell, so no
                    // thunk cell is calloc'd and NO +1 is minted here.
                    //
                    // This predicate answers "did the initializer mint a +1
                    // cell?", so it must ask the SAME question `lowerExpr`
                    // asks, or the two disagree and the local's ownership is
                    // mis-stated. Reading only `pd->type` saw the bare `T`
                    // (not ast::TypeKind::Function), answered "yes, +1
                    // producer", and armed a scope-end `bz_closure_release` on
                    // a slot that owns nothing — while the ordinary read minted
                    // no matching retain. The owner's DisposeCore releases the
                    // SAME cell a second time, and two releases for one
                    // reference abort under the #4547 guard (§28.9).
                    //
                    // MEASURED on the issue's own repro (`Holder<() -> int>`,
                    // `var g: () -> int := h.v;`, `BEZEL_DUMP_IR=1`): ZERO
                    // `pthunk` definitions in the module, ZERO
                    // `bz_closure_retain` in `main`, TWO releases of the one
                    // cell (the scope-end one plus `bz$Holder$DisposeCore$spec0`)
                    // -> "refcount over-release (closure)", exit 134.
                    //
                    // The walk is deliberately the same both-sources
                    // substitution lookup #5283 performs in `lowerMemberAccess`
                    // and `makePropertyThunk` performs, ordered by the same
                    // `sema::genericParamNames`, so the producer predicate and
                    // the emitter cannot drift: a `T` substituted to a function
                    // type is an ordinary read in BOTH, and a `T` substituted
                    // to anything else keeps the §27.6 thunk promotion (and its
                    // +1) in both. Non-generic and imported spellings are
                    // untouched.
                    const sema::TypeRef* declTy = ctx_.resolvedType(*pd->type);
                    const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
                    if (isBareTypeParamRef(declTy) && recvTy &&
                        recvTy->kind == sema::TypeRef::Kind::Named &&
                        recvTy->declaration == ps->parent &&
                        !recvTy->genericArgs.empty()) {
                        const std::vector<std::string_view> gpNames =
                            sema::genericParamNames(ps->parent);
                        auto pit = std::find(gpNames.begin(), gpNames.end(),
                                             declTy->headName());
                        if (pit != gpNames.end()) {
                            const std::size_t idx = static_cast<std::size_t>(
                                std::distance(gpNames.begin(), pit));
                            if (idx < recvTy->genericArgs.size() &&
                                recvTy->genericArgs[idx])
                                declaredFunc =
                                    recvTy->genericArgs[idx]->kind ==
                                    sema::TypeRef::Kind::Function;
                        }
                    }
                }
            } else if (sema::TypeRef* tr = ctx_.importedMemberType(ps)) {
                declaredFunc = tr->kind == sema::TypeRef::Kind::Function;
            }
            if (!declaredFunc) return true;
            // fix #8763 (§27.5 / §28.9, v0.359): the declared type IS a
            // function type, so the §27.6 thunk-promotion reading does not
            // apply (the read is an ordinary value read, not a thunk cell).
            // The BLOCK-bodied getter's own protocol still hands the reader a
            // +1 (see the helper above), so the read IS a +1 producer and the
            // binding local owns that reference.
            //
            // fix #8981 (§23.2 / §28.9, v0.359): the SHARED read-side
            // predicate `propertyReadMintsClosureRef` now also admits the
            // EXPRESSION-bodied getter, whose body is INLINED in the reader's
            // frame (§23.2) and therefore mints the reader's reference THERE.
            // Asking the SHARED question — the very question the discharge
            // sites ask (a direct call, a discarded read) — keeps the
            // producer side and the discharge side in lockstep.
            if (propertyReadMintsClosureRef(init)) return true;
        }
    }
    // fix #5318 (§27.6 / §28.6, v0.315): the BARE (implicit-`this`) sibling
    // of the MemberAccessExpr branch above. A bare property identifier `n` in
    // function-value position (e.g. `return n;` in a method `RefBare():
    // () -> int`) is lowered by codegen's makePropertyThunk to a fresh rc=1
    // closure cell, exactly as the qualified `this.n` form does. The
    // MemberAccessExpr branch missed this case ("only MemberAccessExpr reaches
    // makePropertyThunk" — superseded: the bare-identifier function-value
    // position check in LlvmBackend_Exprs.cpp's `Emitter::lowerExprInner` also
    // calls makePropertyThunk
    // with receiverVal = currentThis_), so a bare property reference was not
    // recognised as a +1 producer and emitReturn emitted an extra retain →
    // rc=2 on return, stored into the caller's local without an additional
    // retain → one excess release at scope-end → the cell leaks.
    // Mirror the MemberAccessExpr branch exactly for the bare identifier case.
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(init)) {
        if (auto* ps = dynamic_cast<sema::PropertySymbol*>(ctx_.exprSymbol(*init))) {
            const sema::TypeRef* et = ctx_.exprType(*init);
            if (!et || et->kind != sema::TypeRef::Kind::Function) return false;
            if (ps->isIndexer) return false;
            bool declaredFunc = false;
            if (const auto* pd =
                    // SEAM-ACCESSOR: both-sources carry — `ps->decl` is nullptr
                    // for an IMPORTED property (#3671) and the importedMemberType
                    // arm below is the symbol-side channel; an AST-only read
                    // answers WRONG for every imported property and re-opens
                    // #5318's leak. // per §27.6, §28.6, v0.315
                    dynamic_cast<const ast::PropertyDecl*>(ps->decl)) {
                declaredFunc =
                    pd->type && pd->type->kind == ast::TypeKind::Function;
            } else if (sema::TypeRef* tr = ctx_.importedMemberType(ps)) {
                declaredFunc = tr->kind == sema::TypeRef::Kind::Function;
            }
            if (!declaredFunc) return true;
            // fix #8763 (follow-up, §27.5 / §28.9, v0.359): the BARE
            // (implicit-`this`) sibling of the MemberAccessExpr arm above.
            //
            // #8763 taught the reader side that a read of a FUNCTION-TYPED
            // property whose getter is a BLOCK body hands the reader a +1
            // closure reference (the getter retains it, or transfers the
            // returned local's own +1). It taught that to the QUALIFIED read
            // (`obj.P`) only: the bare spelling (`P`, inside the declaring
            // class) was left out, so the BARE read's +1 had no owner — the
            // binding local was not classified as a +1 producer, so no
            // scope-end release was armed for it, and the reference the getter
            // handed over was never given back.
            //
            // MEASURED on the #8763 commit (621997773), the bare-read probe
            // (`var a := Mk; var b := P; var c := this.Mk; var d := this.P;`
            // over 200 iterations): "SUMMARY: AddressSanitizer: 14472 byte(s)
            // leaked in 402 allocation(s)" — 14400 B (the bare `Mk` local-
            // return closure, 72 B per iteration) plus the 72 B the bare `P`
            // field-return read over-retained. The qualified twins `this.Mk`
            // and `this.P` leaked nothing.
            //
            // The same omission ALSO leaked in a getter that returns ANOTHER
            // property: `property Q: () -> int get => do return P; end;` —
            // the bare `P` inside Q's body was not a producer, so Q's own
            // return-site mint retained a SECOND reference on top of the one
            // P's getter had already handed over, and the extra reference was
            // never released. MEASURED on 621997773, the chained-getter probe
            // over 200 iterations: "SUMMARY: AddressSanitizer: 14400 byte(s)
            // leaked in 400 allocation(s)" — every closure the loop's `Reset()`
            // replaced stayed alive.
            //
            // The gate is the SHARED predicate `propertyReadMintsClosureRef`
            // (the same one the qualified arm asks), so the two spellings of
            // the read are classified by ONE question and cannot drift.
            //
            // fix #8981 (§23.2 / §28.9, v0.359): that SHARED question also
            // admits the EXPRESSION-bodied getter (the body is inlined in the
            // reader's frame, so the reader owns the reference it mints).
            if (propertyReadMintsClosureRef(init)) return true;
        }
    }
    // fix #8981 (§7.5 / §23.2 / §28.9, v0.359): the `?.` SPELLING of a read
    // of an EXPRESSION-bodied function-typed property.
    //
    // WHY THIS FORM ONLY. The `?.` read of a BLOCK-bodied getter is a
    // BORROW: that getter is emitted OUT OF LINE and its `mintReaderRef =
    // false` variant does not mint the reader's reference at all (#8763's
    // fix-forward 2), so admitting that spelling would release a reference
    // nobody minted. The EXPRESSION-bodied getter has no such variant — its
    // body is INLINED in the reader's own frame, so the closure cell is
    // allocated there and the reader owns that +1, whichever spelling read
    // it. §7.5 lifts the `?.` result to a NULLABLE function value; the
    // nullable function value is a PLAIN pointer in the generated IR (null =
    // null) and `bz_closure_release` is null-safe, so the discharge sites
    // release it exactly as they release the non-nullable one.
    //
    // MEASURED on this fix's parent (b916d130b), 200 reads of
    // `var g := hn?.EP;` over `property EP: (int) -> int => lambda(x: int)
    // => x + 2;`: "SUMMARY: AddressSanitizer: 14400 byte(s) leaked in 400
    // allocation(s)" — the same 72 B per read as the `.` spelling.
    if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(init)) {
        // fix #9602 (§7.5 / §27.6, v0.360): `hn?.M`, M an instance method of
        // a nullable CLASS receiver, forms the §27.6 cell in the non-null arm
        // (the `ncmref` arm of `lowerExprInner`) — a fresh +1 production,
        // null for a null receiver (`bz_closure_release` is null-safe). The
        // gate is that arm's own.
        if (auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*init))) {
            sema::MethodSymbol* chosen = ctx_.methodRefSelectedOverload(*init);
            sema::MethodSymbol* emit = chosen ? chosen : ms;
            const sema::TypeRef* rt =
                ncm->target ? ctx_.exprType(*ncm->target) : nullptr;
            // fix #9647 (§7.5 / §27.6, v0.360): the gate is the `ncmref`
            // arm's own — a CLASS, INTERFACE or RECORD receiver whose
            // method is declared by the receiver's own kind.
            //
            // fix #10431 (§7.5 / §14.1 / §26.5 / §27.6, v0.361): the gate
            // reads the receiver's CONCRETE type at the active
            // instantiation — a bare type parameter `T` resolved through
            // the monomorphization (§14.1) — and it is the ONE shared
            // predicate the `ncmref` arm reads
            // (`nullCondMethodRefReceiverOk`, LlvmBackend_NullCondMRef.hpp),
            // so the admission and the formation cannot drift.
            if (symbol_queries::isStaticMethod(emit)) return false;
            return nullCondMethodRefReceiverOk(emit, resolveTypeParamRef(rt));
        }
        return propertyReadMintsClosureRef(init);
    }
    // §27.6 (v0.184, #1758): a bare reference to a primitive-intrinsic static
    // method (`int.Parse`, `char.IsDigit`, …) ALSO lowers to a fresh calloc'd
    // rc=1 closure cell — via makePrimIntrinsicThunk (the CG60 path,
    // LlvmBackend_Exprs.cpp) — but has NO MethodSymbol (intrinsics are
    // name-recognized), so the MethodSymbol branch above misses it and the cell
    // leaked (40 bytes/reference). The shared predicate keys eligibility EXACTLY
    // to the CG60 gate that produced the cell, so binding the reference to a
    // local releases its single reference at scope end. A call is a CallExpr
    // node, never this shape, so this cannot misfire.
    if (isPrimIntrinsicMethodRef(init)) return true;
    // fix #2781 (§8.1 / §27.6, v0.282): a bare reference to a UNIVERSAL Object
    // member (`var f := o.GetHashCode;` where `o: Object`) lowers to a fresh
    // +1 closure cell via the new `makeObjectMemberThunk` (CG60 path,
    // LlvmBackend_Exprs.cpp ~6283). It has no MethodSymbol (universal Object
    // members are dispatched structurally through fixed vtable slots 3/4/5,
    // §8.1), so the MethodSymbol branch above misses it and the 40-byte cell
    // leaked. Match the CG60 gate that produced the cell — sema-typed as a
    // Function with no MethodSymbol and an Object-typed receiver — so the
    // local's scope-end release picks it up.
    if (isObjectMemberMethodRef(init)) return true;
    // fix #7025 (§8.7 / §27.6 / §28.2, v0.340): a bare reference to a CLASS's
    // own compiler-generated `Dispose` (`var f := d.Dispose;` where `d: D` and
    // `D` is a class) lowers to a fresh +1 closure cell via
    // makeClassDisposeThunk (the CG60 path, LlvmBackend_Exprs.cpp). The
    // generated `Dispose` has no MethodDecl and no MethodSymbol (§28.2: the
    // name is the compiler's — "Declaring a member named `Dispose` on a class
    // or a record is a compile error at that declaration"), so the
    // MethodSymbol branch above misses it and the 40-byte cell + its 8-byte
    // env leaked on every reference. Match the CG60 gate that produced the
    // cell — a class-typed receiver naming `Dispose`, with no bound symbol —
    // so the local's scope-end release picks it up. The predicate is the same
    // one the producer gate uses, so the producer and this consumer can never
    // disagree about the set.
    if (isClassDisposeMethodRef(init)) return true;
    // fix #7014 (stdlib §4.1, spec §27.6 / §28.9, v0.340): a bare reference
    // to a member of the array-backed BORROWING LIST interface `IList<T>`
    // (`var f := il.Contains;`) lowers to a fresh +1 closure cell via
    // makeBuiltinListMemberThunk (the CG60 path, LlvmBackend_Exprs.cpp). The
    // member has no MethodSymbol (an interface head has no method DECLARATION
    // to bind), so the MethodSymbol branch above misses it and the 40-byte
    // cell + its 8-byte env leaked on every reference. Match the CG60 gate
    // that produced the cell — an `IList<T>`-typed receiver naming one of the
    // head's METHOD members, with no bound symbol — so the local's scope-end
    // release picks it up (§28.9). The predicate is the same one the producer
    // gate uses, so the producer and this consumer can never disagree about
    // the set.
    if (isBuiltinListMemberMethodRef(init)) return true;
    return false;
}


// #429 (closure RETURN category) / §28.9 / §28.3: see the declaration in
// LlvmBackend_impl.hpp. Recognize a CallExpr whose resolved callee is a
// USER-DEFINED MethodSymbol (backed by an ast::MethodDecl, not an operator)
// whose declared return type is a function type (Kind::Function). Such a call
// mints exactly +1 for the returned closure cell — so the caller owns that
// single reference. Cross-module imported methods are now also recognized as
// +1 producers when they declare a non-nullable function return type: their
// ReturnStmt in the exporter module ran the same closure-retain minting logic,
// so the caller receives exactly +1 and must release at scope end without an
// extra borrow-retain. (#712 / §28.9 — mirror of #694 for strings.) Parallel
// to isUserMethodStringReturnCall for strings.
bool Emitter::isUserMethodClosureReturnCall(const ast::Expr* init) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(init);
    if (!call || !call->callee) return false;
    // fix #9525 (§27.5 / §28.9, v0.360): the CHAIN-CALL shape — the callee is
    // itself a CALL (`Mk2()()`), so there is no callee symbol to classify and
    // the chain's own rule decides (see `isChainClosureReturnCall`).
    if (dynamic_cast<const ast::CallExpr*>(call->callee.get()))
        return isChainClosureReturnCall(init);
    auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*call->callee));
    if (!ms) return false;
    if (ms->isOperator) return false;
    // fix #10775 (§28.3 *Bare-type-parameter returns* row 5 / caller-side
    // clause 3 / §28.9, v0.362): the CLOSURE twin of
    // `isUserMethodStringReturnCall`'s #10494 arm — a declared BARE TYPE
    // PARAMETER result at a FUNCTION-TYPE substitution is NOT a borrow.
    //
    // §28.3's announcement table row 5 reads a bare-`T` return as a Borrow
    // "at class/interface substitutions" and as "no borrow" at a
    // value/runtime-managed one, and a function type is runtime-managed
    // (§28.9: "Function-typed values — values of any function type
    // (T1, ..., Tn) -> R"), so at `T = () -> int` the result is a function
    // value the CALLER owns: "At a value or runtime-managed instantiation the
    // result is not a borrow" (§28.3's caller-side clause 3). The callee
    // mints that copy — the closure twin of #10494's string copy, at the
    // callee's return site — so the caller TRANSFERS the callee's one
    // reference, exactly as it does for a spelled function-typed return.
    //
    // THE QUESTION IS ASKED OF THE SAME TWO TYPES THE STRING ARM ASKS: the
    // DECLARED return type says "bare type parameter" (pre-substitution —
    // §28.3's keying rule: "a bare type parameter is never re-keyed by what a
    // substitution makes it"), and the CALL's result type says what the
    // substitution makes it. Inside a generic body the result type is still
    // the bare `T`, so it is resolved through the SAME predicate the mint
    // site reads (`mintedBareTypeParamResult` — the one predicate of fix
    // #8946 / #9007), and the two sides cannot drift apart.
    //
    // MEASURED on the base (r30-c1): without the callee's mint the
    // method-reference call's result was released TWICE ("bezel: fatal:
    // refcount over-release (closure) — two releases for one reference");
    // with the mint but without this arm the minted reference was never
    // recognized as the +1 it is (ASan/LSan: 25692 B / 1200 allocations over
    // 200 iterations).
    //
    // THE ONE QUESTION, IN ONE PLACE (the +1 convention of the call result —
    // the call arm's declaration, `declareCallFnResult`, reads THIS predicate
    // in raw mode, so the caller
    // that owns the minted copy and the callee that minted it read the SAME
    // answer): does the CALLEE mint the copy at its return site? It does when
    // its DECLARED result is a bare type parameter (pre-substitution keying,
    // §28.3's keying rule) that this substitution makes a FUNCTION type —
    // then the result is not a borrow (row 5 / caller-side clause 3) and the
    // callee hands back a copy it owns (callee-side clause 1: "returning a
    // parameter COPIES the value").
    //
    // The CALL's own result type says what the substitution makes it; inside
    // a generic body it is still the bare `T`, so it is resolved through the
    // SAME predicate the mint site reads (`mintedBareTypeParamResult` — the
    // one predicate of fix #8946 / #9007), and the two sides cannot drift
    // apart.
    const sema::TypeRef* resTy = ctx_.exprType(*init);
    const sema::TypeRef* mintedRes = mintedBareTypeParamResult(resTy);
    const sema::TypeRef* concreteRes = mintedRes ? mintedRes : resTy;
    // SCOPE (#10494's ENCLOSING-type-parameter copy): a member of a generic
    // type whose declared result is that type's OWN bare type parameter. A
    // METHOD's own type parameter (`Mk<T>(x: T): T`) is NOT in that scope —
    // the callee's own return sites read the SAME question
    // (`methodReturnsBareTypeParam`), so the two sides cannot disagree about
    // which shapes take the copy.
    const bool bareTypeCopyResult =
        concreteRes && !concreteRes->nullable &&
        concreteRes->kind == sema::TypeRef::Kind::Function &&
        !methodReturnsBareTypeParam(ctx_, ms);
    if (ctx_.isImported(ms)) {
        // §28.9 / #712: an imported method whose declared return type is a
        // function type already ran ReturnStmt closure-retain minting in the
        // exporter. The caller receives +1 and must release at scope end, not
        // borrow-retain. Treat it as a +1 producer. (Mirror of #694 for strings.)
        const sema::TypeRef* rt = ctx_.importedReturnType(ms);
        if (rt && rt->kind == sema::TypeRef::Kind::Function) return true;
        // The importer reads the exporter's mint through the same rule
        // (#10459's read-face): a declared bare `T` at a function-type
        // substitution is a +1 there too.
        return bareTypeCopyResult && isBareTypeParamRef(rt);
    }
    // SEAM-ACCESSOR: local-path cast; `if (ctx_.isImported(ms))` above
    // returns early for the imported case via ctx_.importedReturnType. #3152
    auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
    if (!md || !md->returnType) return false;
    const sema::TypeRef* rt = ctx_.resolvedType(*md->returnType);
    if (rt && rt->kind == sema::TypeRef::Kind::Function) return true;
    return bareTypeCopyResult && isBareTypeParamRef(rt);
}


// fix #2714 (§27.5 / §28.9, v0.286): the LAMBDA sibling of
// `isUserMethodClosureReturnCall`. Recognize a CallExpr whose callee is a
// LAMBDA-typed LOCAL or PARAMETER (not a method — that's the user-method case
// above) whose declared type is a function type. Such a call invokes a lambda
// whose body mints exactly +1 for the returned closure cell (post-#2691 the
// BLOCK-bodied form matches the EXPRESSION-bodied form, both via `emitReturn`'s
// `!isPlusOneClosureProducer(value) && !returnedClosureLocalOwnsPlusOne(value)`
// gate, and a LambdaExpr IS a producer so the body's mint is skipped and the
// producer's +1 is transferred directly), so the caller owns that single
// reference and must release at scope end. THIS is the closure sibling of the
// #429 / #712 string-RETURN category that `isUserMethodStringReturnCall` /
// `isUserMethodClosureReturnCall` were widened to for methods; lambdas were
// never widened because no predicate admitted a `CallExpr` callee at all.
//
//
// The decline of "make every closure-value call a +1 producer at the call
// site" in `isPlusOneClosureProducer`'s own comment ("the callee may hand
// back a function value WITHOUT a fresh +1 ... so caller-side release of a
// call result could free a value the callee still references (UAF)") is
// specifically about CALLABLES whose body shape is unknown to the caller — a
// method that returns a captured field without minting, for example. For a
// LAMBDA callee (a LocalSymbol / ParameterSymbol holding a known +1 cell),
// the body shape is statically a LambdaExpr with a function-typed return, so
// the #2691 mint (or the producer's transfer) is guaranteed. This predicate
// is therefore strictly narrower than the declined blanket "every closure
// call", and only admits the shape #2714's three measured leaks take:
//   * (1) `var got := pick();` where `pick` is a lambda-typed local
//   * (3) `var add5 := adder(5);` where `adder` is a lambda-typed local
//
//
// `isImported` does not apply (LocalSymbol / ParameterSymbol are by
// definition local — an imported call's callee would resolve through the
// module boundary and arrive as a different shape, not as a bare LocalSymbol).
// A `using`-parameter borrow of a function type is a function-typed parameter
// value, but its body's return mint is still governed by the same #2691 gate
// at the lambda level, so admitting it here is sound. A `ref` / `out`
// parameter cannot be a function type (function types are not stored through
// aliases — the type system rejects the shape before codegen), so the
// ParameterSymbol admission is not over-broad.
//
//
// Parallel to `isUserMethodClosureReturnCall` line-for-line; the only
// differences are the callee-symbol kind (LocalSymbol/ParameterSymbol vs
// MethodSymbol) and the absence of an `isOperator` / `isImported` branch
// (those concepts do not apply to a lambda binding).
bool Emitter::isLambdaClosureReturnCall(const ast::Expr* init) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(init);
    if (!call || !call->callee) return false;
    // fix #8870 / #8893 (§27.5 / §28.9, v0.359): the IMMEDIATELY-INVOKED
    // lambda twin — the callee is a LAMBDA LITERAL invoked at its own
    // construction site (`(lambda(): () -> int => lambda() => 3)()`), not a
    // name that denotes a lambda. The callee is still a lambda, and the body
    // that runs is the SAME body the named twin runs, so it mints the SAME
    // single +1 for a function-typed result — the caller owns that one
    // reference and must release it (§28.9, v0.359: "the type's lifetime is
    // managed by the runtime without user involvement" — runtime management
    // governs "the heap-allocated closure object that backs" a function-typed
    // value; §27.3, v0.359: a lambda's return-type ascription may be a
    // function type, so the lambda's result may itself be a closure).
    //
    // MEASURED on this fix's base (r30-c1 @ e1bbf3711), `bezelc
    // --sanitize=address`:
    //   var f: () -> int := (lambda(): () -> int => lambda() => 3)();
    //     -> "SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1
    //        allocation(s)."  (the closure cell the IIFE's body minted)
    //   var g: () -> () -> int := lambda(): () -> int => lambda() => 3;
    //   var f: () -> int := g();        <- the NAMED twin: CLEAN.
    //
    // WHY THE NAMED TWIN WAS CLEAN AND THE IIFE WAS NOT. Both spellings run
    // the same lambda body, so both mint one +1. The named twin's call
    // (`g()`) has an IdentifierExpr callee naming a lambda-typed local, which
    // this predicate admitted; the IIFE's call has a LambdaExpr callee, which
    // it declined — so `collectClosureReleaseEligible`'s producer walk never
    // made the local a candidate, no scope-end `bz_closure_release` was
    // armed, and the +1 was never dropped. The defect is a MISSING
    // RECOGNIZER, not a missing mint; the mint was always there.
    //
    // SOUNDNESS. The result type is derived exactly the way `lowerLambda`
    // derives the closure entry's return type (LlvmBackend_Exprs2.cpp): the
    // §27.3 ascription when present, else the expression body's own sema
    // type, else the lambda type's funcReturn. That is the SAME type the
    // body's own mint gate reads (`retSemaTy->kind == Function`), so the
    // predicate and the mint agree by construction: when the result is a
    // function type the body either TRANSFERS a producer's +1 (a lambda /
    // method-ref body), MINT one by retain (a field / parameter / call body),
    // or TRANSFERS a closure local's +1
    // (`returnedClosureLocalOwnsPlusOne`) — in every case the IIFE's result
    // carries exactly one reference the caller owns. A non-function result
    // (an `int`, a `string`, a `Task<…>`) is declined, exactly as the named
    // twin's `rt->funcReturn->kind == Function` gate declines it: releasing
    // a non-closure would free a value the callee still references (the UAF
    // `isPlusOneClosureProducer`'s own comment declines the blanket
    // "every closure-valued call is a +1 producer" for).
    //
    // A NULLABLE function result is declined, line for line with the named
    // twin's gate: `bz_closure_release` is null-safe, but a nullable result
    // is not the uniform +1 the gate above establishes.
    if (auto* iifeLam =
            dynamic_cast<const ast::LambdaExpr*>(call->callee.get())) {
        const sema::TypeRef* lamTy = ctx_.exprType(*iifeLam);
        if (!lamTy || lamTy->kind != sema::TypeRef::Kind::Function)
            return false;
        const sema::TypeRef* ret = nullptr;
        if (iifeLam->retType || iifeLam->isAsync) {
            // An §27.3 ascription (or an async lambda's Task<T> wrapper) is
            // the lambda type's own funcReturn.
            ret = lamTy->funcReturn;
        } else if (iifeLam->exprBody) {
            // An un-ascribed expression body: the body's own sema type, the
            // same value `lowerLambda` puts in `retSemaTy`.
            ret = ctx_.exprType(*iifeLam->exprBody);
        } else {
            ret = lamTy->funcReturn;
        }
        return ret && !ret->nullable &&
               ret->kind == sema::TypeRef::Kind::Function;
    }
    // A bare reference to a lambda-typed LOCAL or PARAMETER — an
    // IdentifierExpr naming a LocalSymbol or ParameterSymbol. A method-ref
    // (MemberAccessExpr `T.M` / `obj.M`) is handled by
    // isPlusOneClosureProducer's own MethodSymbol arm, not here. A call to a
    // method (any MethodSymbol callee) is handled by
    // isUserMethodClosureReturnCall above.
    // fix #9632 (§27.5 / §28.9, v0.360): the FIELD-CALLEE shape —
    // `b.mk()` (or a bare `mk()` / `this.mk()` inside the class) where `mk`
    // is a function-typed FIELD whose declared result is itself a function
    // type. The invoked closure's body is the SAME lambda body a lambda-typed
    // local would run, so it mints (or transfers) exactly one +1 for the
    // returned cell and the CALLER owns it. The field's OWN reference is a
    // different one: lowerCall takes and gives back a reference of its own
    // around the call (#9096), so it is never the value released here.
    // Only a plain `FieldSymbol` callee whose call-site field type is a
    // NON-nullable function type with a NON-nullable function result is
    // admitted; a property, or a bare type-parameter result, is declined,
    // which leaks rather than over-releases.
    {
        const ast::Expr* callee = call->callee.get();
        if (dynamic_cast<const ast::MemberAccessExpr*>(callee) ||
            dynamic_cast<const ast::IdentifierExpr*>(callee)) {
            if (dynamic_cast<sema::FieldSymbol*>(ctx_.exprSymbol(*callee))) {
                const sema::TypeRef* ft = ctx_.exprType(*callee);
                return ft && !ft->nullable &&
                       ft->kind == sema::TypeRef::Kind::Function &&
                       ft->funcReturn && !ft->funcReturn->nullable &&
                       ft->funcReturn->kind == sema::TypeRef::Kind::Function;
            }
        }
    }
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(call->callee.get());
    if (!id) {
        // fix #9525 (§27.5 / §28.9, v0.360): the CHAIN-CALL shape — the callee
        // is itself a CALL (`Mk2()()`), so the callee is the closure the inner
        // call produced rather than a named binding. The chain's own rule
        // decides (see `isChainClosureReturnCall`).
        if (dynamic_cast<const ast::CallExpr*>(call->callee.get()))
            return isChainClosureReturnCall(init);
        return false;
    }
    sema::Symbol* sym = ctx_.exprSymbol(*id);
    // LocalSymbol covers plain `var` / `const` locals; ParameterSymbol covers
    // method parameters. Both are lambda-bindable names with function-typed
    // declarations (or inferred types via `var g := lambda(...)`, which the
    // caller passed in via `init`'s `exprType`).
    bool isLambdaCallee =
        dynamic_cast<sema::LocalSymbol*>(sym) != nullptr ||
        dynamic_cast<sema::ParameterSymbol*>(sym) != nullptr;
    if (!isLambdaCallee) return false;
    // Soundness gate: the CALL RESULT must be a NON-NULLABLE function type.
    // The callee is a function-typed local / parameter, so `rt` is the
    // callee's own Function TypeRef; the CALL's result type is `rt->funcReturn`
    // — the function's RETURNED type, not the function type itself. The body's
    // return mint (post-#2691) fires only for function-typed declared returns,
    // so admitting a callable whose result is a primitive (e.g.
    // `var v := h()` where `h: () -> int` returns int) would mismatch the
    // body's own mint and the caller's release — exactly the UAF the decline
    // cited. The check reads the callee's type from the symbol's ascription
    // (a bare `f()` where `f` is a parameter picks up its declared type
    // through ctx_.resolvedType; mirrors the string side's
    // `isUserMethodStringReturnCall`'s declared-return gate).
    const sema::TypeRef* rt = nullptr;
    if (auto* ls = dynamic_cast<sema::LocalSymbol*>(sym)) {
        // LocalSymbol::declType is set from an explicit `: T` ascription OR
        // inferred from the initializer's exprType — populated during
        // TypeResolution / ExprTypecheck (Symbol.hpp, slice 3g). It is
        // already a TypeRef* (no ctx_.resolvedType call needed), and it is
        // the most reliable source because it covers the inferred case
        // `var adder := lambda(...)` where LocalDecl::type is null.
        if (ls->declType) rt = ls->declType;
    } else if (auto* ps = dynamic_cast<sema::ParameterSymbol*>(sym)) {
        if (ps->declType) rt = ctx_.resolvedType(*ps->declType);
    }
    // fix #9007 / §14.1 / §27.5 / §28.9 (v0.359): inside a generic
    // instantiation the callee's declared result is the bare `T`; at
    // T = a function type the lambda's body mints +1 for it (fix #8946 —
    // lowerLambda classifies the result at the concrete substitution), so the
    // call is a closure producer at the CONCRETE type. Lookup only (this
    // predicate is const); the lambda's own callee type parameters are left
    // alone, exactly as lowerLambda's mint predicate leaves them.
    const sema::TypeRef* funcRet = rt ? rt->funcReturn : nullptr;
    if (const sema::TypeRef* minted = mintedBareTypeParamResult(funcRet))
        funcRet = minted;
    if (rt && !rt->nullable && rt->kind == sema::TypeRef::Kind::Function &&
        funcRet && !funcRet->nullable &&
        funcRet->kind == sema::TypeRef::Kind::Function) {
        return true;
    }
    return false;
}


// fix #3927 (§27.5 / §28.9, v0.295): the awaited sibling of
// isLambdaClosureReturnCall / isUserMethodClosureReturnCall. `var g := await
// f();` is the canonical Task<closure>-consumer shape: the awaited task's
// state machine completes with a +1 reference to the closure cell (#3788 /
// #3773 mints it on the producer side), and that +1 is transferred into `g`'s
// slot. The two sibling predicates both require a bare CallExpr init — they
// KEY ON THE CALL'S RESULT TYPE BEING A FUNCTION, but for an async lambda /
// async method the call's result is `Task<closure>`, not `closure`, so they
// decline. Awaiting a Task<closure> at the consumer is the SINGLE shape that
// produces a closure-type value the producer side has already minted, so
// recognizing it here (and only here) keeps the producer/borrow
// classification symmetric. Mirrors `arrivesFromCallee` in the lambda-return
// mint (LlvmBackend_Async.cpp ~L2390): the awaited shape is a callee that
// mints on return, by spec.
bool Emitter::isAwaitedClosureReturnCall(const ast::Expr* init) const {
    auto* un = dynamic_cast<const ast::UnaryExpr*>(init);
    if (!un || un->op != "await" || !un->operand) return false;
    // The awaited type — `Task<T>` unwrapped to `T` — must be a non-nullable
    // function type. The unwrap is automatic: `ctx_.exprType(*un)` returns the
    // awaited element type, not the wrapping Task.
    const sema::TypeRef* t = ctx_.exprType(*un);
    return t && !t->nullable && t->kind == sema::TypeRef::Kind::Function;
}


// fix #9525 (§27.5 / §28.9, v0.360): the CHAIN-CALL shape — a call whose
// CALLEE is itself a CALL (`Mk2()()`).
//
// THE SHAPE. `Mk2(): () -> (int) -> int` returns a closure; `Mk2()` PRODUCES
// that closure and `Mk2()()` INVOKES it, so the chain call's RESULT is the
// closure the invoked closure's body produced — a fresh cell the chain
// call's CALLER owns (§28.9: "Runtime management governs the *function value
// itself* — the heap-allocated closure object that backs it").
//
// MEASURED on this fix's base (r30-c1 @ a2cd4bf2e), `bezelc
// --sanitize=address` (LeakSanitizer at exit), over 200 iterations of
// `var f := Mk2()();`: "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in
// 200 allocation(s)." — one 64 B cell per call, and the same 12800 B / 200
// for the issue's literal repro (`if Mk2()() = g then …`).
//
// WHICH CELL LEAKS (MEASURED with `nm` + `objdump` on the ASan binary):
// `bz$M.Program$Mk2` does the `calloc` of the OUTER cell and loads `lam$0`
// as its `fn_ptr`, so the outer cell is the chain call's CALLEE TEMPORARY —
// and it IS released (the chain-call lowering's own release,
// LlvmBackend_Calls2.cpp ~L14300). The leaked allocation is in `lam$0`, the
// invoked closure's BODY: that is the chain call's RESULT, the cell nobody
// discharged. The named-local twin (`var g := Mk2(); var f := g();`) is
// CLEAN on the base — the callee there is a local, so
// `isLambdaClosureReturnCall` admits it.
//
// WHY NO RECOGNIZER ADMITTED IT. `isUserMethodClosureReturnCall` requires the
// callee to be a `MethodSymbol` and `isLambdaClosureReturnCall` requires it to
// be a lambda literal or a lambda-typed local/parameter — both DECLINE a
// `CallExpr` callee, so the chain's result was invisible to every "does this
// expression own a +1 closure?" consumer site (the local's scope-end
// release, the discarded-statement discharge, the `_ :=` discard, the
// console discharge, the index-argument release, the closure slot's producer
// set). Both predicates DELEGATE to this one for the chain shape, so every
// site that asks that pair covers the chain without a second edit.
//
// THE +1 DISCIPLINE (why the chain's result is the caller's single
// reference). Invoking a closure whose RESULT is a closure hands the caller
// exactly +1: a lambda body MINTS it at its ReturnStmt closure retain, or
// TRANSFERS a producer's +1 (a lambda / method-reference body) — the two
// outcomes `isLambdaClosureReturnCall` already relies on for the named twin.
// The three gates below are what make that true:
//
//   (1) the chain's RESULT TYPE is a non-nullable function type — the chain
//       hands back a closure cell, not an int;
//   (2) the CALLEE is a call this compiler already knows hands back a
//       closure with exactly +1 — the two narrow recognizers, or another
//       chain (a chain of chains: `Mk3()()()`);
//   (3) the invoked closure's own DECLARED result type is a CONCRETE
//       function type, so the invoked closure's return site is the ReturnStmt
//       closure retain (a return declared AT a function type) rather than
//       the bare-type-parameter shape that mints NOTHING (#9112's
//       `isTypeParamReturnCall`).
//
// NO OVER-RELEASE. The gate is the EXPRESSION'S SHAPE, never its value: only
// a CALL whose callee is a CALL can match, so a NAMED LOCAL, a field, a
// parameter or an alias — which owns its own reference and discharges it at
// its scope end — can NEVER match, and the chain cannot double-free it.
bool Emitter::isChainClosureReturnCall(const ast::Expr* init) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(init);
    if (!call || !call->callee) return false;
    // The CHAIN shape: the callee is itself a CALL.
    auto* inner = dynamic_cast<const ast::CallExpr*>(call->callee.get());
    if (!inner) return false;
    // (1) The chain's RESULT must be a closure cell: a non-nullable function
    // type. A chain that hands back an int (`Mk2()()` over a `() -> int`
    // callee) mints no cell and is not a producer at all.
    const sema::TypeRef* rt = ctx_.exprType(*call);
    if (!rt || rt->nullable || rt->kind != sema::TypeRef::Kind::Function)
        return false;
    // The DECLARED type of the closure the inner call hands back — the
    // INVOKED closure's own type, and hence its declared result type.
    const sema::TypeRef* declared = nullptr;
    // Whether the inner callee is a LAMBDA-typed binding (the lambda twin's
    // gate, which admits the generic bare-`T` result — fix #9007) or a user
    // METHOD (the method twin's gate, which does not: a method declared
    // `: T` mints nothing, #9112).
    bool lambdaCallee = false;
    if (auto* ms = dynamic_cast<sema::MethodSymbol*>(
            ctx_.exprSymbol(*inner->callee))) {
        if (ms->isOperator) return false;
        if (ctx_.isImported(ms)) {
            // §28.9 / #712: the exporter's ReturnStmt closure retain already
            // minted the closure there; the caller receives +1.
            declared = ctx_.importedReturnType(ms);
        } else {
            // SEAM-ACCESSOR: local-path cast; the imported case returned
            // above via ctx_.importedReturnType. #3152
            auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
            if (!md || !md->returnType) return false;
            declared = ctx_.resolvedType(*md->returnType);
        }
    } else if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                   inner->callee.get())) {
        sema::Symbol* sym = ctx_.exprSymbol(*id);
        if (auto* ls = dynamic_cast<sema::LocalSymbol*>(sym)) {
            declared = ls->declType;
            lambdaCallee = true;
        } else if (auto* ps = dynamic_cast<sema::ParameterSymbol*>(sym)) {
            if (ps->declType) declared = ctx_.resolvedType(*ps->declType);
            lambdaCallee = true;
        }
    } else {
        // The inner call is ITSELF a chain call — a chain of chains
        // (`Mk3()()()`). The recursion IS the whole rule: the inner chain's
        // own result type is the invoked closure's declared result type.
        return isChainClosureReturnCall(inner);
    }
    // (2) The CALLEE must hand back a closure with exactly +1 — the same
    // discipline the two narrow recognizers establish, one level down.
    if (lambdaCallee ? !isLambdaClosureReturnCall(inner)
                     : !isUserMethodClosureReturnCall(inner))
        return false;
    // (3) The invoked closure's own DECLARED result type must be a CONCRETE
    // function type, so its return site is the ReturnStmt closure retain.
    if (!declared || declared->nullable ||
        declared->kind != sema::TypeRef::Kind::Function)
        return false;
    const sema::TypeRef* funcRet = declared->funcReturn;
    if (lambdaCallee) {
        // fix #9007 / §14.1 / §27.5 / §28.9 (v0.359): inside a generic
        // instantiation the lambda's declared result is the bare `T`; at
        // T = a function type the lambda's body mints +1 for it (fix
        // #8946), so the result IS a producer at the CONCRETE type. The
        // method twin does NOT get this arm: a method declared `: T` mints
        // nothing (#9112's `isTypeParamReturnCall`).
        if (const sema::TypeRef* minted = mintedBareTypeParamResult(funcRet))
            funcRet = minted;
    }
    return funcRet && !funcRet->nullable &&
           funcRet->kind == sema::TypeRef::Kind::Function;
}


// fix #3498 (§28.14 / §27.5 / §28.9, v0.283): see the declaration in
// LlvmBackend_impl.hpp for the §28.14 argument and for why this is a strict
// UNDER-approximation of lowerCall's `callBoundedClosureArgs` rather than a
// second spelling of it.
bool Emitter::isCallBoundedClosureArgPosition(const ast::CallExpr& call,
                                              std::size_t ai) const {
    if (!call.callee) return false;
    auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*call.callee));
    if (!ms || ms->isOperator) return false;
    // An IMPORTED callee's body is not compiled here; §28.14's verification did
    // run in the exporter, but this pre-scan cannot see the declaration shape it
    // would need, so it declines (a leak, the safe direction).
    if (ctx_.isImported(ms)) return false;
    // SEAM-ACCESSOR: the imported case is DECLINED on the line above, so
    // this AST read is reached only for a locally-compiled callee whose
    // MethodDecl is in this module — the shape #3152's audit sanctions. It
    // cannot answer wrong for an imported symbol because it never runs for
    // one, and declining there is the conservative direction (a leak, never
    // an over-free).
    auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
    if (!md) return false;
    // §28.14 *Call-bounded × deferred activation*, excluded three ways.
    if (isAsyncMethod(ms)) return false;
    if (md->bodyKind == ast::MethodBodyKind::Block && containsYield(md->stmts))
        return false;
    // fix #3778 (§27.5 / §28.9, v0.286): a function-TYPED return CAN carry
    // the callback out of the call (the callee may `return f;` directly), so
    // we decline that. Any OTHER declared return type — primitive, record,
    // enum, value class — cannot carry a function-typed value out at all,
    // and the existing "no return type at all" rule was deliberately over-
    // conservative (#3498). Widen to admit those non-function return heads,
    // so the captured local lands in `cellFreeEligible_` and the
    // `lowerLambda` capture-loop's `inArgumentLambda_` widening (this
    // commit) registers the deferred CONTENT release that #3752 could not
    // see at the SAME dispose scope. Mirrors lowerCall's `declaredReturnOk`
    // / `callResultOk` admit-non-frame-return-heads envelope, the gate
    // that #3498 itself borrowed; the second-pass argument-side check is
    // independent and lives here. Rejected shapes remain identical: async
    // methods, yield-body iterators, named/defaulted args, an `owned` or
    // `scoped` parameter, and a non-function-typed parameter. A callee that
    // stores the closure in a long-lived location (a class field, an
    // out-parameter captured by reference) and returns a non-function-typed
    // value is a SEPARATE, much rarer shape — the existing ownership pass's
    // escape-detection already handles the field-store / out-parameter cases
    // for an arg passed to a non-`using var` receiver (declining the call
    // at sema) and `buildOrderedArgs` keeps an `out` arg's TRANSFERRED
    // bookkeeping on its own slot.
    //
    // fix #9174 (v0.359) WITHDRAWS the function-typed-RETURN decline this
    // comment describes; see the paragraph below.
    // fix #9174 (§28.14 / §28.9 / §27.5, v0.359): the #3778 decline — "a
    // function-TYPED return CAN carry the callback out of the call (the
    // callee may `return f;` directly), so we decline that" — is WITHDRAWN.
    //
    // WHY. §28.14's call-bounded default (v0.359): "A function-typed
    // parameter declared *without* `scoped` is **call-bounded** … the callee
    // receives the callback for the duration of the call only … It may not be
    // stored in a field of any object …, stored into any collection …,
    // **returned**, captured by a closure that itself escapes the callee …,
    // or forwarded into a `scoped` parameter position … These obligations are
    // compiler-verified for user-authored callees." The verification
    // (`MethodOwnership::callBoundedScan` → `reportCallBounded`, the
    // "returned" sink) REJECTS `return f;` in such a callee — MEASURED on
    // this tree: "parameter `q` is call-bounded; declare it `scoped` to store
    // it (§28.14, v0.177) — a plain function-typed parameter may be invoked,
    // bound to locals, and passed to another plain function-typed parameter,
    // but may not be returned". So a callee whose declared return is a
    // function type CANNOT return the argument: its function-typed RESULT is
    // a DIFFERENT function value, the caller's +1 on the argument is the
    // caller's to drop when the call returns (§28.9), and the capture cells
    // the closure points at are non-escaping too — freed at the call's end.
    //
    // The withdrawal is bounded by this predicate's own domain: it admits
    // ONLY a formal whose DECLARED type is a function type (the last check
    // below, `resolvedFormalIsFunction`) — the very shape §28.14's
    // verification runs on. A bare type parameter (`Id<T>(x: T): T`,
    // §28.3's set-erasing positions) is `Kind::Named` at every instantiation
    // and never reaches here.
    //
    // THE TWO SITES MOVE TOGETHER (this pre-scan and
    // `prepareCallClosureArgRelease`'s call-bounded arm are the SAME
    // decision — #5611: "the reason a two-site fix would have shipped a
    // half-closed leak"). The arm's `declaredReturnOk` / `callResultOk`
    // clauses were relaxed to match in fix #9174.
    // POSITIONAL, exact arity — the only shape in which the SYNTACTIC index is
    // the PARAMETER index. A named (`Identifier :=`) or defaulted call is not
    // reordered here the way `buildOrderedArgs` reorders it at lowering time, so
    // it is declined rather than guessed at.
    if (call.args.size() != md->params.size()) return false;
    if (ai >= md->params.size()) return false;
    for (const auto& a : call.args)
        if (!a.name.empty() || !a.modifier.empty() || a.isDiscard) return false;
    const ast::Param& p = md->params[ai];
    // No modifier — mirrors `callBoundedParams_`'s own enrolment one-for-one, so
    // this admits only positions where the sink verification actually ran.
    // `scoped` (§28.14 storage-bounded: the callee MAY store it) and `owned`
    // (ownership transfers in) are thereby excluded.
    if (!p.modifier.empty()) return false;
    // Spelled as a function type IN SOURCE (#1921 / #2248: a bare `T` is
    // `Kind::Named` at every instantiation, so it can never arm this).
    // fix #5611 (§28.14 / §28.9, v0.334): `resolvedFormalIsFunction` also
    // admits an ALIAS whose target is a function type — the same re-alignment
    // with sema's `fnTyped` the two `formalIsFunction` sites in
    // LlvmBackend_Calls2.cpp make (see that helper's comment). Without it a
    // CAPTURING literal at an alias-typed formal released its CLOSURE cell (the
    // call-bounded arm, once fixed) but not the CAPTURE CELL this pre-scan
    // gates: MEASURED 4 bytes × 200 iterations left behind where the inline
    // spelling `f: (int) -> string` was already clean. This is the THIRD
    // spelling-level gate on the same decision and the reason a two-site fix
    // would have shipped a half-closed leak. The #1921/#2248 exclusion is
    // untouched — a bare `T` still resolves to `Kind::Named` at every
    // instantiation and still cannot arm this.
    if (!p.type || !resolvedFormalIsFunction(*p.type, ctx_)) return false;
    return true;
}


// fix #8843 (§28.9 / §8.1 / §27.5, v0.359): see the declaration in
// LlvmBackend_impl.hpp. A lambda LITERAL passed straight to an `Object` formal
// is a +1 temporary nobody drops: the formal is not function-typed, so neither
// #1073's call-bounded arm nor the capture-cell pre-scan admitted it (64 B per
// call, measured 12800 B / 200 iterations). The soundness argument is the
// closure-LOCAL arm (c) of closureArgBindsMethodOwnTypeParamBorrow (#8743),
// not a new one: an `Object` formal has no sema call-bounded backstop (§28.14
// covers function-typed formals), so the callee-body walk is the whole proof
// and it fails closed on every use but a null test / type test of the formal.
// The literal is released at the call's end, so a callee that returned a lazy
// frame (declared return other than none / primitive) is declined as well.
bool Emitter::isObjectFormalInspectOnlyArgPosition(const ast::CallExpr& call,
                                                   std::size_t ai) const {
    if (!call.callee) return false;
    auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*call.callee));
    if (!ms || ms->isOperator || ctx_.isImported(ms)) return false;
    // SEAM-ACCESSOR: the imported case is declined on the line above; this AST
    // read is reached only for a locally compiled callee (as the sibling).
    auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
    if (!md) return false;
    if (isAsyncMethod(ms)) return false;
    if (md->bodyKind == ast::MethodBodyKind::Block && containsYield(md->stmts))
        return false;
    if (!md->genericParams.empty() || (ms->parent && !ms->parent->genericParams.empty()))
        return false;
    if (md->returnType) {
        const sema::TypeRef* rt = ctx_.resolvedType(*md->returnType);
        if (!rt || rt->kind != sema::TypeRef::Kind::Primitive) return false;
    }
    if (call.args.size() != md->params.size() || ai >= md->params.size())
        return false;
    for (const auto& a : call.args)
        if (!a.name.empty() || !a.modifier.empty() || a.isDiscard) return false;
    const ast::Param& p = md->params[ai];
    if (!p.modifier.empty() || !p.type) return false;
    const sema::TypeRef* ft = ctx_.resolvedType(*p.type);
    if (!ft || ft->kind != sema::TypeRef::Kind::Primitive ||
        ft->primitive != sema::PrimitiveType::Object)
        return false;
    // fix #9061 (§28.9 / §8.1 / §27.5, v0.359): also a callee that STORES the
    // formal into a dynamic function-value field, whose store retains.
    return calleeBodyUsesFormalOnlyByInvocationOrInspection(*md, p.name) ||
           calleeBodyUsesFormalOnlyByInvocationInspectionOrFnvalFieldStore(
               ctx_, *md, p.name);
}


// §28.9 / §8.1 (v0.361): is a function value bound to the `Object` formal
// `pi` of `callee` only BORROWED for the call? An `Object` formal is not a
// counted slot (keepFnValueAtObjectSlot), so the caller's value keeps a
// reference unless the callee's body provably holds none past the call: the
// box's proof (isCalleeParamNonEscaping, #2952), or #8843's body walk -- the
// formal is only tested / invoked, or stored into a dynamic function-value
// field, whose store takes its own reference (#9061). #8843's walk reads the
// formal by name, so it holds for a method of a generic class too (#8927);
// the field-store arm keeps #8843's non-generic bound.
bool Emitter::objectFormalBorrowsFnValue(const ast::Member* callee,
                                         std::size_t pi) {
    if (!callee) return false;
    if (isCalleeParamNonEscaping(callee, pi)) return true;
    auto* md = dynamic_cast<const ast::MethodDecl*>(callee);
    if (!md || pi >= md->params.size()) return false;
    for (std::string_view mod : md->modifiers)
        if (mod == "async") return false;
    if (md->bodyKind == ast::MethodBodyKind::Block && containsYield(md->stmts))
        return false;
    if (md->returnType) {
        const sema::TypeRef* rt = ctx_.resolvedType(*md->returnType);
        if (!rt || rt->kind != sema::TypeRef::Kind::Primitive) return false;
    }
    const ast::Param& p = md->params[pi];
    if (!p.modifier.empty() || !p.type) return false;
    const sema::TypeRef* ft = ctx_.resolvedType(*p.type);
    if (!ft || ft->kind != sema::TypeRef::Kind::Primitive ||
        ft->primitive != sema::PrimitiveType::Object)
        return false;
    if (calleeBodyUsesFormalOnlyByInvocationOrInspection(*md, p.name))
        return true;
    const sema::MethodSymbol* ms = currentCalleeSym_;
    if (!ms || ms->decl != md || !md->genericParams.empty() ||
        (ms->parent && !ms->parent->genericParams.empty()))
        return false;
    return calleeBodyUsesFormalOnlyByInvocationInspectionOrFnvalFieldStore(
        ctx_, *md, p.name);
}


// #429 (closure RETURN category) / §28.9 / §28.3: see the declaration in
// LlvmBackend_impl.hpp. A returned IDENTIFIER names a closure-typed LOCAL
// that owns a +1 in its slot when EITHER its initializer is a +1 closure
// producer (lambda / method-ref, from isPlusOneClosureProducer — the
// producer's +1 was transferred into the slot) OR it is in
// closureReleaseEligible_ (proven non-escaping at bind, will be released at
// scope end — the slot still holds the producer's single reference). In both
// cases the return must TRANSFER that +1 to the caller rather than mint a
// second one (which would leak, since the escaped local is not released at
// scope end). Gated on the analyzed function so the eligibility sets describe
// THIS body (a lambda/thunk body whose locals were not walked returns false
// here → its returns fall back to the retain path, which is safe — at worst
// a leak, never a UAF/double-free). Parallel to returnedStringLocalOwnsPlusOne.
// fix #8743 (§28.9 / §30.5, v0.359): is `valueExpr` the `b` of a `return b;`
// that hands this frame's reference to a function value over to the task -
// see closureObjectReturnTransfer_. The fn-token test is
// returnedClosureLocalOwnsPlusOne's: the set describes the body being lowered.
bool Emitter::asyncReturnTransfersClosureLocal(
        const ast::Expr* valueExpr) const {
    if (currentFn_ != closureReleaseEligibleFn_) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(valueExpr);
    if (!id) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    return loc && loc->decl &&
           closureObjectReturnTransfer_.count(
               static_cast<const void*>(loc->decl)) != 0;
}

bool Emitter::returnedClosureLocalOwnsPlusOne(const ast::Expr* e) const {
    if (currentFn_ != closureReleaseEligibleFn_) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    if (!id) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc || !loc->decl) return false;
    const void* declNode = static_cast<const void*>(loc->decl);
    // fix #3757 follow-up (§27.5 / §28.9, v0.286): the decl must belong to the
    // body being lowered — mirrors #2817's identical fix for
    // returnedStringLocalOwnsPlusOne exactly, and for the identical reason: the
    // fn-token guard above (`currentFn_ != closureReleaseEligibleFn_`) does not
    // establish that on its own. A lambda body can NAME an enclosing local (a
    // §27.5 CAPTURE, not a local of this body at all) — e.g.
    // `var f := lambda(): () -> int => do return inner; end;` where `inner` is
    // declared in the ENCLOSING scope. Without this test, the producer branch
    // below re-derives "+1 producer initializer" from `inner`'s OWN (enclosing)
    // declaration and reports "owns +1" for a reference this body does not own
    // at all — skipping the return-site mint that pairs with the capturing
    // env's later `bz_closure_release`, so the caller's use of the returned
    // closure races the capture's own release: a heap-use-after-free (measured
    // via `bz$lam$…$envdtor` freeing the cell before a later closure call reads
    // it). This was UNREACHABLE for the SYNC-LAMBDA venue before #3757/#3762
    // pinned closureReleaseEligibleFn_ there — that venue could never satisfy
    // `currentFn_ == closureReleaseEligibleFn_` before this commit, so it
    // could never reach this predicate's body at all. (It WAS already
    // independently reachable via `emitAsyncLambda`'s resume fn, which has
    // pinned this token unconditionally since long before this commit —
    // filed separately as #3773, since that venue's own fix needs a file
    // this commit does not own.) Pinning the token for a NEW venue is
    // precisely what LANE_RULES §7 calls "giving a previously-inert slot a
    // real value" — it makes this pre-existing, latent defect newly
    // reachable FOR THIS VENUE, and it must be fixed in the same change.
    // closureLocalCandidates_ (LlvmBackend_impl.hpp) is the closure twin of
    // stringLocalCandidates_ — every candidate collectClosureReleaseEligible's
    // scan found WITHIN the analyzed body, so membership proves `declNode`
    // belongs to THIS body rather than an enclosing one.
    if (!closureLocalCandidates_.count(declNode)) return false;
    // fix #8480 (§28.9, v0.357): an assigned-to local whose scope-end release
    // is armed although its value leaves the frame
    // (`closureEscapingScopeEndRelease_`). The slot's reference is released
    // at scope end on EVERY exit, the returning one included (`lowerReturn`
    // keeps that release on the return edge), so the return must MINT the
    // caller's reference: answer "does not own". Asked before the producer
    // arm below, whose "the slot's +1 is transferred" answer is only right
    // for a slot nothing else releases.
    if (closureEscapingScopeEndRelease_.count(declNode)) return false;
    // A producer-initialized closure local: the lambda / method-ref +1 was
    // transferred into the slot (closureReleaseEligible_ or not — the slot
    // always holds the producer's +1).
    // fix #3402 (§21.1 / §27.5 / §28.9, v0.283): read the declaration through
    // the shared `localDeclInitView`, so a §21.1 runtime `const` binding
    // (LocalConstDecl) answers the same way its `var` twin does. `lowerStmt`
    // routes BOTH spellings through the same `lowerLocalDecl`, so the slot
    // holds the producer's single +1 in both — and the premise this branch
    // rests on ("the slot still holds the producer's +1 at the return") is
    // STRONGER for a `const`: §21.1 makes it "not an assignable location", so
    // the reassignment that could displace a `var`'s producer reference before
    // the return cannot be spelled at all. Before this, `const f := lambda…;
    // return f;` fell through to the retain path and minted a SECOND
    // reference, so the cell's count never reached 0 (52 bytes / 3 allocations
    // measured, where the `var` twin was clean).
    LocalDeclInitView dv = localDeclInitView(loc->decl);
    // fix #8925 (§27.5 / §28.9, v0.359): the producer arm must recognise the
    // SAME producers the candidate walk admits. `collectClosureReleaseEligible`'s
    // producer walk (LlvmBackend_Setup.cpp ~L44283) has read
    //     isPlusOneClosureProducer || isUserMethodClosureReturnCall ||
    //     isLambdaClosureReturnCall || isAwaitedClosureReturnCall
    // since fix #2714, so a closure local initialised from a CLOSURE-RETURNING
    // CALL (`var f: () -> int := g();`) is a candidate whose slot holds the
    // CALL's single +1 — the callee's own body minted it and transferred it
    // (#2714's reasoning). This arm recognised only `isPlusOneClosureProducer`,
    // which DELIBERATELY declines every `CallExpr`, so for a call-initialised
    // local it answered "does not own": the return site then MINTED a second
    // +1 (the retain at LlvmBackend_Stmts.cpp ~L4794) while the slot's own +1
    // was never dropped — the caller dropped the minted one and the slot's
    // leaked (MEASURED on r43-f45-toolchain @ 86ced0bec: 64 B in 1 allocation
    // per call). The PRODUCER-initialised twin (`var f: () -> int := lambda()
    // => 3; return f;`) was clean because this arm DID fire for it, so the
    // return TRANSFERRED the slot's reference instead of minting a second one.
    // The two spellings must agree; the fix is to mirror the candidate walk's
    // producer set here, exactly as fix #8969 did for the REASSIGNMENT path
    // (`lowerClosureLocalReassign`'s own `isProducer`).
    if (dv.init && !dv.isUsing &&
        (isPlusOneClosureProducer(dv.init) ||
         isUserMethodClosureReturnCall(dv.init) ||
         isLambdaClosureReturnCall(dv.init) ||
         isAwaitedClosureReturnCall(dv.init))) {
        const sema::TypeRef* lt = nullptr;
        if (dv.type) lt = ctx_.resolvedType(*dv.type);
        if (!lt) lt = ctx_.exprType(*dv.init);
        return lt && lt->kind == sema::TypeRef::Kind::Function;
    }
    // A non-escaping closure local also in closureReleaseEligible_ was
    // proven to own its single +1 (codegen registered its scope-end release).
    if (closureReleaseEligible_.count(declNode)) return true;
    // fix #2714 (§27.5 / §28.9, v0.286): a non-escaping BORROW-initialized
    // closure local in `closureBorrowRetainEligible_` was proven to own its
    // single +1 too — codegen emitted a bind-time `bz_closure_retain` for it
    // (the slot holds an independent reference, not the source's), and
    // registered a scope-end `bz_closure_release` to balance it. Treating it
    // as a +1 owner here makes the return-site mint (envdtor) skip its own
    // retain, exactly as for the producer side — without this, returning a
    // borrow-local-initialized closure would mint a SECOND reference and
    // either leak (no one decremented it) or over-release the bind-time
    // retain's twin (a UAF once the envdtor reads through the now-dangling
    // cell). Mirrors the producer arm directly above.
    if (closureBorrowRetainEligible_.count(declNode)) return true;
    // fix #8479 (§27.5 / §28.9, v0.357): an alias that took its own
    // reference at the bind (`closureAliasOwned_`) owns exactly one, like a
    // producer-initialized local. An alias collectClosureReleaseEligible
    // classified was answered above (`closureEscapingScopeEndRelease_`: the
    // return mints and the scope-end release stays; `closureReleaseEligible_`:
    // the return transfers and the release is erased on the return edge).
    // What reaches this line is an alias whose slot a lambda CAPTURED: its
    // reference lives in the capture cell, the frame releases nothing, and
    // for a captured local that is returned by name the capturing env's
    // destructor does not release the cell's contents either
    // (`capturedLocalReturnedByName`, fix #4198) — the `return` is that
    // protocol's silent TRANSFER, exactly as for the producer-initialized
    // twin above. Minting instead leaked the bind's reference on every call
    // (MEASURED: `var cmp := g; var h := lambda() => cmp(3, 1); … return
    // cmp;`, 64 B per call before this fix — the mint sat on top of a
    // reference nothing released).
    if (closureAliasOwned_.count(declNode)) return true;
    return false;
}

// fix #8141 (§17.1 L12 / §28.9, v0.355): `Pick() ?? throw …` returned from a
// method whose declared return type is a function type. lowerCoalesce
// (LlvmBackend_Exprs2.cpp) normalizes only a `string` `??`; for a closure it
// yields the selected arm's own reference. When every value-yielding arm is a
// +1 transfer (a `throw` or `null` arm yields no reference), the result is
// already the caller's +1 and the return-site mint must not add a second one
// (MEASURED: `function_value_at_object_spec_12_7_5978`'s `Rx` — 64 B per call
// leaked once the arrow face minted). A closure-owning LOCAL operand is
// deliberately NOT a transfer here: only a returned bare identifier hands its
// slot's +1 over (returnedClosureLocalOwnsPlusOne); inside `??` the local
// keeps its scope-end release, so its value is a borrow the mint must cover.
bool Emitter::isCoalescedClosureTransfer(const ast::Expr* e) const {
    auto* bin = dynamic_cast<const ast::BinaryExpr*>(e);
    if (!bin || bin->op != "??" || !bin->left || !bin->right) return false;
    auto transfers = [&](const ast::Expr* x) {
        return isPlusOneClosureProducer(x) ||
               isUserMethodClosureReturnCall(x) ||
               isLambdaClosureReturnCall(x) || isCoalescedClosureTransfer(x);
    };
    if (!transfers(bin->left.get())) return false;
    const ast::Expr* r = bin->right.get();
    return dynamic_cast<const ast::ThrowExpr*>(r) != nullptr ||
           dynamic_cast<const ast::NullLiteralExpr*>(r) != nullptr ||
           transfers(r);
}


// #429 (closure FIELD-STORE) / §28.9: see the declaration in
// LlvmBackend_impl.hpp. A target expression is a closure-typed class
// instance field / auto-property lvalue iff:
//   - its resolved type is a function type (Kind::Function),
//   - it is NOT a plain local / parameter slot,
//   - it is NOT a ref/out alias,
//   - it is NOT a program-lifetime static field,
//   - its symbol is a FieldSymbol or auto-property of a CLASS (not a record).
// Parallel to isStringFieldLvalue for strings.
bool Emitter::isClosureFieldLvalue(const ast::Expr& target) {
    const sema::TypeRef* rt = ctx_.exprType(target);
    if (!rt || rt->kind != sema::TypeRef::Kind::Function) return false;
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    if (auto* fs = dynamic_cast<sema::FieldSymbol*>(sym))
        return fs->parent && fs->parent->kind == ast::TypeDeclKind::Class;
    // fix #2504: an imported auto-property (decl-null, so the AST-only
    // hasAstAutoPropertyDecl misses it) is still class field storage.
    if (sema::isAutoPropertyStorageSymbol(sym, ctx_)) {
        auto* ms = dynamic_cast<sema::MemberSymbol*>(sym);
        return ms && ms->parent && ms->parent->kind == ast::TypeDeclKind::Class;
    }
    return false;
}


// #9543 lane G (§28.9 / §9.7, v0.361): see the declaration. The record twin
// of isClosureFieldLvalue just above: the same exclusions, a RECORD parent.
bool Emitter::isRecordFnComponentLvalue(const ast::Expr& target) {
    const sema::TypeRef* rt = ctx_.exprType(target);
    if (!rt || rt->kind != sema::TypeRef::Kind::Function) return false;
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    if (auto* fs = dynamic_cast<sema::FieldSymbol*>(sym))
        return fs->parent && fs->parent->kind == ast::TypeDeclKind::Record;
    if (sema::isAutoPropertyStorageSymbol(sym, ctx_)) {
        auto* ms = dynamic_cast<sema::MemberSymbol*>(sym);
        return ms && ms->parent &&
               ms->parent->kind == ast::TypeDeclKind::Record;
    }
    return false;
}


// #9543 lane G (§28.9 / §9.7, v0.361): see the declaration. The escape walk
// admits exactly the `b.F := …` store this answers true for (a plain `:=`
// whose target is a function-typed record component read straight off the
// tracked local), so the two must agree: the walk's admission is what lets
// the release be registered, and this store is what keeps it balanced.
bool Emitter::isOwnedRecordFnComponentStore(const ast::Expr& target) {
    if (currentFn_ != recordClosureReleaseEligibleFn_) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&target);
    if (!ma || !ma->target) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id) return false;
    auto* loc = dynamic_cast<const sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc || !loc->decl ||
        !recordClosureReleaseRegistered_.count(
            static_cast<const void*>(loc->decl)))
        return false;
    return isRecordFnComponentLvalue(target);
}


// #9543 lane G (§28.9 / §9.7, v0.361): see the declaration. The imported
// twin of the record component store in lowerStmt's AssignmentStmt arm; keep
// the two in lockstep (the same two predicates, the same adopt, the same
// release of the displaced value after the store). The shape is decided
// before `value` is lowered, so a target this declines is lowered once, by
// whoever takes it (#2204).
bool Emitter::lowerImportedRecordFnPropertyStore(const ast::Expr& target,
                                                 const ast::Expr& value) {
    if (!protoUniformFn()) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&target);
    if (!ma || !ma->target) return false;
    auto* ps = dynamic_cast<sema::PropertySymbol*>(ctx_.exprSymbol(*ma));
    if (!ps || ps->isIndexer || !importedPropSetterFns_.count(ps))
        return false;
    if (!isRecordFnComponentLvalue(target)) return false;
    llvm::Value* v = lowerExpr(value);
    // #9543 step F1: the value with its cleanup's handle, read before the
    // receiver's own lowering below replaces the result register.
    const ManagedValue vMv = followManaged(ManagedValue{}, v);
    if (!v) return false;
    if (v->getType()->isPointerTy()) {
        // The component's own slot in the receiver's storage, at the
        // IMPORTER's layout of the receiver's type: the address the record's
        // scope-end release (emitRecordClosureFieldReleases) reads.
        llvm::Value* slot = nullptr;
        if (isOwnedRecordFnComponentStore(target)) {
            llvm::Type* recTy = nullptr;
            llvm::Value* recAddr = lvalueAddr(*ma->target, recTy);
            auto idxIt = fieldIndex_.find(ps);
            auto* st = recTy ? llvm::dyn_cast<llvm::StructType>(recTy)
                             : nullptr;
            if (recAddr && st && idxIt != fieldIndex_.end() &&
                idxIt->second < st->getNumElements() &&
                st->getElementType(idxIt->second)->isPointerTy())
                slot = builder_.CreateStructGEP(st, recAddr, idxIt->second,
                                                "proto.rec.imp.addr");
        }
        if (slot) {
            // The owned store goes through that slot itself, not through the
            // exporter's stub. The stub is the same bare store, but compiled
            // at the exporter's layout of the record, and for a GENERIC record
            // that is the type-erased layout (#3350): at an instantiation
            // whose layout differs (`GR<long>`, a component after a `T?`
            // field) it writes another offset. The displaced value read here,
            // the store and the scope-end release must be one address, or the
            // release gives back a value this store already released.
            llvm::Value* old =
                builder_.CreateLoad(ptrTy(), slot, "proto.rec.imp.old");
            forwardIntoHeapSlot(managedAs(vMv, v), &value);
            builder_.CreateStore(v, slot);
            refs_->emitClosureRelease(old);
            return true;
        }
        auto* tid = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
        const bool thisStore = tid && tid->name == "this";
        // fix #10525: see the same-module store in lowerStmt.
        if (thisStore || !isOwnedFnLocalRead(&value) ||
            !recordFnLocalStoreAliasSafe_.count(ma))
            protoRecordAdopt(managedAs(vMv, v), &value);
    }
    return lowerImportedPropertySetValue(target, v, &value);
}


// #9543 lane G (§9.7 / §28.9, v0.361): see the declaration. The type a record
// copy `var c := b;` / `const c := b;` holds, when it is the record's own
// (non-nullable) type and that record has a function-typed component; null
// otherwise. One definition, asked by the collector (which marks the copy)
// and by lowerLocalDecl (which takes the references), so the two agree.
const sema::TypeRef* Emitter::retainableRecordClosureCopyType(
        const ast::Node* copyDecl) {
    const LocalDeclInitView v = localDeclInitView(copyDecl);
    if (!v.init || v.isUsing) return nullptr;
    const sema::TypeRef* it = ctx_.exprType(*v.init);
    if (!isRecordWithClosureFieldsTypeRef(it)) return nullptr;
    const sema::TypeRef* tr = v.type ? ctx_.resolvedType(*v.type) : it;
    if (!isRecordWithClosureFieldsTypeRef(tr) ||
        tr->declaration != it->declaration)
        return nullptr;
    return tr;
}

// fix #10506 (§9 / §9.7 / §28.9, v0.361): the SHAPE of a WHOLE-RECORD
// ASSIGNMENT copy — the assignment form of the declaration copy the lane-G
// fix already handles (`var c := b;`, `retainableRecordClosureCopyType`
// above). ONE definition, asked by the escape walk (which relaxes the
// conservative escape for this shape) and by the assignment lowering (which
// gives the copy its own references), so the two cannot disagree: a copy the
// walk admits is a copy the lowering gives references of its own, and a copy
// the lowering does not handle is a copy the walk still treats as an escape.
//
// THE SHAPE.
//   * the ASSIGNMENT is a plain `:=`;
//   * the TARGET is a plain LOCAL (not a field, not a ref parameter) whose
//     type is the record's own NON-NULLABLE type, and that record has a
//     function-typed component (a record with none has nothing to take a
//     reference of);
//   * the SOURCE is either
//       1. another LOCAL of the SAME record type — a COPY: §9 (v0.361)
//          "Records have value semantics: assignment copies the value",
//          §9.7 (v0.361) records support only copy semantics. The copy's
//          components are the source's cells, so the copy takes a reference
//          per function-typed component (`emitRecordClosureFieldRetains`,
//          the same call the declaration copy makes); or
//       2. a FRESH construction of the same record type whose components the
//          record OWNS (`freshClosureRecordOwnsItsComponents`) — the record
//          already holds those references, so the copy takes none.
//
// The result is 0 (not such an assignment), 1 (a copy of a record local) or
// 2 (a fresh construction).
int Emitter::recordCopyAssignKind(const ast::AssignmentStmt& as) {
    if (as.op != ":=" || !as.target || !as.value) return 0;
    // the TARGET: a plain local of the record's own type.
    auto* tid = dynamic_cast<const ast::IdentifierExpr*>(as.target.get());
    if (!tid) return 0;
    auto* tloc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*tid));
    if (!tloc || !tloc->decl) return 0;
    const sema::TypeRef* ttr = ctx_.exprType(*as.target);
    if (!ttr || ttr->nullable || ttr->kind != sema::TypeRef::Kind::Named ||
        !ttr->declaration ||
        ttr->declaration->kind != ast::TypeDeclKind::Record)
        return 0;
    if (!recordHasClosureFields(ttr)) return 0;
    // the SOURCE: the SAME record type.
    const sema::TypeRef* str = ctx_.exprType(*as.value);
    if (!str || str->nullable || str->kind != sema::TypeRef::Kind::Named ||
        !str->declaration || str->declaration != ttr->declaration)
        return 0;
    // 1 — a copy of a record LOCAL.
    if (auto* sid = dynamic_cast<const ast::IdentifierExpr*>(as.value.get())) {
        auto* sloc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*sid));
        return (sloc && sloc->decl) ? 1 : 0;
    }
    // 2 — a fresh construction whose components the record owns.
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(as.value.get()))
        return freshClosureRecordOwnsItsComponents(ne, ttr) ? 2 : 0;
    return 0;
}

// #9543 lane G (§9.7 / §28.9, v0.361): see the declaration. Since step P0.3
// the walk is emitRecordClosureFieldReleases' own by construction: both are
// `emitPlanLeaves` over the same component plan (closure reach), so a
// component one visits and the other does not cannot arise.
void Emitter::emitRecordClosureFieldRetains(llvm::Value* recAddr,
                                             const sema::TypeRef* tr) {
    if (!recAddr || !tr || tr->kind != sema::TypeRef::Kind::Named ||
        !tr->declaration ||
        tr->declaration->kind != ast::TypeDeclKind::Record)
        return;
    // #9543 step P0.3: the closure copy of the record's component plan; a
    // fresh load of each component, so a plain retain (null-safe: a
    // never-assigned slot is null).
    emitPlanLeaves(recAddr, componentPlanOf(tr), RcKind::Closure,
                   LeafOp::Retain);
}


// fix #9096 / #9123 / #9124 (§28.9 / §27.5 / §28.3 / §28.3.11, v0.359): is
// the CALLEE of this call a READ of a class field's / auto-property's function
// value? The declaration's comment carries the rationale; this is the ONE
// copy, asked by every call-through-a-holder arm.
//
// It was a LOCAL LAMBDA inside `lowerCallDispatch` (LlvmBackend_Calls2.cpp)
// until #9123: the null-conditional arm that lowers `f?(args)` lives in
// LlvmBackend_Exprs.cpp, a DIFFERENT translation unit, which cannot see a
// local lambda — so the predicate became a member, and the two arms now ask
// the SAME question instead of two copies of it.
//
// The transparent wrappers are stripped first: §17.12's null-forgiving `!`
// (`x!` is `x`'s own read) and §17.4's `as` cast (`x as T` is "a borrow of
// `x`", the SAME value) both name the SAME holder the operand names.
bool Emitter::calleeReadsClosureField(const ast::Expr* callee) {
    if (!callee) return false;
    const ast::Expr* e = callee;
    while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e))
        e = pb->operand.get();
    if (auto* te = dynamic_cast<const ast::TypeTestExpr*>(e))
        if (te->op == "as" && te->operand)
            e = te->operand.get();
    return e && isClosureFieldLvalue(*e);
}


// fix #9163 (§28.9 / §27.5 / §28.3 / §28.3.11, v0.359): does this
// property's getter LEND a HOLDER's function value — is the getter's body a
// READ of a function-typed CLASS FIELD, so that the value the read yields is
// the FIELD's own value and the field keeps the only reference on it?
//
// THE SHAPE. An EXPRESSION-bodied getter (§23.2's `property P: T => expr;`,
// or an accessor's `get => expr;` inside a block-form property) has no frame
// of its own: its body is INLINED in the reader's frame
// (`computedGetterOf` → `lowerExpr(*getter)`, LlvmBackend_Exprs.cpp). When
// that body reads a FIELD (`property P: (Hx) -> int => _q;`), the read is a
// BORROW of the field's own reference — §28.9's *Accessor faces are uniform
// across type kinds* ("A property or indexer **read** is a lend for every
// declared type … a getter never transfers a reclamation obligation to its
// reader") and §28.3's *Function-typed holders* ("A function value **read**
// from any holder — a field, a property or indexer … — carries the empty
// set"). The reader owns nothing, and the FIELD's reference is the only one.
//
// WHY THE QUESTION IS NEW. `calleeReadsClosureField` asks about the CALLEE
// expression itself: the callee's symbol is a FieldSymbol / auto-property, so
// the holder is the field. Here the callee's symbol is a PropertySymbol — a
// COMPUTED property — and the holder is the field the GETTER reads, one level
// down. #9124 fixed the auto-property spelling of the same question (the
// holder is the property's own backing field); this predicate is the
// computed-property spelling, where the holder is the field INSIDE the
// getter.
//
// MEASURED (issue #9163): a heap-use-after-free in `lam$1`, freed by
// `bz$lam$1$envdtor` — the callee displaces the field (`x.Drop()` sets
// `_q := lambda(x: Hx) => 0;`), which releases the field's reference; if it
// was the last one, the closure object (with the capture cells §27.5
// heap-allocates in it) is freed while its body still reads them.
//
// THE GATES.
//   * not an indexer (a different emitter);
//   * not slot-dispatched (`propGetSlot_` / `ifacePropertyGetIndex_`): a
//     virtual or interface read runs the OVERRIDE's getter, a different body,
//     whose borrow this classification cannot see — the interface spelling is
//     #9147's own arm, which takes a reference of its own for the same
//     reason;
//   * the getter must be the EXPRESSION-bodied one (`computedGetterOf` — the
//     body the READ SITE inlines). The BLOCK-bodied getter is the other
//     predicate's business: it is emitted OUT OF LINE and its `return` either
//     TRANSFERS the returned local's +1 to the reader or RETAINS one
//     reference for the reader (`blockGetterMintsClosureRef`, #8763), so the
//     reader DOES own a reference there and needs none of its own;
//   * the body must read a function-typed CLASS FIELD (`isClosureFieldLvalue`
//     — the SAME predicate the field store and `calleeReadsClosureField` use):
//     a class field keeps an INDEPENDENT +1 on the closure cell (retained at
//     store, released on the owner's disposal), so a reference taken over for
//     the call refers to something that EXISTS. A record's function-typed
//     component is a BORROW (§9) and holds no such reference; a static field
//     is excluded too — §22.12 rule 2's static store never disposes, so
//     every admissible static keeps its referents alive to process exit
//     (§22.13) and there is no reference to take over. Neither is touched.
//
// The transparent wrappers are stripped first, exactly as
// `calleeReadsClosureField` strips them: §17.12's null-forgiving `!` (`x!`
// is `x`'s own read) and §17.4's `as` cast (`x as T` is "a borrow of `x`",
// the SAME value) both name the SAME holder the operand names.
bool Emitter::propertyGetterLendsClosureField(sema::PropertySymbol* ps) {
    if (!ps) return false;
    if (ps->isIndexer) return false;
    if (propGetSlot_.count(ps) || ifacePropertyGetIndex_.count(ps))
        return false;
    // The getter's body — the expression the READ SITE inlines.
    const ast::Expr* body = computedGetterOf(ps);
    if (!body) return false;
    const ast::Expr* e = body;
    while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e))
        e = pb->operand.get();
    if (auto* te = dynamic_cast<const ast::TypeTestExpr*>(e))
        if (te->op == "as" && te->operand)
            e = te->operand.get();
    return e && isClosureFieldLvalue(*e);
}


// #429 (closure FIELD-STORE) / §28.9: see the declaration in
// LlvmBackend_impl.hpp. Store `newVal` into the class closure field at
// `fieldAddr` with retain-new / release-old, giving the field an INDEPENDENT
// +1. Order: load-old → retain-or-transfer-new → store-new → release-old.
// Retaining the new value BEFORE releasing the old makes a self-assignment
// safe (rc dips +1 then back, never transiently 0). A +1 producer (a lambda,
// a method-ref, or a user-defined closure-returning call) is TRANSFERRED (no
// retain — its single reference becomes the field's); anything else is
// RETAINED. bz_closure_retain/release are null-safe and no-ops on null.
// Parallel to lowerStringFieldStore for strings.
bool Emitter::lowerClosureFieldStore(const ast::Expr& target,
                                     llvm::Value* fieldAddr,
                                     const ManagedValue& newMv,
                                     const ast::Expr* valueExpr) {
    llvm::Value* newVal = newMv.value();
    // fix #9112 (§28.9 / §14.1, v0.359): a bare-`T` class field stored from
    // inside the generic body at `T = () -> int` (Box<T>'s constructor
    // `item := x`, a method's `item := x`). It is the same §28.11
    // *runtime-managed reference* slot as a directly-declared function-typed
    // field, so the store takes the field's own reference as the concrete arm
    // below does (retain-or-transfer-new, store-new). This is the TAKE half of
    // the pair whose DISCHARGE half is isTypeParamFunctionStorageMember's
    // release at the owner's disposal.
    //
    // fix #10804 (§28.9 / §9.7 / §28.3, v0.363): the RECORD twin's half of
    // the same pair — a record's COMPONENT declared at a bare type parameter,
    // at an instantiation that binds that parameter to a function type
    // (`record R<T> public v: T; constructor(v: T) this.v := v;` at
    // `R<() -> long>`). THE DEFECT: the store was a BARE store, so the
    // component ALIASED the construction site's producer cell, whose only
    // owner was that site's statement temp — released at the end of the
    // construction statement, while the record still named the cell. The next
    // read of the component then retained a FREED cell: a heap-use-after-free
    // (issue #10804, MEASURED under ASan: "heap-use-after-free ... freed by
    // bz_closure_release ... in main").
    //
    // THE FIX: §28.9's *Held while referenced* makes the component a live
    // location that refers to the runtime-managed value, so its slot holds a
    // reference of its own — the same TAKE half the class field takes here.
    // The right-hand side is a BORROW in the record's case (the constructor's
    // own parameter, §28.14's call-bounded contract), so the store RETAINS:
    // the component's count is independent of the parameter's. Its DISCHARGE
    // half is the record local's scope-end `recordClosureFields` release (a
    // record has no disposer, §9.7).
    //
    // fix-forward #9112 (§28.9 / §9.7, v0.359): the displaced value is NOT
    // released (fix #4965's leak-over-UAF default, kept). The release would
    // be sound only if no un-referenced alias of the field existed anywhere,
    // and one does: a method whose declared return is the bare `T` hands its
    // caller the field's pointer with no reference of its own (#9239), so
    // `var r := b.Get(); b.Set(lambda() => 7); r()` — or the same alias held
    // in ANOTHER generic function, `var old := b.Get(); b.Set(x); return
    // old;` — would call a freed closure. MEASURED with the release: a
    // heap-use-after-free on both, where staging is clean or leaking. §28.9
    // gives the value a runtime-managed lifetime that the alias must be able
    // to rely on, so the store keeps the displaced +1 (one cell leaked per
    // overwrite) until #9239 gives the alias its own reference; then this arm
    // can release the old value exactly as the concrete arm below does.
    if (isTypeParamFunctionFieldLvalue(target)) {
        if (!fieldAddr || !newVal || !newVal->getType()->isPointerTy())
            return false;
        // A self-assignment (`item := item`) keeps the one reference the
        // field already holds: with the displaced value kept, a retain of
        // the SAME pointer would be a +1 nothing gives back. The retain is
        // null-safe, so the unchanged case retains null (a no-op).
        llvm::Value* oldVal =
            builder_.CreateLoad(ptrTy(), fieldAddr, "tpclf.old");
        llvm::Value* changed =
            builder_.CreateICmpNE(oldVal, newVal, "tpclf.changed");
        refs_->emitClosureRetain(builder_.CreateSelect(
            changed, newVal, llvm::ConstantPointerNull::get(ptrTy()),
            "tpclf.retain"));
        builder_.CreateStore(newVal, fieldAddr);
        return true;
    }
    if (!isClosureFieldLvalue(target)) return false;
    if (!fieldAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), fieldAddr, "clf.old");
    // A +1 producer (lambda / method-ref / user closure-returning call) is
    // TRANSFERRED (no retain) — its single reference flows into the field.
    // A borrow (a local / param / field read / identifier) is RETAINED so
    // the field's count is independent of the source's. The transfer vs retain
    // decision mirrors lowerStringFieldStore.isPlusOneStringProducer exactly,
    // but for closure-valued expressions.
    retainFnValue(newMv);
    builder_.CreateStore(newVal, fieldAddr);
    refs_->emitClosureRelease(oldVal);
    return true;
}


// fix #4174: reassign a closure (function-typed) LOCAL/parameter slot with
// retain-new / release-old, keeping the slot's independent +1 across the
// overwrite. Internal refcounting-soundness fix, not an implementation of a
// specific spec rule (§27.5 never mentions reassignment; §28.9 declares
// function values runtime-managed but disclaims the reclaim MECHANISM;
// §28.7's drop-on-overwrite rule scopes itself away from function-typed
// locals, which can never be `owned` — see the regression test file's
// header for the full discussion). PARAMETER admission requires the paired
// bind-time retain in retainAssignedClosureParams (below) — a parameter's
// slot owns nothing at bind, so this release alone is unsound against one;
// see that function's own comment (fix #4174 follow-up).
//
// Without this, `f := lambda() => 42;` plain-stores the new value and the
// DISPLACED previous value (e.g. the `lambda() => 0` a prior `var f: () ->
// int := lambda() => 0;` transferred into the slot) is never released —
// measured as a 40-byte-per-reassignment LeakSanitizer leak (issue #4174's
// own repro). Order: load-old →
// retain-or-transfer-new → store-new → release-old (retain-before-release
// keeps a self-assignment `f := f;` transiently safe — the count dips +1
// then back, never transiently 0). A +1 producer (a lambda expression, a
// method reference, or a call to a user-defined closure-returning method —
// #429 RETURN category) is TRANSFERRED (no retain — its single reference
// becomes the slot's); anything else (a borrow: an existing closure-typed
// local/parameter/field read) is RETAINED so the slot owns an independent
// +1 (mirroring lowerClosureFieldStore's own retain-vs-transfer decision,
// same predicates). Restricted to a closure-typed LOCAL/parameter slot (NOT
// a field — that is lowerClosureFieldStore; NOT an array element / ref-out
// param / static field), matching lowerStringLocalReassign's own scope.
//
// The reassigned slot keeps owning its final value. That reference is
// released at SCOPE END (fix #8480, §28.9, v0.357 — see
// collectClosureReleaseEligible's post-walk verdict and
// `closureEscapingScopeEndRelease_`), unless the slot is a captured cell
// (the env destructor owns it). A reassigned local that verdict does not
// cover still gets the #4422 call-site release (`emitClosureCall`).
// fix #9327 (§28.9, §28.11, v0.359): is `target` a NULLABLE function-typed
// local that collectClosureReleaseEligible made an owned alias of an `Array`
// element read (`var g := arr[0];`)? Such a local holds its own reference from
// the bind, so each overwrite must take the new value's reference and give
// the old one back, exactly as the non-nullable alias's does; a plain store
// would leave the slot holding a value the scope-end release does not own.
// bz_closure_retain / bz_closure_release are null-safe, so a `null` on either
// side is a no-op. Keyed on the declaration the collect pass classified, and
// only for a type that is a nullable Function at the AST level.
bool Emitter::ownedNullableAliasTarget(const ast::Expr& target) const {
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(target));
    if (!loc || !loc->decl ||
        !closureAliasOwned_.count(static_cast<const void*>(loc->decl)))
        return false;
    const sema::TypeRef* tt = ctx_.exprType(target);
    return tt && tt->nullable && tt->kind == sema::TypeRef::Kind::Function;
}

// fix #9365 (§28.9, §27.5, v0.360): does the slot of the NULLABLE
// function-typed LOCAL `target` own a reference to the value it holds?
//
// THE CLOSURE TWIN of stringLocalSlotOwnsRef (the `string?` local's own
// answer to the same question). §28.9: a function value is runtime-managed
// and lives until its LAST holder lets go — so a holder that owns a
// reference must give it back exactly once, and a value STORED into it
// must be one it owns.
//
// TRUE for the four shapes the closure-local machinery established:
//   - a PRODUCER-initialized local (`var g: (() -> int)? := lambda() => 1;`)
//     — the bind TRANSFERS the producer's +1 into the slot, and the
//     scope-end release gives it back;
//   - an OWNED ALIAS (`closureAliasOwned_`: a local bound from an `Array`
//     element read, from a borrowed `case` join, or from a borrowed read of
//     another function value) — the bind RETAINS;
//   - the ASSIGNED spelling (`var g: (() -> int)? := null; g := arr[0];`) —
//     the `null` initializer owns nothing, so the slot owns exactly what
//     its assignments give it from the first one on;
//   - a NO-INITIALIZER typed local the body assigns (`var g: (() -> int)?;
//     g := …;`) — the slot starts null (owning nothing) and the first
//     assignment gives it a reference.
//
// All four are in `closureLocalCandidates_` — the set
// collectClosureReleaseEligible filled with the closure-typed decls it
// FOUND in this body — so the answer is read from the very classification
// the scope-end release is armed from.
//
// FALSE for a local bound from a BORROW (`var g: (() -> int)? := f;`): the
// borrow arm admits the NON-nullable form only, so such a slot owns NOTHING
// and its overwrite must stay a plain store — that BIND is issue #8588's
// (a nullable alias bound from another function value), not this issue's.
//
// FALSE for a CAPTURED local: its slot is the shared CELL, and the capture
// machinery owns the cell's content (the env destructor, or the deferred
// content release that replaces it). The captured path has its own helper
// (lowerCapturedClosureLocalReassign) and its own classification
// (`closureLocalCapturedCell_`).
bool Emitter::closureLocalSlotOwnsRef(const ast::Expr& target) const {
    if (currentFn_ != closureReleaseEligibleFn_) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(target));
    if (!loc || !loc->decl) return false;
    const void* declNode = static_cast<const void*>(loc->decl);
    if (closureLocalCapturedCell_.count(declNode)) return false;
    return closureLocalCandidates_.count(declNode) != 0;
}

// #10758 (§19.3 / §28.9, v0.361): the PIN slot that holds the reference the
// arm took for the function-typed (#10767: or `string`) case binding
// `target` names — or null when `target` is not such a binding.
//
// THE PIN IS THE SLOT'S REFERENCE. §19.3 (v0.361), *Pattern binding and
// ownership*: a pattern binding "is non-destructive on the scrutinee: the
// scrutinee retains whatever ownership state it had, and the bound name is a
// borrow whose source is the scrutinee's source ... for runtime-managed
// scrutinees (string, function values), the binding is a shared reference."
// So the binding's own slot holds a BORROW of the scrutinee's value — the
// array's element, the dictionary's value — and the reference that keeps that
// value alive for the arm is the PIN's (pinFnCaseArmBindings). An overwrite of
// such a binding must move THAT reference from the displaced value to the new
// value, and must never release the scrutinee's own reference: the binding
// never owned it, and the source does.
//
// TWO SHAPES ARE DECLINED, both because the pin is not the slot's reference
// there:
//   * a binding a capture BOXED into a cell (§27.5): the binding's slot is
//     then the cell HOLDER, not the slot the pin was taken for, so the lookup
//     misses — and the captured path has its own discipline
//     (lowerCapturedClosureLocalReassign);
//   * a binding captured and REASSIGNED from inside a lambda body: that body
//     is another FUNCTION, and the pin belongs to the arm's function — the
//     parent check declines it.
llvm::AllocaInst* Emitter::casePinSlotFor(const ast::Expr& target) {
    if (!currentFn_) return nullptr;
    llvm::AllocaInst* slot = localSlot(target);
    if (!slot) return nullptr;
    auto it = casePinSlots_.find(slot);
    if (it == casePinSlots_.end()) return nullptr;
    llvm::AllocaInst* pin = it->second;
    if (!pin || pin->getFunction() != currentFn_) return nullptr;
    return pin;
}


bool Emitter::lowerClosureLocalReassign(const ast::Expr& target,
                                        llvm::Value* slotAddr, llvm::Type* elemTy,
                                        llvm::Value* newVal,
                                        const ast::Expr* valueExpr) {
    if (!slotAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    // Must be an actual LOCAL/parameter slot, closure-typed, a bare `ptr` slot.
    if (!localSlot(target)) return false;                  // not a local/param
    if (!elemTy || !elemTy->isPointerTy()) return false;    // not a `ptr` slot
    // A specialization's `T` slot at a function `T` is this slot too (§14.2).
    const sema::TypeRef* tt = resolveTypeParamRef(ctx_.exprType(target));
    if (!tt || tt->kind != sema::TypeRef::Kind::Function) return false;  // not closure-typed
    // fix #9365 (§28.9, §27.5, v0.360): a NULLABLE function-typed slot is
    // NOT left as a plain store when the slot OWNS a reference to the value
    // it holds (closureLocalSlotOwnsRef): the producer-initialized local
    // (`var g: (() -> int)? := lambda() => 1;`), the no-initializer typed
    // local the body assigns, and the owned alias #9327 admitted. Such a
    // slot holds ONE reference of its own — the producer's, transferred at
    // the bind, or the one its first assignment took — and the scope-end
    // release gives the last one back. A plain store would REPLACE that
    // reference with the source's: the slot would then name a value it does
    // not own, and the scope-end release would spend the SOURCE's
    // reference (issue #9365's shape (b): `var g: (() -> int)? := lambda() =>
    // 1; g := arr[0];` — "fatal: refcount over-release (closure)", the
    // array's element released twice).
    //
    // A nullable local that owns NOTHING (bound from a borrow — issue
    // #8588's bind) keeps the plain store: retaining there would leak a
    // reference no release gives back, and releasing there would drop the
    // SOURCE's reference. bz_closure_retain / bz_closure_release are
    // null-safe, so a `null` on either side is a no-op.
    if (tt->nullable && !protoUniformFn() && !ownedNullableAliasTarget(target) &&
        !closureLocalSlotOwnsRef(target))
        return false;
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), slotAddr, "clol.old");
    // #10758 (§19.3 / §28.9, v0.361): a CASE BINDING's slot holds a BORROW
    // (§19.3 — "the bound name is a borrow whose source is the scrutinee's
    // source"), not a reference of its own: the +1 that keeps the bound value
    // alive for the arm is the PIN's (pinFnCaseArmBindings), and the value the
    // slot names is the SCRUTINEE's — the array's element, the dictionary's
    // value, the record component's. An overwrite of such a binding must
    // therefore
    //
    //   * release ONLY the reference the slot itself holds — the PIN's, which
    //     belongs to the DISPLACED value — and never the scrutinee's own
    //     reference, which the SOURCE owns. Releasing that one is the
    //     over-release of issue #10758: the binding never owned it, and the
    //     runtime's §28.9 guard aborts the program ("bezel: fatal: refcount
    //     over-release (closure) — two releases for one reference"), because
    //     the arm's own pin release then drives the count below the
    //     reference the source still holds;
    //
    //   * give the NEW value the slot's reference, so the slot holds exactly
    //     ONE reference, as the +1-slot rule requires: a +1 producer
    //     TRANSFERS its reference into the pin, a borrow is RETAINED for it.
    //     The pin's arm-scope release then gives that one reference back.
    //
    // The order is the house one (load-old -> retain-or-transfer-new ->
    // store-new -> release-old), so a self-assignment `g := g;` is safe: the
    // count dips +1 then back, never transiently 0.
    if (llvm::AllocaInst* pin = casePinSlotFor(target)) {
        llvm::Value* pinOld =
            builder_.CreateLoad(ptrTy(), pin, "clol.pin.old");
        refs_->emitClosureRetain(newVal);
        builder_.CreateStore(newVal, slotAddr);
        builder_.CreateStore(newVal, pin);
        refs_->emitClosureRelease(pinOld);
        if (auto* loc = dynamic_cast<sema::LocalSymbol*>(
                ctx_.exprSymbol(target)))
            if (loc->decl &&
                !closureReassignedKeptAtExit_.count(
                    static_cast<const void*>(loc->decl)))
                closureLocalReassigned_.insert(static_cast<const void*>(loc->decl));
        return true;
    }
    refs_->emitClosureRetain(newVal);
    builder_.CreateStore(newVal, slotAddr);
    // fix #8753 (§28.9, v0.359): the old value may be one a store kept
    // without taking a reference (`fs.Add(b); b := g;`); the slot's
    // reference is then the one keeping it alive. See
    // closureReassignKeepsOld_.
    bool protoBorrowedParam = false;  // #9543: an un-retained param slot
    if (protoUniformFn())
        if (auto* psym = dynamic_cast<sema::ParameterSymbol*>(
                ctx_.exprSymbol(target)))
            // A captured parameter is written through its cell, and the
            // cell holds +1 (protoAdoptFnCell seeds it).
            protoBorrowedParam = !protoOwnedFnDecls_.count(psym) &&
                                 !llvm::isa<llvm::LoadInst>(slotAddr);
    if (protoUniformFn() ? !protoBorrowedParam
                         : !closureReassignKeepsOld_.count(
                               static_cast<const void*>(&target)))
        refs_->emitClosureRelease(oldVal);
    // fix #4422 (§27.5, v0.298): record the reassignment for
    // `emitClosureCall`'s call-site release. fix #8480 (§28.9, v0.357): the
    // slot owns its FINAL value's reference until scope end, and that is
    // where collectClosureReleaseEligible now releases it for every plain
    // reassigned local it classifies; the call-site release reads this set
    // only for a local with no scope-end release armed. fix #8753: a local
    // whose final value may be kept (closureReassignedKeptAtExit_) has no
    // release at all, the call-site one included.
    if (auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(target)))
        if (loc->decl &&
            !closureReassignedKeptAtExit_.count(
                static_cast<const void*>(loc->decl)))
            closureLocalReassigned_.insert(static_cast<const void*>(loc->decl));
    return true;
}


// fix #4227: reassign a captured closure-typed local with retain-new /
// release-old, for the captured-cell path that lowerClosureLocalReassign's
// own localSlot() gate cannot reach (the slot lives in the outer scope,
// not the current function's locals_). Mirrors lowerClosureLocalReassign's
// retain-before-release ordering exactly — self-assignment `f := f;` is safe
// (the count dips +1 then back, never transiently 0). A +1 producer (a
// lambda, a method reference, or a user-defined closure-returning call) is
// TRANSFERRED (no retain — its single reference becomes the cell's);
// anything else is RETAINED. No currentFn_ == closureReleaseEligibleFn_ gate:
// a captured local is always lowered in the CAPTURING lambda body, which
// has its own closureReleaseEligibleFn_ (never the outer scope's). The
// captured-cell path is unconditional, parallel to lowerClosureFieldStore
// for closure fields. bz_closure_retain/release are null-safe.
// See the regression test file header for the full citation discussion.
bool Emitter::lowerCapturedClosureLocalReassign(const ast::Expr& target,
                                               llvm::Value* cellAddr,
                                               llvm::Type* elemTy,
                                               llvm::Value* newVal,
                                               const ast::Expr* valueExpr) {
    if (!cellAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    // Must be a closure-typed captured local's cell.
    const sema::TypeRef* tt = resolveTypeParamRef(ctx_.exprType(target));
    if (!tt || tt->kind != sema::TypeRef::Kind::Function) return false;
    // nullable: a plain store, except for a local that owns its reference
    // from the bind (fix #9327, ownedNullableAliasTarget).
    if (tt->nullable && !protoUniformFn() && !ownedNullableAliasTarget(target))
        return false;  // #9543
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), cellAddr, "clccr.old");
    refs_->emitClosureRetain(newVal);
    builder_.CreateStore(newVal, cellAddr);
    refs_->emitClosureRelease(oldVal);
    return true;
}


// fix #10160 (§8.6 / §28.9 / §27.5, v0.361): the BOX twin of
// lowerCapturedClosureLocalReassign — the drop-on-overwrite of a §8.6 box
// that a store into a CAPTURED box-producer `Object?` local displaces.
//
// THE DEFECT. `var o: Object? := 3;` is a +1 box producer. A lambda that
// captures `o` is an escape for the scope-end box release, so the capture
// transfers the producer's +1 to the capturing env, whose destructor releases
// the CELL's FINAL content (§27.5 / §28.9, #672 / #802). The value the
// variable holds BETWEEN two stores is owned by NOBODY: the store that
// replaces it dropped the reference on the floor, and the box leaked —
// 24 B per store, MEASURED on the issue's repro as "4800 byte(s) leaked in
// 200 allocation(s)" over 200 iterations.
//
// THE FIX. The store gives the displaced value's reference back, THROUGH the
// cell, exactly once: the store's release DISCHARGES the env's claim on the
// value it replaces, and the envdtor's release claims the one the store left
// behind. Each box is therefore released exactly once — the chain
// v0 -> v1 -> ... -> vn, where the store that displaces v(i) releases it and
// the envdtor releases the final v(n).
//
// THE DISCRIMINATOR. The displaced value is released ONLY when it IS a §8.6
// box: `emitObjectSlotBoxOp` tells a box from a class instance, a string, a
// function value and null at RUN TIME (the pointer representations overlap,
// so the test cannot be static). A class instance in the cell belongs to the
// adoption rules (§28.3), not to the box rule, and is left alone.
//
// NO RETAIN OF THE NEW VALUE. The qualification (every write's source is a
// FRESH box or DEFINITELY not a box — `boxWriteUnmanaged` is empty) means
// the cell's content always carries its OWN reference: a fresh box's +1, or
// nothing at all. So the store needs no retain, and the envdtor releases the
// content the store left behind exactly once.
//
// THE STORE ITSELF IS NOT TAKEN OVER. The helper only DISCHARGES the
// displaced value; the assignment's own plain store (and the guarded local's
// write-back to its pre-boxing slot, `syncCellToOrigSlot`) still run, so the
// store's ADDRESSING is unchanged.
void Emitter::lowerCapturedBoxLocalReassign(const ast::Expr& target,
                                            llvm::Value* addr,
                                            llvm::Type* elemTy,
                                            llvm::Value* newVal) {
    if (!addr || !elemTy || !newVal) return;
    if (!elemTy->isPointerTy()) return;
    if (!newVal->getType()->isPointerTy()) return;
    const sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return;
    const auto* locSym = dynamic_cast<const sema::LocalSymbol*>(sym);
    if (!locSym || !locSym->decl) return;
    // The target must be a CAPTURED box-producer local whose store releases
    // the displaced box. In the ENCLOSING function the fact is keyed by the
    // declaration (the analysis belongs to that function); inside the
    // capturing lambda's BODY it is keyed by the captured symbol (the
    // capture site published it there — the body's own analysis is a
    // different function's).
    const bool enclosing =
        currentFn_ == boxCaptureLocalsFn_ &&
        capturedBoxReassignLocals_.count(
            static_cast<const void*>(locSym->decl)) != 0;
    const bool inLambdaBody = capturedBoxReassignSyms_.count(sym) != 0;
    if (!enclosing && !inLambdaBody) return;
    // §28.7's OTHER drop-on-overwrite — #2960's state-bit arm, which owns the
    // displaced box of a local that has a scope-end box release — must not run
    // TOO: the two would release the same box twice. A CAPTURED local has no
    // such arm (the capture suppressed the scope-end release), so the check
    // declines here in every admitted shape; it is the guard that keeps the
    // two disciplines from ever counting one store twice.
    if (objectSlotHeldByRuntimeRelease(localSlot(target), nullptr)) return;
    llvm::Value* nullp = llvm::ConstantPointerNull::get(ptrTy());
    llvm::Value* oldVal = builder_.CreateLoad(elemTy, addr, "capbox.old");
    // The displaced value is live and is not the value being stored (a
    // self-assignment `o := o` displaces nothing — §28.7's liveness test,
    // the same one the class drop-on-overwrite applies).
    llvm::Value* doRelease = builder_.CreateICmpNE(oldVal, nullp,
                                                    "capbox.live");
    if (newVal->getType() == oldVal->getType())
        doRelease = builder_.CreateAnd(
            doRelease,
            builder_.CreateICmpNE(oldVal, newVal, "capbox.diff"),
            "capbox.do");
    auto* relBB = llvm::BasicBlock::Create(llvm_, "capbox.release",
                                           currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "capbox.cont", currentFn_);
    builder_.CreateCondBr(doRelease, relBB, contBB);
    builder_.SetInsertPoint(relBB);
    // The release comes BEFORE the store, so the slot never holds a pointer
    // whose box has already been freed (the order #2960's drop-on-overwrite
    // uses). `emitObjectSlotBoxOp` tells a box from a class instance, a
    // string, a function value and null at RUN TIME and releases ONLY a box;
    // the pin says whether it did.
    llvm::AllocaInst* pin = builder_.CreateAlloca(ptrTy(), nullptr,
                                                  "capbox.pin");
    builder_.CreateStore(nullp, pin);
    emitObjectSlotBoxOp(oldVal, /*retain=*/false, pin);
    // The §28.7 class drop-on-overwrite that runs AFTER this helper reads the
    // slot to dispose the displaced value; a RELEASED box must not be read
    // there (its vtable is gone). So the slot is emptied when the box was
    // released: the class arm then sees "nothing to dispose", which is what
    // a box displacing a box means for the class protocol (a box is
    // runtime-managed — §28.1: "the discharge points disposing nothing for
    // it" — §28.9). The assignment's own store puts the new value back.
    llvm::Value* pinned = builder_.CreateLoad(ptrTy(), pin, "capbox.pinned");
    llvm::Value* wasBox = builder_.CreateICmpNE(pinned, nullp,
                                                 "capbox.wasbox");
    auto* nullBB = llvm::BasicBlock::Create(llvm_, "capbox.emptied",
                                             currentFn_);
    builder_.CreateCondBr(wasBox, nullBB, contBB);
    builder_.SetInsertPoint(nullBB);
    builder_.CreateStore(nullp, addr);
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
}


// #429 (box RETURN category) / §8.6 / §28.9: see the declaration in
// LlvmBackend_impl.hpp. Recognize a CallExpr whose resolved callee is a
// USER-DEFINED, LOCALLY-COMPILED MethodSymbol (backed by an ast::MethodDecl,
// not imported, not an operator) that appears in boxReturnMethods_ — i.e. a
// method whose declared return type is Object/interface AND whose body provably
// always returns a boxable value source (every return stmt carries a value of
// boxable type, so boxForTarget at the callee's return site always creates a
// fresh rc=1 box). Such a call hands back EXACTLY +1: the fresh box the callee
// created. The caller is the +1 owner. Cross-module imported methods are
// excluded (their callee does NOT run THIS module's boxForTarget). Parallel to
// isUserMethodClosureReturnCall for closures.
bool Emitter::isUserMethodBoxReturnCall(const ast::Expr* init) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(init);
    if (!call || !call->callee) return false;
    auto* sym = ctx_.exprSymbol(*call->callee);
    auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
    if (!ms) return false;
    if (ms->isOperator) return false;
    if (ctx_.isImported(ms)) return false;
    return boxReturnMethods_.count(ms) != 0;
}


// fix #2760 (§8.6 / §28.9 / §23.3, v0.306): see the declaration in
// LlvmBackend_impl.hpp. The PROPERTY face of the one box-lifetime rule — a
// §8.6 box is discharged by the holder of the binding it flows into, at that
// binding's release point.
//
// WHY THIS IS NOT A SPEC QUESTION (#2760 asked for a ruling; §28.9 gives one).
// §28.9's *Accessor faces are uniform across type kinds* paragraph, at v0.306:
// "A getter body whose result is a fresh runtime-managed production (an
// interpolation, a concatenation, a library call) remains admissible —
// runtime-managed values are exempt from the ceremony — and the implementation
// reclaims the production; how is not specified." That settles both halves the
// issue was blocked on: reading 2 there ("A4 forbids the shape entirely") is
// REFUTED — the shape "remains admissible" — and the leak is a defect, because
// the implementation is required to reclaim. The same sentence also states the
// two §23.3 body spellings are "semantically indistinguishable at every read
// site", which is why ONE predicate serves the `get => e` and `get => do … end`
// forms that #2760's own comment thread measured as byte-identical leaks.
//
// The `how` the spec leaves open is the recorded design decision (CLAUDE.md
// rule 4): the reader's binding discharges it, i.e. the SAME mechanism
// `boxReturnMethods_` already gives the method spelling, rather than a
// statement-end release at the read site. That keeps §28.9's "no manual
// disposal" true (the release is compiler-inserted, never user-visible) and
// keeps the accessor face a LEND (the getter transfers no obligation — the
// caller-side release is the implementation reclaiming its own production, not
// an obligation the reader can observe or must discharge).
//
// NON-VIRTUAL IS LOAD-BEARING, not defensive tidiness. The classification is
// read off the statically-resolved PropertySymbol's OWN getter body; a virtual
// property's override can return a class reference through the same `Object`
// face, and handing a class instance to `bz_box_release` corrupts the
// disposed-flag word at offset 8 — a UAF, which is categorically worse than
// the leak being fixed. An abstract/interface property has no body at all and
// is excluded by the same gate.
bool Emitter::isUserPropertyBoxRead(const ast::Expr* init) {
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(init);
    if (!ma) return false;
    auto* ps = dynamic_cast<sema::PropertySymbol*>(ctx_.exprSymbol(*ma));
    if (!ps || ps->isIndexer) return false;
    if (ctx_.isImported(ps)) return false;   // its getter ran another module's
                                             // boxForTarget, not this one's
    auto it = boxReturnPropertyMemo_.find(ps);
    if (it != boxReturnPropertyMemo_.end()) return it->second;
    bool answer = computeIsBoxReturnProperty(ps);
    boxReturnPropertyMemo_.emplace(ps, answer);
    return answer;
}

// The uncached core of isUserPropertyBoxRead. Mirrors collectBoxReturnMethods'
// per-method classification, applied to a property's GET accessor.
bool Emitter::computeIsBoxReturnProperty(const sema::PropertySymbol* ps) {
    // SEAM-ACCESSOR: gated by `isUserPropertyBoxRead`'s
    // `if (ctx_.isImported(ps)) return false;` — this core is never reached
    // for an imported symbol, whose getter ran its OWN module's
    // `boxForTarget` and therefore cannot be a +1 producer for this one.
    // Same gate `collectBoxReturnMethods` applies to `sym->decl`. #3152
    auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
    if (!pd || !pd->type) return false;
    // A virtual/abstract/overriding property is dispatched dynamically; the
    // body read here is not necessarily the body that runs. Fail closed.
    for (auto& mod : pd->modifiers)
        if (mod == "virtual" || mod == "abstract" || mod == "override")
            return false;
    const sema::TypeRef* rt = ctx_.resolvedType(*pd->type);
    if (!rt || !isObjectOrInterfaceTarget(rt)) return false;

    auto boxableExpr = [&](const ast::Expr* e) {
        if (!e) return false;
        const sema::TypeRef* srcTy = ctx_.exprType(*e);
        return srcTy && (isBoxableValueType(srcTy) || isNullableValueTy(srcTy));
    };
    // Every `return <v>` in a block getter must carry a boxable value, and at
    // least one must exist — the collectBoxReturnMethods rule verbatim (a
    // fall-off-the-end getter produces nothing this can classify).
    bool allBox = true, hasReturn = false;
    std::function<void(const ast::Stmt*)> scanStmt;
    auto scanStmts = [&](const std::vector<std::unique_ptr<ast::Stmt>>& v) {
        for (auto& s : v) scanStmt(s.get());
    };
    scanStmt = [&](const ast::Stmt* s) {
        if (!s || !allBox) return;
        if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s)) {
            if (rs->value) {
                hasReturn = true;
                if (!boxableExpr(rs->value.get())) allBox = false;
            }
            return;
        }
        if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
            scanStmts(is->ifBranch.body);
            for (auto& br : is->elifBranches) scanStmts(br.body);
            scanStmts(is->elseBody);
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
            scanStmts(ws->body);
        } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
            scanStmts(fs->body);
        } else if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
            scanStmts(d->body);
        } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
            scanStmts(ts->body);
            for (auto& c : ts->catches) if (c.body) scanStmt(c.body.get());
            scanStmts(ts->finallyBody);
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
            for (auto& arm : cs->arms) scanStmts(arm.stmts);
        }
    };

    // §23.3 form 1: `property O: Object => <expr>;` (the #2761 spelling —
    // inlined at the read site, so the mint lands in the CALLER's frame).
    if (pd->bodyKind == ast::PropertyBodyKind::Expression)
        return boxableExpr(pd->exprBody.get());
    // §23.3 form 2: an accessor block with a `get` arm. Both accessor body
    // spellings count, per §28.9's "semantically indistinguishable" sentence.
    if (pd->bodyKind == ast::PropertyBodyKind::Block) {
        for (auto& acc : pd->accessors) {
            if (acc.isSet) continue;
            if (acc.bodyKind == ast::PropertyAccessorBodyKind::Expression)
                return boxableExpr(acc.exprBody.get());
            if (acc.bodyKind == ast::PropertyAccessorBodyKind::Block) {
                scanStmts(acc.stmts);
                return allBox && hasReturn;
            }
            return false;   // Abstract getter — no body to classify.
        }
    }
    // PropertyBodyKind::Auto: the backing field HOLDS whatever was stored into
    // it; a read is not a fresh mint, so it is not a +1 producer. (The store
    // side is boxStorageFields_' job, and the field's own release is
    // emitDisposerCore's.)
    return false;
}

// #429 (box RETURN + FIELD-STORE) / §8.6 / §28.9: see the declaration in
// LlvmBackend_impl.hpp. A target expression is a box-storage-eligible
// Object/interface-typed class instance field / auto-property lvalue iff:
//   - its resolved type is Object or an interface (isObjectOrInterfaceTarget),
//   - the valueExpr's static type is a boxable VALUE type or nullable value
//     (isBoxableValueType / isNullableValueTy) — i.e. boxForTarget will/has
//     created a fresh box for it; a class-reference source type is excluded,
//   - it is NOT a plain local / parameter slot (localSlot returns non-null),
//   - it is NOT a ref/out alias (refParamAddr returns non-null),
//   - it is NOT a program-lifetime static field (staticFieldGlobal non-null),
//   - its symbol is a FieldSymbol or auto-property of a CLASS (not a record).
// Parallel to isClosureFieldLvalue for closures.
bool Emitter::isBoxFieldLvalue(const ast::Expr& target,
                               const ast::Expr* valueExpr) {
    // The target type must be Object or an interface.
    const sema::TypeRef* rt = ctx_.exprType(target);
    if (!rt || !isObjectOrInterfaceTarget(rt)) return false;
    // The source expression must be a boxable value type (not a class ref).
    // A class reference assigned to an Object field has a reference source type
    // → isBoxableValueType / isNullableValueTy returns false → excluded here,
    // preventing bz_box_retain/release on a class instance.
    if (!valueExpr) return false;
    const sema::TypeRef* srcTy = ctx_.exprType(*valueExpr);
    if (!srcTy) return false;
    if (!isBoxableValueType(srcTy) && !isNullableValueTy(srcTy)) {
        // Also accept a call to a box-return method: its callee always produces
        // a fresh box (see isUserMethodBoxReturnCall). The source type is
        // Object/interface (the callee's return type), not itself boxable, but
        // the value IS a box pointer from the callee's boxForTarget.
        if (!isUserMethodBoxReturnCall(valueExpr)) {
            // fix #10035 (§8.6 / §28.9, v0.361): a `null` LITERAL source is a
            // "box or null" store — it puts NO value in the slot, so it cannot
            // put a class instance there, and the class-reference hazard this
            // gate exists to prevent (a `bz_box_retain`/`bz_box_release` on a
            // class instance) cannot arise from it. Admitting it here is what
            // lets the STORE SITE's own discipline run: without it a
            // `h.o := null` store fell through to the plain store and the box
            // the field held was never released (MEASURED: 4800 B / 200
            // allocations).
            //
            // This gate says only that the SOURCE may take a box-store; the
            // FIELD's own kind (box-only / dynamic / neither) and the
            // discipline that follows from it are decided by
            // `collectBoxStorageFields` and by `lowerBoxFieldStore`, NOT here.
            if (!expr_queries::isNullLiteral(valueExpr)) return false;
        }
    }
    // Exclude locals, ref params, and static fields.
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    // Must be a class instance field or auto-property (not record, not static).
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    if (auto* fs = dynamic_cast<sema::FieldSymbol*>(sym))
        return fs->parent && fs->parent->kind == ast::TypeDeclKind::Class;
    // fix #2504: an imported auto-property (decl-null, so the AST-only
    // hasAstAutoPropertyDecl misses it) is still class field storage.
    if (sema::isAutoPropertyStorageSymbol(sym, ctx_)) {
        auto* ms = dynamic_cast<sema::MemberSymbol*>(sym);
        return ms && ms->parent && ms->parent->kind == ast::TypeDeclKind::Class;
    }
    return false;
}


// #429 (box FIELD-STORE) / §8.6 / §28.9: see the declaration in
// LlvmBackend_impl.hpp. Store `newVal` (a box pointer after boxForTarget or
// a box from a box-return method call) into the class Object/interface field
// at `fieldAddr` with retain-new / release-old, giving the field an INDEPENDENT
// +1. Order: load-old → retain-or-transfer-new → store-new → release-old.
// Retaining the new value BEFORE releasing the old makes a self-assignment
// safe (rc dips +1 then back, never transiently 0). A +1 producer (a freshly-
// boxed value, i.e. the source had a boxable value type, or a call to a box-
// return method) is TRANSFERRED (no retain — its single reference becomes the
// field's); anything else is RETAINED via bz_box_retain. bz_box_retain/release
// are null-safe (no-op on null). Also records the field in boxStorageFields_ so
// emitDisposerCore knows to release it. Returns true when handled.
// Parallel to lowerClosureFieldStore for closures.
bool Emitter::lowerBoxFieldStore(const ast::Expr& target,
                                 llvm::Value* fieldAddr,
                                 llvm::Value* newVal,
                                 const ast::Expr* valueExpr) {
    if (!isBoxFieldLvalue(target, valueExpr)) return false;
    if (!fieldAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    // fix #10035 (§8.6 / §28.9, v0.361): a `null` LITERAL source is admitted by
    // `isBoxFieldLvalue` (the null source is not a class reference, so the
    // hazard that gate exists to prevent cannot arise from it), but the
    // DISCIPLINE below is the box-only one — it retains the new value and
    // releases the displaced one WITHOUT a run-time box test. That is sound
    // only for a field whose displaced value is provably a box or null, i.e.
    // a BOX-storage member (the `collectBoxStorageFields` verdict). A DYNAMIC
    // box-storage field keeps its own run-time discipline
    // (`lowerDynBoxFieldStore`, which already releases the displaced box for a
    // null source), and a field that is neither keeps the plain store.
    if (expr_queries::isNullLiteral(valueExpr) && !(sym && isBoxStorageMember(sym)))
        return false;
    // fix #8344 (§8.6 / §28.9, v0.355): THE DISPLACED VALUE'S KIND MUST BE
    // ESTABLISHED AT THIS STORE SITE.
    //
    // `oldVal` is whatever the slot held BEFORE this store. Its kind is NOT a
    // property of the NEW value (the source) — it is a property of the slot's
    // PREVIOUS occupant, which the field's INITIALIZER or an EARLIER store put
    // there. §8.6: a `string`, a class instance, a heap array and a function
    // type are REFERENCE types whose values are already heap allocated and
    // "reach `Object` directly through the inheritance chain" — they are NOT
    // boxes. §28.9: `string` and boxed value types are RUNTIME-MANAGED, and
    // neither is released by `bz_box_release`. So a displaced STRING or a
    // displaced CLASS INSTANCE must never be handed to `bz_box_release`:
    // releasing a string as a box is a write through a non-box pointer (the
    // measured SEGV, `src/runtime/bezel_runtime_refcounting.cpp:757` in
    // `bz_box_release`), and releasing a class instance as a box decrements
    // the word at offset 8 — the class instance's FIRST FIELD, not a refcount.
    //
    // The kind is resolved STATICALLY, here at the producer/store site: the
    // runtime deliberately does NOT inspect the vtable to tell a box from a
    // class instance (the SAFETY note in
    // `src/runtime/bezel_runtime_refcounting.cpp` says the distinction "is
    // resolved at the codegen producer/store site").
    //
    // THE VERDICT COMES FROM THE collectBoxStorageFields PRE-PASS, whose
    // verdict is a JOIN over EVERY write to the field — the field's own
    // initializer plus every store made in every body the pre-pass reaches.
    // A field is in `boxStorageFields_` iff EVERY one of those writes puts a
    // BOX (or null) in the slot. A join over all writes IMPLIES the
    // per-store fact this site needs: the slot can only ever hold a box or
    // null, so the displaced value is a box (or null — `bz_box_release` is
    // null-safe). A field the pre-pass EXCLUDED — one that receives a
    // class-reference store, a string store, or a store of unknown
    // provenance SOMEWHERE in the program — may hold such a value HERE, so
    // the release is NOT emitted: the displaced value leaks, which is the
    // conservative direction the LOCAL machinery already takes for the same
    // question (see `boxLocalAssignmentSourceKind`'s "-1 = unknown
    // provenance" arm: "a leak is safer than handing a class instance to
    // `bz_box_release`").
    //
    // MEASURED on the base (r30-c1): `public O: Object := "";` followed by
    // `h.O := 3;` SEGVs in `bz_box_release` (the displaced string released as
    // a box); `h.O := "runtime"; h.O := 3;` SEGVs the same way; a field
    // holding a user class instance that is then overwritten by a box prints
    // `6` where `7` is expected (the class instance's first field decremented
    // as if it were a refcount).
    // fix #8215 (§28.9, v0.357): a DYNAMIC box-storage field (it also takes
    // non-box stores, so the pre-pass could not call it box-only) is the one
    // case where the displaced value's kind is decided at RUN TIME: the
    // release-old below is the guarded emitObjectSlotBoxOp.
    const bool dynField = sym && isDynBoxStorageMember(sym);
    const bool displacedIsBox = sym && isBoxStorageMember(sym);
    llvm::Value* oldVal = (displacedIsBox || dynField)
        ? builder_.CreateLoad(ptrTy(), fieldAddr, "boxf.old")
        : nullptr;
    // A +1 producer is TRANSFERRED (no retain) — its single reference flows
    // into the field. A borrow is RETAINED so the field's count is independent.
    // Producer: a freshly-boxed value source (boxable value type → boxForTarget
    // just created the box) OR a call to a box-return method (callee's box).
    const sema::TypeRef* srcTy = valueExpr ? ctx_.exprType(*valueExpr) : nullptr;
    bool isProducer =
        (srcTy && (isBoxableValueType(srcTy) || isNullableValueTy(srcTy))) ||
        isUserMethodBoxReturnCall(valueExpr);
    if (!isProducer)
        refs_->emitBoxRetain(newVal);
    builder_.CreateStore(newVal, fieldAddr);
    // fix #8344: release the DISPLACED value only when the slot provably held
    // a box (see the comment above). Before the fix this release was
    // UNGATED: the displaced value's kind was never checked, so a displaced
    // string or class instance was released as a box.
    if (displacedIsBox)
        refs_->emitBoxRelease(oldVal);
    else if (dynField)
        emitObjectSlotBoxOp(oldVal, /*retain=*/false);
    // Record this field as a box storage field so the disposer releases it.
    // Safety: isBoxFieldLvalue already verified the source is boxable; a class-
    // reference source cannot reach here. If the field was previously added via
    // another store (same field, same class, same box-only pattern), it stays
    // in the set — the pre-pass collectBoxStorageFields ensures no class-ref
    // stores reach this path.
    //
    // fix #7968 (§26.7 / §28.9, v0.355): the PRE-PASS IS THE AUTHORITY — its
    // own header says so ("a field is only a box storage field if the pre-pass
    // confirmed all stores are box-valued"). This re-insert used to be
    // unconditional, so a field the pre-pass EXCLUDED (some store of it carries
    // a class-reference source) was put back into the set by the first boxable
    // store into it, and the disposer then called `bz_box_release` on a class
    // instance — "bezel: fatal: refcount over-release (box)". The pre-pass now
    // also sees the stores made from an EXTENSION body (an extension method has
    // a null `parent`, so the old `msym->parent != ts` gate skipped every one
    // of them), which is how an extension's store reached the field at all.
    // Gating the re-insert on the pre-pass's verdict makes the code match its
    // stated contract; the set is unchanged for every field the pre-pass
    // admitted (the re-insert was a no-op there).
    if (sym && isBoxStorageMember(sym))
        boxStorageFields_.insert(static_cast<const void*>(sym));
    return true;
}


// fix #8215 (§28.9 / §8.6, v0.357): a `:=` store of a NON-box source into a
// DYNAMIC box-storage field (see dynBoxStorageFields_): a class instance, an
// `Object`/interface-typed value of unknown provenance (the `Put(x: Object)`
// parameter of the issue), `null`. The field may hold a box put there by
// another store, and the box-ONLY classifier could not release it. So this
// store keeps the field's ownership uniform: every box the field holds is a +1
// the field owns.
//
//   load-old -> retain-new (iff the run-time value is a box) -> store-new ->
//   release-old (iff the run-time value is a box)
//
// The retain precedes the release so a self-assignment is transiently safe.
// A class instance, string, function value or tagged built-in fails the box
// test and is left alone, which is exactly what it was before this fix (no
// retain, no release); only a genuine box is touched, and only to give the
// field the independent +1 the box-source store gives it. The source of a
// string kind (`x as Object` of a `string`) is the #8214 arm's, not this one's.
bool Emitter::lowerDynBoxFieldStore(const ast::Expr& target,
                                    llvm::Value* fieldAddr,
                                    llvm::Value* newVal,
                                    const ast::Expr* valueExpr) {
    if (dynBoxStorageFields_.empty()) return false;
    if (!fieldAddr || !newVal || !valueExpr) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    const sema::TypeRef* rt = ctx_.exprType(target);
    if (!rt || !isObjectOrInterfaceTarget(rt)) return false;
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym || !isDynBoxStorageMember(sym)) return false;
    // A box source is lowerBoxFieldStore's, a string source is
    // lowerObjectStringFieldStore's.
    const sema::TypeRef* srcTy = ctx_.exprType(*valueExpr);
    if (srcTy && (isBoxableValueType(srcTy) || isNullableValueTy(srcTy)))
        return false;
    if (isUserMethodBoxReturnCall(valueExpr)) return false;
    if (isObjectStringFieldLvalue(target, valueExpr)) return false;
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), fieldAddr, "dynbox.old");
    emitObjectSlotBoxOp(newVal, /*retain=*/true);
    // fix #9061: the field may also hold a function value (see
    // dynFnvalStorageFields_): the same retain / release, on a run-time test.
    const bool alsoFnval = isDynFnvalStorageMember(sym);
    if (alsoFnval && !isDynFnvalMintCall(valueExpr))  // fix-forward #9061: transfers
        emitObjectSlotFnvalOp(newVal, /*retain=*/true);
    builder_.CreateStore(newVal, fieldAddr);
    emitObjectSlotBoxOp(oldVal, /*retain=*/false);
    if (alsoFnval) emitObjectSlotFnvalOp(oldVal, /*retain=*/false);
    return true;
}


// fix #9061 (§28.9 / §8.1 / §27.5, v0.359): a `:=` store into a DYNAMIC
// function-value storage field (see dynFnvalStorageFields_) that is not also a
// dynamic box field (lowerDynBoxFieldStore carries both disciplines for one
// that is):
//
//   load-old -> retain-new (iff a function value, and not a +1 producer) ->
//   store-new -> release-old (iff a function value)
//
// The retain precedes the release so a self-assignment is transiently safe. A
// +1 producer (a lambda, a method reference, a user closure-returning call) is
// TRANSFERRED, as lowerClosureFieldStore does for a function-typed field. A
// class instance, a string, a box or a built-in fails the run-time test and
// is left alone.
bool Emitter::lowerDynFnvalFieldStore(const ast::Expr& target,
                                      llvm::Value* fieldAddr,
                                      llvm::Value* newVal,
                                      const ast::Expr* valueExpr) {
    if (dynFnvalStorageFields_.empty()) return false;
    if (!fieldAddr || !newVal || !valueExpr) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    const sema::TypeRef* rt = ctx_.exprType(target);
    if (!rt || !isObjectOrInterfaceTarget(rt)) return false;
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym || !isDynFnvalStorageMember(sym)) return false;
    if (isDynBoxStorageMember(sym)) return false;  // lowerDynBoxFieldStore's
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), fieldAddr, "dynfn.old");
    // fix-forward #9061: a minting call's reference transfers into the field.
    if (!isDynFnvalMintCall(valueExpr))
        emitObjectSlotFnvalOp(newVal, /*retain=*/true);
    builder_.CreateStore(newVal, fieldAddr);
    emitObjectSlotFnvalOp(oldVal, /*retain=*/false);
    return true;
}


// fix #8438 (§28.9 / §8.6 / §2.4, v0.357): can a module that IMPORTS this one
// store into the field directly? Only a library build has importers
// (§33.6), and only a field (an auto-property is written through its exported
// setter, which runs this module's own store) that is not `private`.
bool Emitter::isExternallyWritableBoxField(const sema::Symbol* m) const {
    if (isMainModule_) return false;
    auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
    return fs && fs->visibility != ast::Visibility::Private;
}

std::string Emitter::boxFieldStoreThunkName(const sema::TypeSymbol* ts,
                                            const sema::Symbol* field) {
    return "bz$" + type_identity::mangledTypeName(ts) + "$" + std::string(field->name) +
           "$boxfieldset";
}

// fix #8438 (§28.9 / §8.6 / §2.4, v0.357): the exporter half -- see the
// declaration. One `void (ptr slot, ptr value)` per dynamic box-storage field
// an importer can write; the body is lowerDynBoxFieldStore's sequence.
void Emitter::emitExportedBoxFieldStoreThunks() {
    if (isMainModule_ || dynBoxStorageFields_.empty()) return;
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || ts->kind != ast::TypeDeclKind::Class) continue;
        // A generic class is instantiated by its importer (§2.8.3 rule 4):
        // there is no one field symbol to export a thunk for.
        if (!ts->genericParams.empty()) continue;
        for (const sema::Symbol* m : ts->members) {
            if (!isExternallyWritableBoxField(m)) continue;
            if (!isDynBoxStorageMember(m)) continue;
            const std::string mangled = boxFieldStoreThunkName(ts, m);
            if (module_->getNamedValue(mangled)) continue;
            auto* fnTy = llvm::FunctionType::get(
                llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::GlobalValue::ExternalLinkage, mangled, *module_);
            auto* savedFn = currentFn_;
            auto* savedInsert = builder_.GetInsertBlock();
            currentFn_ = fn;
            builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", fn));
            auto argIt = fn->args().begin();
            llvm::Value* slot = &*argIt++;
            llvm::Value* value = &*argIt;
            llvm::Value* oldVal =
                builder_.CreateLoad(ptrTy(), slot, "boxfs.old");
            emitObjectSlotBoxOp(value, /*retain=*/true);
            builder_.CreateStore(value, slot);
            emitObjectSlotBoxOp(oldVal, /*retain=*/false);
            builder_.CreateRetVoid();
            currentFn_ = savedFn;
            if (savedInsert) builder_.SetInsertPoint(savedInsert);
        }
    }
}

// fix #8438 (§28.9 / §8.6 / §2.4, v0.357): the importer half -- a `:=` store
// into an Object/interface-typed instance field of an IMPORTED class.
//
// The sources taken are the ones the library's own two store sites take for a
// dynamic field: a box producer (lowerBoxFieldStore: the +1 the store minted
// is released after the thunk has taken the field's own), `null`, a class
// instance, and an Object/interface-typed value of unknown provenance
// (lowerDynBoxFieldStore -- the issue's `b.o := a.o`). Anything else (a
// string source, a `new`, a lambda, a `move`, an `owned` field) keeps the
// store it had.
//
// The thunk is referenced WEAKLY and tested at run time: absent, the field has
// no box discipline in its library and the plain store is what both modules
// agree on.
bool Emitter::lowerImportedBoxFieldStore(const ast::Expr& target,
                                         llvm::Value* fieldAddr,
                                         llvm::Value* newVal,
                                         const ast::Expr* valueExpr) {
    if (!fieldAddr || !newVal || !valueExpr || !currentFn_) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    const sema::TypeRef* rt = ctx_.exprType(target);
    if (!rt || !isObjectOrInterfaceTarget(rt)) return false;
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    auto* fs = dynamic_cast<sema::FieldSymbol*>(ctx_.exprSymbol(target));
    if (!fs || !ctx_.isImported(fs)) return false;
    const sema::TypeSymbol* ts = fs->parent;
    if (!ts || ts->kind != ast::TypeDeclKind::Class) return false;
    if (!ts->genericParams.empty()) return false;
    for (auto mod : fs->modifiers)
        if (mod == "owned" || mod == "static") return false;
    const sema::TypeRef* srcTy = ctx_.exprType(*valueExpr);
    const bool producer =
        (srcTy && (isBoxableValueType(srcTy) || isNullableValueTy(srcTy))) ||
        isUserMethodBoxReturnCall(valueExpr);
    if (!producer) {
        if (dynamic_cast<const ast::NewExpr*>(valueExpr) ||
            dynamic_cast<const ast::LambdaExpr*>(valueExpr) ||
            dynamic_cast<const ast::MarkedTransferExpr*>(valueExpr))
            return false;
        const bool isNull =
            dynamic_cast<const ast::NullLiteralExpr*>(valueExpr) != nullptr;
        using K = sema::TypeRef::Kind;
        const bool classSrc =
            srcTy && srcTy->kind == K::Named && srcTy->declaration &&
            srcTy->declaration->kind == ast::TypeDeclKind::Class;
        if (!isNull && !classSrc &&
            (!srcTy || !isObjectOrInterfaceTarget(srcTy)))
            return false;
        if (isObjectStringFieldLvalue(target, valueExpr)) return false;
        // A bare LOCAL as the source: the field may take a reference of its
        // own only when the local keeps and releases its own -- a
        // box-release-managed local (collectBoxReleaseEligible) or one that
        // holds a #8444 box-borrow pin. Any other local reached this store
        // because the store itself made it ESCAPE the box-release pre-pass:
        // the reference its box was minted with has no other owner, and the
        // plain store below is what hands it to the field. Retaining here
        // would strand that reference (MEASURED: 24 B per local).
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(valueExpr)) {
            auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
            if (loc) {
                bool holdsOwnRef = false;
                auto pinIt = loc->decl ? boxBorrowPins_.find(loc->decl)
                                       : boxBorrowPins_.end();
                if (pinIt != boxBorrowPins_.end() &&
                    pinIt->second.fn == currentFn_)
                    holdsOwnRef = true;
                llvm::AllocaInst* srcSlot = localSlot(*valueExpr);
                for (auto scopeIt = disposeStack_.rbegin();
                     srcSlot && !holdsOwnRef && scopeIt != disposeStack_.rend();
                     ++scopeIt)
                    for (const Disposal& d : *scopeIt)
                        if (d.slot == srcSlot && d.boxRelease) {
                            holdsOwnRef = true;
                            break;
                        }
                if (!holdsOwnRef) return false;
            }
        }
    }
    const std::string mangled = boxFieldStoreThunkName(ts, fs);
    auto* fnTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                         {ptrTy(), ptrTy()}, false);
    llvm::Function* thunk = module_->getFunction(mangled);
    if (!thunk)
        thunk = llvm::Function::Create(
            fnTy, llvm::GlobalValue::ExternalWeakLinkage, mangled, *module_);
    auto* countedBB = llvm::BasicBlock::Create(llvm_, "xboxfs.counted", currentFn_);
    auto* plainBB = llvm::BasicBlock::Create(llvm_, "xboxfs.plain", currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "xboxfs.cont", currentFn_);
    builder_.CreateCondBr(builder_.CreateIsNotNull(thunk, "xboxfs.have"),
                          countedBB, plainBB);
    builder_.SetInsertPoint(countedBB);
    builder_.CreateCall(fnTy, thunk, {fieldAddr, newVal});
    // The thunk took the field's own reference; the +1 a producer minted for
    // this store is this store's to drop.
    if (producer) refs_->emitBoxRelease(newVal);
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(plainBB);
    builder_.CreateStore(newVal, fieldAddr);
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
    return true;
}


// #824 / §28.5 / §28.9: is `target` an `owned` heap-collection CLASS instance
// field lvalue (OwningArray<T>/OwningStack<T>/OwningQueue<T>/OwningSet<T>/
// OwningLinkedList<T>/OwningBuffer<T>/OwningDictionary<T> etc.)? Classification
// mirrors isClosureFieldLvalue: exclude locals, ref params, static fields;
// require symbol to be a FieldSymbol of a Class. Only fields whose type passes
// ownedCollectionFieldType (i.e. `owned` modifier + a collection builtin name)
// are matched, so borrowed Array<T> fields and value-type slots are excluded.
bool Emitter::isOwnedCollectionFieldLvalue(const ast::Expr& target) {
    // Must be a pointer-typed location (collection pointer is a ptr).
    if (localSlot(target)) return false;       // a plain local / parameter
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;  // a ref/out alias
    }
    if (staticFieldGlobal(target)) return false;  // program-lifetime storage
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    if (!fs) return false;
    // Must be a class field (not a record field — records have no destructor
    // that would auto-dispose it, §9.7).
    if (!fs->parent || fs->parent->kind != ast::TypeDeclKind::Class) return false;
    // Must be an `owned` heap collection field per §28.5.
    return ownedCollectionFieldType(fs) != nullptr;
}


// #824 / §28.5 / §28.9 (#5459): dispose the prior value of an owned collection
// CLASS field before storing the new pointer. Mirrors emitOwnedFieldDisposals for
// the collection path: build the element disposer from elementPolicyFor, then call
// bz_array_free / bz_llist_free / bz_dict_free on the old pointer.
//
// Identity guard (#5459): a self-assignment `this._items := this._items` must NOT
// dispose the collection, because the value being stored IS the value already in
// the slot. Mirrors lowerOwnedClassFieldStore / lowerOwnedTaskFieldStore: compute
// doDispose = (oldVal != null) && (oldVal != newVal); skip disposal when false.
//
// Null guard: bz_array_free / bz_llist_free / bz_dict_free are null-safe (no-op
// on null), so the first assignment in a constructor (where the slot holds an
// uninitialized null pointer) is correctly handled without an explicit null-guard
// — matching the emitOwnedFieldDisposals comment at #2184.
//
// The DISPOSAL is guarded by (live && diff); the #4068 slot-nulling is NOT
// (it is emitted above the CondBr, unconditionally). Those are different
// obligations — see the long comment at the nulling site.
//
// Known limitation: OwningBuffer<T> IS covered (isCollectionTypeName includes it),
// but OwningSlotMap<T> is NOT covered (not in kArrayBackedCollections,
// kLinkedListNames, or kDictionaryNames in BuiltinRegistry.cpp). Such fields
// fall through to lowerOwnedClassFieldStore and are rejected there.
bool Emitter::lowerOwnedCollectionFieldStore(const ast::Expr& target,
                                             llvm::Value* fieldAddr,
                                             llvm::Value* newVal,
                                             const ast::Expr* valueExpr) {
    if (!isOwnedCollectionFieldLvalue(target)) return false;
    if (!fieldAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;

    // Load the old collection pointer before overwriting it.
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), fieldAddr, "ocf.old");

    // Null-guard AND identity-guard: self-assignment `this._items := this._items`
    // must NOT dispose the collection (the value being stored IS the value already
    // in the slot). bz_array_free / bz_llist_free / bz_dict_free are null-safe,
    // so the null-guard is technically redundant for the first-assignment-in-ctor
    // case, but the identity guard is required to skip disposal on self-assign.
    // Mirrors lowerOwnedClassFieldStore / lowerOwnedTaskFieldStore exactly.
    llvm::Value* nullp = llvm::ConstantPointerNull::get(ptrTy());
    llvm::Value* live = builder_.CreateICmpNE(oldVal, nullp, "ocf.live");
    llvm::Value* diff = builder_.CreateICmpNE(oldVal, newVal, "ocf.diff");
    llvm::Value* doDispose = builder_.CreateAnd(live, diff, "ocf.doDispose");

    // fix #4068 / §28.3 / §28.9 / stdlib §5 (v0.295): paired with the
    // path-sensitive walker change in `collectBorrowingArrayFreeEligible`
    // (this file ~24423 / ~28134). When the field-store's RHS is a bare
    // identifier `items` whose LocalDecl is in `borrowingArrayFreeEligible_`,
    // the OWNED field now ALSO owns the same array pointer as the local slot
    // — without nulling the slot, the scope-end `bz_array_free` (registered
    // by lowerLocalDecl on the original declaration) would double-free with
    // the field's destructor-side `bz_array_free` (measured SIGSEGV in ASan
    // after the walker change alone). `nullTransferredOwnedLocalSlot` walks
    // the same eligibility gate so an `eligible ⟹ nulled` invariant holds.
    // Gated on `borrowingArrayFreeEligibleFn_ == currentFn_` so a lambda
    // body lowered mid-function does not fire against the OUTER function's
    // analysis. The null goes HERE rather than at the call site because this
    // is the one place that actually performs the field-store; the
    // AssignmentStmt dispatch chain returns `handled=true` here and skips its
    // post-`CreateStore` block, so a sibling null in Stmts.cpp is
    // unreachable for owned-collection field stores.
    //
    // fix #4068 (2nd hunk) / §28.3 K3.7 / §28.9 (v0.315) — UNCONDITIONAL, and
    // this must stay unconditional. #5459's identity guard below splits the
    // store into `ocf.dispose` / `ocf.cont`; when the nulling lived INSIDE
    // `ocf.dispose` it became conditional on `doDispose`, i.e. on
    // `(oldVal != null) && (oldVal != newVal)`. That is the WRONG predicate.
    // The nulling is a consequence of the TRANSFER, not of the DISPOSAL: the
    // store `fieldAddr <- newVal` runs on BOTH arms of the guard, so the
    // source local's obligation transfers on both arms and must be released on
    // both arms. Trapping it behind the guard left the first store into an
    // owned-collection field with no prior assignment and no field initializer
    // (`oldVal == null` => `ocf.live` false => `doDispose` false) with an
    // un-nulled slot: the ctor's scope-end `bz_array_free(items)` then
    // double-freed against the destructor-side free — measured `free():
    // invalid pointer` / SIGABRT (exit 134) plain, backtrace
    // `bz_array_free <- bz$M.Holder$DisposeCore <- bz$M.Holder$Dispose <-
    // bz$M.C$Main`. Measured trigger is a clean 2x2: if/else branch shape AND
    // no field initializer crashes; adding `Data: Array<int> := new
    // Array<int>()` fixes it; and so does a pre-branch `this.Data := new
    // Array<int>()`, which makes `oldVal` non-null and flips `doDispose`
    // true — the last being the direct confirmation that the missing
    // execution is the GUARD, not the transfer.
    //
    // WHY HERE AND NOT IN `ocf.cont`: this block is the sole predecessor of
    // both `dispBB` and `contBB`, so it DOMINATES the store and every path
    // that reaches it; `ocf.cont` would also dominate the store but would
    // place the null AFTER the free of the displaced value, changing the
    // pre-#5459 relative order (null, then free) for no gain.
    //
    // WHY HOISTING IS SAFE FOR #5459's GUARD: `oldVal` (the `ocf.old` load)
    // and `newVal` (a caller-supplied pointer VALUE, already loaded into an
    // SSA register by the assignment statement) are both materialized ABOVE
    // this point, and the nulling writes the LOCAL's slot — different storage
    // from `fieldAddr` — so it can perturb neither operand nor `doDispose`.
    // The identity guard therefore still sees exactly the operands it saw
    // before the hoist, and `this._items := this._items` still skips disposal.
    // Nulling on the identity arm is also correct rather than merely harmless:
    // there `newVal == oldVal`, so the FIELD retains the sole ownership and
    // the local must not also free it.
    if (valueExpr && currentFn_ == borrowingArrayFreeEligibleFn_) {
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(valueExpr)) {
            sema::Symbol* asym = ctx_.exprSymbol(*id);
            auto* loc = asym ?
                dynamic_cast<sema::LocalSymbol*>(asym) :
                nullptr;
            if (loc && loc->decl &&
                borrowingArrayFreeEligible_.count(
                    static_cast<const void*>(loc->decl))) {
                nullTransferredOwnedLocalSlot(id);
            }
        }
    }

    auto* dispBB  = llvm::BasicBlock::Create(llvm_, "ocf.dispose", currentFn_);
    auto* contBB  = llvm::BasicBlock::Create(llvm_, "ocf.cont", currentFn_);
    builder_.CreateCondBr(doDispose, dispBB, contBB);
    builder_.SetInsertPoint(dispBB);

    // Identify the collection element type and whether this is an owning family.
    // Reuse the same logic as emitOwnedFieldDisposals (#2185-#2218).
    sema::Symbol* sym = ctx_.exprSymbol(target);
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    const sema::TypeRef* collTy = fs ? ownedCollectionFieldType(fs) : nullptr;
    // §38.3 #2615: the displaced value of an `ICollection<T>` field.
    if (isCollectionInterfaceName(collTy)) {
        llvm::AllocaInst* slot = allocCleanupSlot();
        builder_.CreateStore(oldVal, slot);
        emitDisposals({buildCollectionTempDisposal(slot, collTy)},
                      /*isUnwind=*/false);
        builder_.CreateBr(contBB);
        builder_.SetInsertPoint(contBB);
        builder_.CreateStore(newVal, fieldAddr);
        return true;
    }

    // §28.5/§28.11, #894: OwningDictionary<K,V> owns its V values (genericArgs[1]),
    // NOT its K keys (genericArgs[0]).  Free the OLD dict via bz_dict_free so that
    // class V elements of the displaced dict are disposed on field reassignment.
    bool isDict = collTy && isDictTypeName(collTy);
    const sema::TypeRef* collElem =
        isDict
            ? ((collTy && collTy->genericArgs.size() > 1)
                   ? collTy->genericArgs[1]
                   : nullptr)
            : ((collTy && !collTy->genericArgs.empty())
                   ? collTy->genericArgs[0]
                   : nullptr);
    // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
    // (astNode-less, head in `importedName`) must match the same arm.
    bool collIsOwning =
        collTy && (common::isOwningPrefixedName(collTy->headName()) ||
         // #2606 / stdlib §4.5: IOwningList<T> is the OWNING list interface,
         // but isOwningPrefixedName("IOwningList") is false — consult the
         // interface recognizer (matches owned OwningArray<T>).
         isOwningListInterfaceName(collTy));

    ElementPolicy pol = elementPolicyFor(collElem, collIsOwning);
    llvm::Function* elemDisp = pol.disposerThunk;
    // §28.11: borrowing Array/Stack/Queue<string> co-owns a +1 per element
    // (retainRelease path); use the string-release thunk. Mirrors #2200-#2208.
    // #2603 / issue #401: IList<T>/IReadOnlyList<T> are array-backed + borrowing
    // (same bz_array_t* + per-element string +1 as Array<T>), so a string-element
    // field of those interface types releases its elements through the SAME thunk.
    //
    // fix-forward #9100 / §3.6 / §3.6 rule 2 / §28.11 (v0.359): the
    // drop-on-overwrite release of the DISPLACED collection is the same slot
    // release `emitOwnedFieldDisposals` (LlvmBackend_Disposal.cpp) performs at
    // the holder's disposal, so it reads the element type exactly as that site
    // does: `isStringElementSlotPaired` on the DECLARED element (the
    // substituted type for a paired kind inside a monomorphized generic body,
    // the declaration-site one for the Stack / Queue), and WITHOUT the
    // `!nullable` gate #9064 / #9107 removed there — a `string?` element is
    // the same §28.11 *runtime-managed reference* row as a `string` one, its
    // insert takes the +1, so the displaced value must give it back.
    // MEASURED: overwriting an `owned items: Array<string?>` field (and the
    // generic `Box<T>`'s `owned items: Array<T>` at T = `string`) leaked one
    // reference per element of every displaced array.
    if (!elemDisp && !isDict &&
            pol.cat == ElementPolicy::Category::RuntimeManaged &&
            collTy && isStringElementSlotPaired(collTy, collElem) &&
            // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
            // (astNode-less, head in `importedName`) must match the same arm.
            collTy && [](std::string_view n){
                // fix #2692: LinkedList joins the list — the drop-on-overwrite
                // twin of the scope-end site in LlvmBackend_Disposal.cpp. Since
                // #2686 every LinkedList insert path takes the element's +1, so
                // the DISPLACED list must release it or the overwrite leaks one
                // reference per element. `isLL` below routes the free itself to
                // bz_llist_free; only the element obligation is shared.
                // OwningLinkedList cannot reach here (owning-family string is
                // the Value row, so the RuntimeManaged test above fails; sema
                // rejects the instantiation anyway — stdlib §4.2 / §14.4 #1327).
                // fix #6924 (stdlib §4.19, §28.11, v0.340): FrozenArray<string>
                // co-owns its elements too (its copying From takes or
                // inherits the +1), so the displaced value of an overwritten
                // `owned` FrozenArray<string> field releases them.
                //
                // fix #9263 / §3.6 / §28.7 / §28.9 / §28.11 (v0.359): the SET
                // joins the list. A `Set<T>` whose element is a NULLABLE string
                // is ARRAY-backed, not dict-backed: `genericBackingType`
                // declines a nullable element (its `isString` test requires a
                // non-nullable string, and every other eligibility arm is
                // `!ty->nullable`-gated), so `new Set<string?>()` is a
                // `bz_array_t*` and its free is the `bz_array_free` below with
                // the per-element disposer. Its insert — the array family's
                // `Add` (`arrIsStringElem`, LlvmBackend_Calls.cpp) — takes the
                // +1 for a `string?` element exactly as for a `string` one
                // (§3.6's *Nullable forms* reads the element category of `V?`
                // as `V`), and its `Remove` / `Clear` / free give it back
                // (§28.11's element-slot policy is a PAIR: the store takes a
                // reference of its own, the slot's release gives it back). So
                // the DISPLACED set must give the +1 back, or every overwrite
                // leaks one reference per element of the displaced set.
                // MEASURED (issue #9263): overwriting an `owned _s: Set<string?>`
                // field 200 times leaked 7290 B / 400 allocations — one string
                // (32-byte header + buffer) per overwrite.
                // The DICT-backed `Set<string>` is unaffected: the
                // `setDictBacked` arm below intercepts it (its elements are
                // KEYS, released by `bz_set_string_keys_release`), and the
                // `isStringElementSlotPaired` conjunct above reads the raw
                // element type, so a generic `Set<T>` field (whose element is
                // the placeholder `T`) is unchanged — that shape is issue
                // #6992, not this one.
                return n == "Array" || n == "Stack" || n == "Queue" ||
                       n == "IList" || n == "IReadOnlyList" ||
                       n == "LinkedList" || n == "FrozenArray" ||
                       n == "Set";
            }(collTy->headName()))
        elemDisp = stringElementReleaseThunk();
    // #9543 lane A (§28.9 uniform +1, stdlib §4.8 / §4.17, v0.361): the
    // displaced `Dictionary` / `SortedDictionary` field whose VALUE is a
    // function type gives each value's +1 back, as the holder's disposal
    // (`emitOwnedFieldDisposals`' dictionary arm) does.
    if (!elemDisp && isDict && !collIsOwning && collTy && collElem &&
            fnSlotSinkForDictionaryHead(slotCollectionHead(collTy)) ==
                FnSlotSink::DictionaryValue &&
            isFnSlotPaired(FnSlotSink::DictionaryValue,
                           resolveTypeParamRef(collElem)))
        elemDisp = fnSlotReleaseThunk(FnSlotSink::DictionaryValue);

    llvm::Value* disp = elemDisp
        ? llvm::cast<llvm::Value>(elemDisp)
        : llvm::ConstantPointerNull::get(ptrTy());

    // per §4.6/§4.7: LinkedList/OwningLinkedList free via bz_llist_free.
    // §28.5/§28.11, #894: OwningDictionary fields free via bz_dict_free.
    bool isLL = collTy && isLinkedListTypeName(collTy);
    // fix #6413 (§28.7 / §28.5 / §12.4, v0.338): a LIST INTERFACE HEAD is the
    // ONE `owned` collection field whose RUNTIME KIND the declared type does not
    // determine. Every other `collTy` reaching here is a CONCRETE built-in name,
    // and those are closed to inheritance — §12.4: "Compiler-known classes are
    // closed to inheritance unless their text opens them" — so `class MyL:
    // Array<int>` is rejected outright and a concrete-typed slot can only ever
    // hold the header-less bz_array_t / bz_llist_t / bz_dict_t struct that the
    // free below expects. The LIST HEADS are different, and §28.5 says so in so
    // many words: "Interface-typed owned fields are admitted because runtime
    // dispatch resolves disposal to the underlying class's Dispose(); an `owned
    // IConnection` field disposes whichever class implementation it currently
    // holds." `IList<T>` IS an interface type, so `class MyL: IList<int>` is
    // legal and sema accepts storing one into `owned _f: IList<int>` with no
    // diagnostic.
    //
    // On such a value word 0 is a VTABLE POINTER, so the free below reads
    // `arr->data` / `arr->count` / `arr->elem_disposer` OFF THE VTABLE and
    // WILD-FREES. MEASURED on this tree's base (plain rc=139
    // `Segmentation fault (core dumped)`; ASan `SEGV ... in
    // __asan::Allocator::Deallocate` <- free <- bz_array_free_dynamic
    // (the runtime's `bz_array_free_dynamic`) <- bz$M.Holder$Reset), 500
    // reassignments per row:
    //
    //   owned _f: IList<int>;  _f := new MyL();  _f := new MyL();   <- this site
    //   owned _f: IOwningList<Cell>;  _f := new MyL();  _f := new MyL();
    //   owned _f: IReadOnlyList<int>;  _f := new MyL();  _f := new MyL();
    //
    // §28.7 is the rule this branch restores: "The disposal is null-guarded and
    // dynamically dispatched, exactly the machinery scope-end disposal already
    // uses." This IS that drop-on-overwrite site, so its disposal has to be the
    // same dynamic dispatch the scope-end site uses — not a second, narrower
    // guess at the value's kind derived from the same static type that is
    // already known not to determine it. (That is why the fix is a RUNTIME
    // discrimination and not a narrowing: #6368's async-capture fix-forward
    // narrows to the concrete names, and the narrowing was MEASURED UNSAFE at
    // the scope-end field twin #6402 — it declined the free on array-backed
    // list-interface `owned` fields across 30 rows in five suites. The same
    // array-backed spellings reach THIS site, so the same narrowing would trade
    // a crash for a leak here.)
    //
    // THE DISCRIMINATOR is `bz_obj_is_string(val, vtableTablePtr())` — the same
    // helper and the same emitted vtable table #417 uses to separate an
    // `Object` slot's string from its class instance, and the same one #6402
    // uses at the scope-end twin of this branch. Its contract is a whitelist
    // NEGATION, so it is sound only where the slot admits a closed population,
    // which is exactly this one: a registered user class vtable answers "not a
    // string" and takes the class arm; any other word 0 — including a
    // concrete built-in collection, an iterator wrapper, or any unregistered
    // vtable — answers "string" and takes the array arm. §12.4 does not
    // enumerate the admitted population here; a concrete built-in's word 0 is
    // `arr->data` (a heap pointer, not a listed vtable; NULL for an empty
    // backing, which the null-terminator scan stops at), and a user class's
    // vtable IS registered (user and imported classes alike, with #1843's
    // finalizeVtableTable covering lazily-created specialized vtables). There
    // is no `Object`-typed escape hatch here — an interface head is not the root
    // type — so the #417 "receiver reachability is NOT determined by what the
    // object declares" caveat does not apply. A value whose word 0 is an
    // UNREGISTERED vtable still answers "string" and takes the array arm, but
    // such a value was wild-freed before this change too, so this makes no
    // previously-correct program incorrect.
    //
    // The user-class arm is `emitDisposeAndReclaim` — LITERALLY the arm
    // lowerOwnedClassFieldStore takes one screen below for a user class in an
    // `owned` class/interface field, i.e. what a user class in an `owned` slot
    // gets everywhere else. So the class is freed exactly once and its own
    // `owned` fields are discharged by its destructor (MyL's `owned _a:
    // Array<int>` is freed through MyL's OWN field arm, never reinterpreted as
    // an array). No slot nulling is needed here and none is done: this site
    // already null-guarded through `doDispose` (= oldVal != null), stores
    // `newVal` immediately at `contBB`, and — unlike #6402's loop — has exactly
    // one predecessor block for the store, so the displaced value is reachable
    // only along this path.
    if (isListInterfaceName(collTy)) {
        auto* isStrFn = runtime_.declare("bz_obj_is_string", i32(),
                                          {ptrTy(), ptrTy()});
        llvm::Value* isStr = builder_.CreateCall(
            isStrFn, {oldVal, vtableTablePtr()}, "ocf.collif.isstr");
        // bz_obj_is_string answers "not a string" (== 0) when word 0 is a
        // REGISTERED vtable, i.e. a user class instance — and, since #6776
        // (§8.2, v0.340), when it is the runtime's own array vtable, so the
        // class arm is additionally gated on NOT being a tagged built-in: the
        // array arm below applies the STATIC element policy the header's
        // `elem_disposer` does not carry for a borrowing `Array<string>`.
        auto* taggedFn = runtime_.declare("bz_obj_is_tagged_builtin", i32(), {ptrTy()});
        llvm::Value* notTagged = builder_.CreateICmpEQ(
            builder_.CreateCall(taggedFn, {oldVal}, "ocf.collif.tagged"),
            builder_.getInt32(0));
        llvm::Value* isVtable = builder_.CreateAnd(
            builder_.CreateICmpEQ(isStr, builder_.getInt32(0)), notTagged);
        llvm::Value* notNull = builder_.CreateICmpNE(
            oldVal, llvm::ConstantPointerNull::get(ptrTy()));
        llvm::Value* isUserClass =
            builder_.CreateAnd(isVtable, notNull, "ocf.collif.userclass");
        auto* objBB = llvm::BasicBlock::Create(
            llvm_, "ocf.collif.obj", currentFn_);
        auto* arrBB = llvm::BasicBlock::Create(
            llvm_, "ocf.collif.arr", currentFn_);
        builder_.CreateCondBr(isUserClass, objBB, arrBB);
        builder_.SetInsertPoint(objBB);
        emitDisposeAndReclaim(oldVal);
        builder_.CreateBr(contBB);
        builder_.SetInsertPoint(arrBB);
    }
    // fix-forward #6776 (§28.7 / stdlib §4.10 / §4.18, v0.340): the drop-on-
    // overwrite twin of emitOwnedFieldDisposals' #6270 arm. A `Set<T>` /
    // `SortedSet<T>` field whose element is generic-dict-eligible holds a
    // bz_dict_t* (genericBackingType; SortedSet's `T: IComparable<T>` admits no
    // class element, so it always does), yet `isDict` is the Dictionary family
    // only, so the displaced table went to bz_array_free: before #6776 a leak
    // of its order array and keys (the structs shared a prefix); since the
    // tagged bz_array_t layout (§8.2) a read of `data` off the table's
    // `capacity` word. MEASURED on 78d28fd2, ASan armed: `_s := new Set<int>()`
    // in a method SEGV'd in bz_array_free (plain: `free(): invalid pointer`,
    // rc 134); SortedSet<int> and Set<string> the same. Free it exactly as the
    // scope-end arm does: release a string element's +1 (held as a KEY), then
    // bz_dict_free with no value disposer (a Set's values are sentinels). The
    // owning family and an array-backed Set keep the free below.
    // fix #8309: outside a generic holder (`b.f := xs.ToSet()`) the target's
    // own type names the element, the field's declared type only its `T`.
    const sema::TypeRef* targetTy = ctx_.exprType(target);
    const sema::TypeRef* setTy =
        targetTy && !targetTy->genericArgs.empty() &&
                slotCollectionHead(targetTy) == slotCollectionHead(collTy)
            ? targetTy : collTy;
    bool setDictBacked = collTy && !isLL && !isDict &&
        (collTy->headName() == "Set" || collTy->headName() == "SortedSet") &&
        genericBackingType(setTy, 0, /*isSet=*/true, nullptr) != nullptr;
    if (setDictBacked) {
        if (isStringElementSlotPaired(setTy, setTy->genericArgs[0])) {
            auto* relFn = runtime_.declare("bz_set_string_keys_release",
                                           llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(relFn, {oldVal});
        }
        auto* dfn = runtime_.declare("bz_dict_free", llvm::Type::getVoidTy(llvm_),
                                     {ptrTy(), ptrTy()});
        builder_.CreateCall(dfn, {oldVal, llvm::ConstantPointerNull::get(ptrTy())});
        builder_.CreateBr(contBB);
    // #2608: drop-on-overwrite twin of the scope-end site in
    // LlvmBackend_Disposal.cpp. The DISPLACED backing of an `owned` field typed
    // by a borrowing list interface may itself be owning (stdlib §4.3 — the
    // read-only list interfaces are shared by both hierarchies), so consult the
    // construction-time header disposer rather than assuming borrowing.
    } else if (!isLL && !isDict && !elemDisp && isBorrowingListInterfaceName(collTy)) {
        auto* dynFn = runtime_.declare("bz_array_free_dynamic",
                                       llvm::Type::getVoidTy(llvm_), {ptrTy()});
        builder_.CreateCall(dynFn, {oldVal});
        builder_.CreateBr(contBB);
    } else {
        const char* freeName = isLL   ? "bz_llist_free"
                              : isDict ? "bz_dict_free"
                              :          "bz_array_free";
        auto* freeFn = runtime_.declare(freeName,
                                        llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()});
        builder_.CreateCall(freeFn, {oldVal, disp});
        builder_.CreateBr(contBB);
    }
    builder_.SetInsertPoint(contBB);
    // Store the new pointer — field now owns the new collection.
    builder_.CreateStore(newVal, fieldAddr);
    return true;
}


// §28.7 / #1328: is `target` an `owned` plain class/interface CLASS instance
// field lvalue that needs drop-on-overwrite? Classification mirrors
// isOwnedCollectionFieldLvalue: exclude locals, ref params, static fields, and
// any field that a sibling helper already handles (string, closure, box, and
// collection fields are excluded because isOwnedReferenceField returns false for
// collection-typed fields and the other categories never reach this helper).
// Only class- or interface-typed `owned` fields on CLASS instances remain.
bool Emitter::isOwnedClassFieldLvalue(const ast::Expr& target) {
    if (localSlot(target)) return false;       // a plain local / parameter
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;  // a ref/out alias
    }
    if (staticFieldGlobal(target)) return false;  // program-lifetime storage
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    if (!fs) return false;
    // Must be a CLASS instance field (not a record field — records have no
    // §28.4-step-2 auto-dispose, §9.7). Mirrors isOwnedCollectionFieldLvalue.
    if (!fs->parent || fs->parent->kind != ast::TypeDeclKind::Class) return false;
    // isOwnedReferenceField covers exactly class- and interface-typed `owned`
    // fields (with generic-type-param substitution) while excluding collection
    // types (which are handled by lowerOwnedCollectionFieldStore) and
    // Shared<T>/Weak<T> (handled by their own refcount release paths).
    //
    // #1644 / §29.7: builtin iterator-interface fields (owned IEnumerable<T> /
    // IOwningEnumerable<T>) also need drop-on-overwrite, but isOwnedReferenceField
    // rejects them (they have no user `declaration`) — the same root cause #1643
    // fixed for the SCOPE-END path. Accept them here so lowerOwnedClassFieldStore
    // disposes the displaced iterator FRAME on reassignment (via the iterator-
    // vtable slot-1 protocol, mirroring emitOwnedFieldDisposals' iterField branch).
    return isOwnedReferenceField(fs) || isOwnedIteratorInterfaceField(fs);
}


// fix #5274 (§28.3 K7.4 / K1.4, §28.8, v0.313): see the declaration. The
// lvalue-shape guards are the same as isOwnedClassFieldLvalue /
// isOwnedTaskField; the type-kind arms are exactly the kinds
// emitOwnedFieldDisposals disposes, so "the store transfers the obligation"
// holds for every owned field the disposer will later release.
bool Emitter::isOwnedFieldStoreTarget(const ast::Expr& target) {
    if (isOwnedClassFieldLvalue(target) || isOwnedCollectionFieldLvalue(target) ||
        isOwnedTaskField(target))
        return true;
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    auto* fs = dynamic_cast<sema::FieldSymbol*>(ctx_.exprSymbol(target));
    if (!fs || !fs->parent || fs->parent->kind != ast::TypeDeclKind::Class)
        return false;
    if (fieldIndex_.find(fs) == fieldIndex_.end()) return false;
    return isOwnedBuiltinExceptionField(fs) || isOwnedSubscriptionField(fs) ||
           isOwnedEventSourceField(fs) || isOwnedSharedEventSourceField(fs) ||
           isOwnedSharedWeakField(fs) || isOwnedFfiBufferField(fs) ||
           !ownedVtablelessBuiltinFieldName(fs).empty();
}


// §28.7 / §30.5 (#2173): is `target` an `owned` Task-family field lvalue that
// needs drop-on-overwrite? Like isOwnedClassFieldLvalue this excludes locals,
// ref params, and static fields — and like lowerOwnedClassFieldStore this is
// a CLASS instance field (records have no §28.4-step-2 auto-dispose). Mirrors
// isOwnedClassFieldLvalue's classifier; the taskFamilyTypeFromField helper
// extracts the resolved Task/Task<T>/OwningTask<T> type from the field's
// declared type (mirroring taskTypeOfLocal's local-form pattern).
bool Emitter::isOwnedTaskField(const ast::Expr& target) {
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    if (!fs) return false;
    if (!fs->parent || fs->parent->kind != ast::TypeDeclKind::Class) return false;
    // Must be an OWNING Task-family slot. isOwnedReferenceField excludes
    // Task-family (Task/Task<T>/OwningTask<T> are builtin types with no user
    // TypeDecl — caught by the `pt->declaration` check), so a separate
    // classifier is needed. taskFamilyTypeFromField below is that classifier:
    // #2260 moved the `owned` test INTO it, so this caller and
    // emitOwnedFieldDisposals now share one predicate (see its comment).
    return taskFamilyTypeFromField(fs) != nullptr;
}


// §28.7 / §30.5 (#2173): recover the resolved Task / Task<T> / OwningTask<T>
// TypeRef for a field that OWNS its task frame; null for any other field.
// Mirrors taskTypeOfLocal's local-form pattern (prefer the resolved declared
// type over any initializer, since fields rarely have field-initializer
// expressions here).
//
// #2260 — `owned` is part of THIS predicate, not the callers'. A NON-`owned`
// Task-family field is a BORROW (§28.5 back-reference; §22.12 rule 2(ii)) —
// spec-legal and pinned as accepted by tests/lit/sema/sema_builtin__task_t_
// resolves.bzl — and its holder must not dispose it: the mint call's owner
// (a `using var` local, another field) is the one disposer. The check used to
// live only in isOwnedTaskField (the STORE path), so emitOwnedFieldDisposals
// (LlvmBackend_Disposal.cpp, the DISPOSAL path) fired the full task drop on a
// borrow — a double `bz_task_fire_and_forget` on one bz_task_t*, i.e. a
// double free. Every sibling classifier (isOwnedReferenceField,
// isOwnedSharedWeakField, isOwnedSubscriptionField, isOwnedEventSourceField,
// ownedCollectionFieldType) gates on `owned` inside itself; this one now does
// too, so the two callers cannot drift apart again.
//
// §22.10 (v0.180) / #1594 (#2260 finding 2): the `owned` modifier of a CAPTURED
// primary-constructor parameter rides `posParam->modifier`, not `fs->modifiers`
// (and `fs->decl` is the enclosing TypeDecl, so the FieldDecl extraction below
// never matches it). Spec §22.10: such a parameter is "captured as a compiler-
// generated `owned` private field, disposed by the generated `Dispose()`
// exactly like a declared owned field (§28.4)". Without the posParam arm the
// capture slot of `class H(owned t: OwningTask<Cell>)` was never disposed —
// the task frame and its unconsumed result leaked. Mirrors the posParam arm
// every sibling classifier already carries (LlvmBackend_impl.hpp).
const sema::TypeRef* Emitter::taskFamilyTypeFromField(
        const sema::FieldSymbol* fs) {
    if (fs->posParam) {
        // capturedOwnedPrimaryParamType is null unless this really is a
        // CAPTURED `owned` class primary-ctor parameter (§22.10's capture-iff-
        // body-referenced rule, minus the initializer-consuming shape whose
        // explicit owned field is the sole owner).
        const sema::TypeRef* pt = capturedOwnedPrimaryParamType(fs);
        return isTaskTypeName(pt) ? pt : nullptr;
    }
    if (!hasOwnedModifier(fs)) return nullptr;
    const sema::TypeRef* rt = nullptr;
    // #662 foundation B: imported field — type from importedMemberType.
    if (!fs->decl) {
        rt = ctx_.importedMemberType(fs);
    } else {
        // SEAM-ACCESSOR: local-path cast in the `else` arm of the
        // `!fs->decl` gate just above; the imported case is handled by
        // the `if` arm. #3152
        auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
        if (!fd || !fd->type) return nullptr;
        rt = ctx_.resolvedType(*fd->type);
    }
    if (!rt) return nullptr;
    return isTaskTypeName(rt) ? rt : nullptr;
}


// §28.7 / #1328: dispose the prior value of an owned class/interface CLASS
// field before storing the new owner. Parallel to lowerOwnedCollectionFieldStore
// for collections.
//
// Order (per spec §28.7 / the disposeDisplacedOwnedClassLocal local analog):
//   load-old → null-guard (moved-from or never-assigned → null) →
//   identity-guard (self-assign `this.f := this.f` must NOT dispose) →
//   dispose-old → store-new.
//
// Constructor first-time assignments are safe: the object is calloc-zeroed
// (field holds null → null-guard skips disposal). The §28.4-step-2 auto-dispose
// (emitOwnedFieldDisposals) runs after our store and disposes the new value at
// scope end — no double-free. Inside a destructor body, a reassignment disposes
// the old value here; the auto-dispose after the body disposes the new value —
// correct. emittingDisposerBody_ does NOT need to gate this: the auto-dispose's
// null-guard (and the §28.6 isDisposed flag) protect against double-dispose.
bool Emitter::lowerOwnedClassFieldStore(const ast::Expr& target,
                                        llvm::Value* fieldAddr,
                                        llvm::Value* newVal) {
    if (!isOwnedClassFieldLvalue(target)) return false;
    if (!fieldAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    // Load the old object pointer.
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), fieldAddr, "ocls.old");

    // Null-guard (a moved-from slot holds null) AND identity-guard (a self-
    // assignment `this.f := this.f` would otherwise dispose the value that is
    // being stored → UAF). Mirrors disposeDisplacedOwnedClassLocal exactly.
    llvm::Value* nullp = llvm::ConstantPointerNull::get(ptrTy());
    llvm::Value* live = builder_.CreateICmpNE(oldVal, nullp, "ocls.live");
    llvm::Value* doDispose = builder_.CreateAnd(
        live, builder_.CreateICmpNE(oldVal, newVal, "ocls.diff"));

    auto* dispBB = llvm::BasicBlock::Create(llvm_, "ocls.dispose", currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "ocls.cont", currentFn_);
    builder_.CreateCondBr(doDispose, dispBB, contBB);
    builder_.SetInsertPoint(dispBB);
    // #1644 / §29.7: an owned iterator-interface field (IEnumerable<T> /
    // IOwningEnumerable<T>) holds an iterator-vtable object whose Dispose is at
    // slot 1 (iterator format [0]=td,[1]=Dispose,[2]=MoveNext,[3]=Current) — and
    // that Dispose FREES THE FRAME ITSELF (§29.7). Dispatch slot 1 directly; do
    // NOT use the class-vtable slot-2 emitDisposeAndReclaim, which would invoke
    // MoveNext and never free the frame. The doDispose guard above already
    // excluded null / self-assign, so no per-object null-guard is needed here.
    // Mirrors emitOwnedFieldDisposals' iterField branch (the scope-end analog).
    sema::Symbol* sym = ctx_.exprSymbol(target);
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    if (fs && isOwnedIteratorInterfaceField(fs)) {
        // fix #6414 / §8.1 / §28.5 / §28.7 / §29.7 (v0.338): the drop-on-
        // overwrite twin of the scope-end `iterField` arm in
        // LlvmBackend_Disposal.cpp. §28.7 ("Reassigning owned fields and locals
        // — drop-on-overwrite") requires the displaced value to be disposed
        // "null-guarded and dynamically dispatched, exactly the machinery
        // scope-end disposal already uses" — so this arm and that one must
        // classify the same value the same way, and before this change only
        // the scope-end half could be fixed at a time.
        //
        // Everything in this arm assumes the ITERATOR format
        // ([0]=td,[1]=Dispose,[2]=MoveNext,[3]=Current, §29.7) and calls through
        // slot 1. That is right for the two kinds MEASURED to reach it (a
        // vtable-backed iterator WRAPPER, and a real enumerator frame, both of
        // which are clean today) and WRONG for a user class: §8.1 makes
        // `class MyE: IEnumerable<int>` legal, §28.5 admits the interface-typed
        // owned field because "runtime dispatch resolves disposal to the
        // underlying class's Dispose()", and the value is stored RAW, so word 0
        // is the CLASS vtable and slot 1 of it is not a Dispose function.
        // MEASURED, 500 reassignments: `AddressSanitizer: SEGV … "PC is at a
        // non-executable region. Maybe a wild jump?" #0 itmap$M.MyE` with no
        // intervening frame; plain oracle `Segmentation fault (core dumped)`,
        // exit 139.
        //
        // The discriminator is the same `bz_obj_is_string(val,
        // vtableTablePtr())` the other three sites use, and it discriminates in
        // the right direction HERE FOR THE SAME REASON: ITERATOR vtables are not
        // registered, so they answer "string" and keep the slot-1 dispatch they
        // need; a user class's vtable IS registered (user and imported classes
        // alike, #1843's `finalizeVtableTable` for lazily-created specialized
        // vtables), so it answers "not a string" and takes the class arm. No
        // extra predicate is needed because `isOwnedIteratorInterfaceField(fs)`
        // already established that the slot's declared type is an
        // iterator-interface head.
        //
        // The class arm is `emitDisposeAndReclaim` — LITERALLY the `else` arm
        // below, i.e. what a user class in an `owned` slot gets everywhere
        // else: freed exactly once, its own `owned` fields discharged by its
        // destructor rather than reinterpreted as an iterator frame. Both arms
        // converge on `contBB`, which already carries the store as its
        // terminator, so no new terminator hazard is introduced.
        auto* isStrFn = runtime_.declare("bz_obj_is_string", i32(), {ptrTy(), ptrTy()});
        llvm::Value* isStr = builder_.CreateCall(
            isStrFn, {oldVal, vtableTablePtr()}, "ocls.iter.isstr");
        llvm::Value* isVtable =
            builder_.CreateICmpEQ(isStr, builder_.getInt32(0));
        llvm::Value* notNull = builder_.CreateICmpNE(
            oldVal, llvm::ConstantPointerNull::get(ptrTy()));
        llvm::Value* isUserClass =
            builder_.CreateAnd(isVtable, notNull, "ocls.iter.userclass");
        auto* iterObjBB = llvm::BasicBlock::Create(
            llvm_, "ocls.iter.obj", currentFn_);
        auto* iterSlot1BB = llvm::BasicBlock::Create(
            llvm_, "ocls.iter.slot1", currentFn_);
        builder_.CreateCondBr(isUserClass, iterObjBB, iterSlot1BB);
        builder_.SetInsertPoint(iterObjBB);
        emitDisposeAndReclaim(oldVal);
        builder_.CreateBr(contBB);
        builder_.SetInsertPoint(iterSlot1BB);
        llvm::Value* vt = builder_.CreateLoad(ptrTy(), oldVal);
        llvm::Value* dispSlot =
            builder_.CreateGEP(ptrTy(), vt, {builder_.getInt32(1)});
        llvm::Value* dispFnPtr = builder_.CreateLoad(ptrTy(), dispSlot);
        auto* dispTy = llvm::FunctionType::get(
            llvm::Type::getVoidTy(llvm_), {ptrTy()}, false);
        builder_.CreateCall(dispTy, dispFnPtr, {oldVal});
    } else {
        emitDisposeAndReclaim(oldVal);
    }
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);

    // Store new value after disposing old (spec §28.7: RHS first, then dispose
    // displaced, then store). The field holds null between dispose and store; the
    // §28.4-step-2 emitOwnedFieldDisposals null-guard handles a re-entrant
    // dispose that catches the field in that window (null → skips it).
    builder_.CreateStore(newVal, fieldAddr);
    return true;
}


// fix #5440 (identity guard) / §35.4 (v0.315): is `target` an `owned` Choice instance-field
// lvalue? Mirrors isOwnedClassFieldLvalue's shape and scope guards. Records are
// excluded because they have no §28.4-step-2 auto-dispose (same reason
// isOwnedClassFieldLvalue excludes them). The field must be classified as
// Owning by classifyChoiceType — value-like / borrow-bearing choices are
// excluded, exactly as the local form is.
bool Emitter::isOwnedChoiceFieldLvalue(const ast::Expr& target) {
    if (localSlot(target)) return false;
    {
        llvm::Type* dummy = nullptr;
        if (refParamAddr(target, dummy)) return false;
    }
    if (staticFieldGlobal(target)) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    if (!sym) return false;
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    if (!fs) return false;
    // Must be a CLASS instance field (not a record — no §28.4-step-2
    // auto-dispose, §9.7). Mirrors isOwnedClassFieldLvalue.
    if (!fs->parent || fs->parent->kind != ast::TypeDeclKind::Class) return false;
    // Resolve the declared type: for an imported field (fs->decl == nullptr)
    // use ctx_.importedMemberType; otherwise use fs->decl->type.
    const sema::TypeRef* rt = nullptr;
    if (!fs->decl) {
        rt = ctx_.importedMemberType(fs);
    } else {
        // SEAM-ACCESSOR: both-sources carry — the `!fs->decl` arm above is the
        // symbol-side channel for an IMPORTED field (#3671), this the local
        // half; an AST-only read answers WRONG for every imported field and
        // re-opens #5440's double-dispose. // per §35.4, §28.7, v0.315
        auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
        if (!fd || !fd->type) return false;
        rt = ctx_.resolvedType(*fd->type);
    }
    if (!rt) return false;
    const sema::TypeRef* res = resolveTypeParamRef(rt);
    if (!res || res->kind != sema::TypeRef::Kind::Named || !res->declaration)
        return false;
    if (res->declaration->kind != ast::TypeDeclKind::Choice) return false;
    // §3.6 rule 2 + §35.4: classification is per-instantiation.
    auto verdict = common::classifyChoiceType(res, ctx_);
    return verdict && *verdict == common::ChoiceClassification::Owning;
}

const sema::TypeRef* Emitter::owningChoiceFieldType(
        const sema::FieldSymbol* fs) {
    if (fs->posParam) {
        // A captured `owned` primary-ctor parameter (§22.10). Mirrors the
        // posParam arms in isOwnedReferenceField and taskFamilyTypeFromField.
        const sema::TypeRef* pt = capturedOwnedPrimaryParamType(fs);
        if (!pt || pt->kind != sema::TypeRef::Kind::Named || !pt->declaration)
            return nullptr;
        if (pt->declaration->kind != ast::TypeDeclKind::Choice) return nullptr;
        auto verdict = common::classifyChoiceType(pt, ctx_);
        if (!verdict || *verdict != common::ChoiceClassification::Owning)
            return nullptr;
        return pt;
    }
    // For a choice-typed field, the ownership obligation comes from the choice
    // TYPE's classification (§35.4: any case with an `owned` payload makes the
    // whole choice Owning), NOT the field's own `owned` modifier. This mirrors
    // how `classifyChoiceType` determines ownership for local declarations.
    const sema::TypeRef* rt = nullptr;
    if (!fs->decl) {
        rt = ctx_.importedMemberType(fs);
    } else {
        // SEAM-ACCESSOR: both-sources carry — the `!fs->decl` arm above is the
        // symbol-side channel for an IMPORTED field (#3671), this cast is the
        // local half. Same shape and same reason as the cast in
        // isOwnedChoiceFieldLvalue immediately above; §35.4 classification must
        // agree for an imported choice field or drop-on-overwrite would miss it.
        // per §35.4, v0.315
        auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
        if (!fd || !fd->type) return nullptr;
        rt = ctx_.resolvedType(*fd->type);
    }
    if (!rt) return nullptr;
    const sema::TypeRef* res = resolveTypeParamRef(rt);
    if (!res || res->kind != sema::TypeRef::Kind::Named || !res->declaration)
        return nullptr;
    if (res->declaration->kind != ast::TypeDeclKind::Choice) return nullptr;
    auto verdict = common::classifyChoiceType(res, ctx_);
    if (!verdict || *verdict != common::ChoiceClassification::Owning)
        return nullptr;
    return res;
}

// fix #10123 (stdlib §4.9, §28.5, v0.363): the resolved §4.9
// `DrainedEntry<K, V>` type of an `owned` field of that type — or null.
//
// stdlib §4.9 (v0.363), verbatim:
//
//     public class DrainedEntry<K, V>: IDisposable where V: class
//       public constructor(key: K, owned value: V);
//       public readonly property Key: K;
//       public owned Value: V;                        // owned
//     end DrainedEntry;
//
// ⇒ the entry OWNS its `V`, so an `owned` field of that type carries the
// §28.5 owned-field cascade: the field's HOLDER must dispose the entry, and
// disposing the entry disposes its `V`.
//
// THE DEFECT. The entry is LOWERED as the by-value `{K, V}` struct (no user
// TypeDecl), so every declaration-shaped field test — `isOwnedReferenceField`
// and its siblings — rejects it, and the field was SILENTLY SKIPPED by
// `emitOwnedFieldDisposals`' cascade: the field's `V` was never disposed.
// MEASURED on r30-c1 under ASan/LSan: `class H { public owned E:
// DrainedEntry<string, R>; }` — one `H` per drained entry — leaked 67 B in 4
// allocations and printed no `disp` line.
//
// The classification mirrors `owningChoiceFieldType`'s shape: the `owned`
// modifier comes from the FIELD (`hasOwnedModifier`), and the type from the
// field's declaration — or from the imported metadata for an IMPORTED field
// (the `!fs->decl` arm), so both channels are covered.
const sema::TypeRef* Emitter::ownedDrainedEntryFieldType(
        const sema::FieldSymbol* fs) {
    if (!fs) return nullptr;
    if (fs->posParam) {
        // A captured `owned` primary-ctor parameter (§22.10) — the same shape
        // the sibling field classifiers admit.
        const sema::TypeRef* pt = capturedOwnedPrimaryParamType(fs);
        if (!pt) return nullptr;
        const sema::TypeRef* res = resolveTypeParamRef(pt);
        return common::isDrainedEntryClassType(res) ? res : nullptr;
    }
    if (!hasOwnedModifier(fs)) return nullptr;
    const sema::TypeRef* rt = nullptr;
    if (!fs->decl) {
        rt = ctx_.importedMemberType(fs);
    } else {
        // SEAM-ACCESSOR: both-sources carry — the `!fs->decl` arm above is the
        // symbol-side channel for an IMPORTED field (#3671), this the local
        // half; an AST-only read answers WRONG for every imported field and
        // would re-open #5440's double-dispose. Mirrors
        // `isOwnedChoiceFieldLvalue`'s identical pair. // per §4.9, §28.5,
        // v0.363
        auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
        if (!fd || !fd->type) return nullptr;
        rt = ctx_.resolvedType(*fd->type);
    }
    if (!rt) return nullptr;
    const sema::TypeRef* res = resolveTypeParamRef(rt);
    if (!common::isDrainedEntryClassType(res)) return nullptr;
    return res;
}


// fix #5440 (identity guard) / §35.4 / §28.7 (v0.315): dispose the prior value of an owning
// CHOICE field before storing the new owner — the field analog of
// disposeDisplacedOwningChoiceLocal. Order: load-old → null-guard
// (moved-from / never-assigned slot) → identity-guard (self-assign
// `this._o := this._o` must NOT dispose) → emitOwningChoiceLocationDisposal
// (handles both bare `C` and nullable `C?`) → caller stores the new value.
// Constructor first-time assignments are safe: the object is calloc-zeroed
// (null → null-guard skips). Unlike the class-field sibling, no
// lhsMovedFromAtStore check is needed here: a moved-from choice field holds
// zeroed bytes; loading tag 0 and taking the no-op switch arm is safe.
bool Emitter::lowerOwnedChoiceFieldStore(const ast::Expr& target,
                                        llvm::Value* fieldAddr,
                                        llvm::Value* newVal,
                                        const ast::Expr* rhsExpr) {
    if (!isOwnedChoiceFieldLvalue(target)) return false;
    if (!fieldAddr || !newVal) return false;
    sema::Symbol* sym = ctx_.exprSymbol(target);
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    if (!fs) return false;
    // Re-derive the resolved TypeRef (same path as isOwnedChoiceFieldLvalue).
    const sema::TypeRef* rt = nullptr;
    if (!fs->decl) {
        rt = ctx_.importedMemberType(fs);
    } else {
        // SEAM-ACCESSOR: both-sources carry — third arm of the same
        // resolve-the-field-type idiom (see isOwnedChoiceFieldLvalue and
        // owningChoiceFieldType); the `!fs->decl` arm above is the
        // symbol-side channel for an IMPORTED field, this cast the local half.
        // per §35.4, §28.7, v0.315
        auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
        if (!fd || !fd->type) return false;
        rt = ctx_.resolvedType(*fd->type);
    }
    if (!rt) return false;
    const sema::TypeRef* res = resolveTypeParamRef(rt);
    if (!res || res->kind != sema::TypeRef::Kind::Named || !res->declaration)
        return false;
    // Compute the LLVM type of the field value from the sema type reference.
    llvm::Type* fieldTy = nullptr;
    if (res->nullable) {
        fieldTy = nullableValueStructTy(res);
    } else {
        TypeSubstitution::Scope subst(subst_, recordBindings(res));
        fieldTy = choiceStruct(res->declaration);
    }
    if (!fieldTy) return false;
    // Null-guard AND identity-guard: for a nullable field, check hasValue != 0
    // (a null nullable holds no payloads to dispose) AND the payload pointers are
    // not identical (self-assign `h._o := h._o` on a non-null nullable would
    // otherwise dispose the payload that is being stored back). For a non-nullable
    // field, always proceed to the disposal block, but AND with the identity check
    // so self-assignment `h._o := h._o` is skipped — the switch arm's no-op
    // coverage is only for choice cases with no owned payloads, not for the
    // self-assignment double-dispose path.
    //
    // fix #6182 (§35.4 rule 1 + §15.3 *Whole-value reassignment*, v0.338): the
    // identity half compares EVERY leaf of the two values, not "payload field
    // 0 of the first case as a pointer". A payload field of a move-only value
    // type makes the choice owning as much as an `owned` class payload does
    // (§35.4 rule 1: "or a payload field of a move-only value type (§15.3 — an
    // owning inline array or another owning choice, transitively)"), and
    // there field 0 is a nested choice STRUCT: `icmp eq %choice.Own ...` is
    // not an instruction ("Invalid operand types for ICmp instruction",
    // `IR verification failed`) — MEASURED at r30-c1 (8cb5f314) on
    // `class Holder public F: NG; ... F := NG.Has(x);` with
    // `choice NG Has(v: Own), No;`. Self-assignment (§15.3: "self-assignment
    // ... is a no-op") reads the new value out of the very location being
    // stored to, so it is leaf-for-leaf identical; and a value that is
    // leaf-for-leaf identical to the displaced one holds the same owned
    // pointers, so there is nothing the store displaces. Any genuinely new
    // value differs in at least the owned pointer of its active case.
    std::function<llvm::Value*(llvm::Value*, llvm::Value*)> leavesEqual =
        [&](llvm::Value* a, llvm::Value* b) -> llvm::Value* {
        llvm::Type* ty = a->getType();
        if (ty != b->getType()) return llvm::ConstantInt::getFalse(llvm_);
        // A freshly constructed value's INACTIVE case payloads were never
        // written (#5460's "poison read"); `freeze` pins each such leaf to
        // some value, so the conjunction is decided by the leaves that were.
        if (!ty->isAggregateType()) {
            a = builder_.CreateFreeze(a);
            b = builder_.CreateFreeze(b);
        }
        unsigned n = 0;
        if (auto* st = llvm::dyn_cast<llvm::StructType>(ty))
            n = st->getNumElements();
        else if (auto* at = llvm::dyn_cast<llvm::ArrayType>(ty))
            n = static_cast<unsigned>(at->getNumElements());
        else if (ty->isIntOrPtrTy())
            return builder_.CreateICmpEQ(a, b, "ocfs.leafSame");
        else if (ty->isFloatingPointTy()) {
            // Bit identity, not `==`: a NaN payload is identical to itself.
            llvm::Type* bits = llvm::IntegerType::get(
                llvm_, static_cast<unsigned>(ty->getPrimitiveSizeInBits()));
            return builder_.CreateICmpEQ(builder_.CreateBitCast(a, bits),
                                         builder_.CreateBitCast(b, bits),
                                         "ocfs.leafSame");
        } else
            return llvm::ConstantInt::getFalse(llvm_);
        llvm::Value* all = llvm::ConstantInt::getTrue(llvm_);
        for (unsigned i = 0; i < n; ++i)
            all = builder_.CreateAnd(
                all,
                leavesEqual(builder_.CreateExtractValue(a, {i}),
                            builder_.CreateExtractValue(b, {i})),
                "ocfs.leavesSame");
        return all;
    };
    llvm::Value* doDispose = nullptr;
    if (res->nullable) {
        // For nullable: hv != 0 (null guard) AND identity check (same hv, same tag,
        // same payload pointer = self-assign, skip). The nullable wrapper is
        // { i8 hasValue, <choice struct> inner }.
        llvm::StructType* st = llvm::cast<llvm::StructType>(fieldTy);
        llvm::Value* oldNV = builder_.CreateLoad(st, fieldAddr, "ocfs.oldNV");
        llvm::Value* hvOld = builder_.CreateExtractValue(oldNV, {0u}, "ocfs.hvOld");
        llvm::Value* hvNew = builder_.CreateExtractValue(newVal, {0u}, "ocfs.hvNew");
        llvm::Value* innerOld = builder_.CreateExtractValue(oldNV, {1u}, "ocfs.innerOld");
        llvm::Value* innerNew = builder_.CreateExtractValue(newVal, {1u}, "ocfs.innerNew");
        // Old must be non-null to have anything to dispose.
        llvm::Value* hvOldNonNull = builder_.CreateICmpNE(
            hvOld, llvm::ConstantInt::get(nullablePrimHasValTy(), 0), "ocfs.oldNonNull");
        // Identity guard: same hasValue AND same tag AND same payload pointer.
        llvm::Value* hvSame = builder_.CreateICmpEQ(hvOld, hvNew, "ocfs.hvSame");
        llvm::Value* tagOld = builder_.CreateExtractValue(innerOld, {0u}, "ocfs.tagOld");
        llvm::Value* tagNew = builder_.CreateExtractValue(innerNew, {0u}, "ocfs.tagNew");
        llvm::Value* tagSame = builder_.CreateICmpEQ(tagOld, tagNew, "ocfs.tagSame");
        // Payload pointer comparison: only valid when tags match (same case).
        // Extract field 1 (payload) from inner, then field 0 (the owned ptr).
        // For an owning choice case, the payload at field 1 is always a {ptr} struct.
        // fix #6182: every leaf of the inner choice value (see `leavesEqual`).
        llvm::Value* ptrSame = leavesEqual(innerOld, innerNew);
        llvm::Value* identitySame = builder_.CreateAnd(
            builder_.CreateAnd(hvSame, tagSame, "ocfs.hvTagSame"), ptrSame, "ocfs.identitySame");
        // Dispose: old is non-null AND NOT identity-same.
        doDispose = builder_.CreateAnd(hvOldNonNull, builder_.CreateNot(identitySame, "ocfs.notSame"), "ocfs.doDispose");
    } else {
        // fix #5460 (poison read) / §35.4 / §28.7 (v0.315): the non-nullable
        // identity guard must not read the inactive payload of a non-owning case.
        // The choice struct is { i32 tag, case0_payload, case1_payload, ... }.
        // For a non-owning case (e.g. `Bundle.Empty`), field 1 is a { i8 }
        // padding struct (choiceCasePayloadStruct: empty payload → { i8 });
        // extracting field 0 (the owned ptr) from that is poison in LLVM.
        // Fix: gate the payload-pointer comparison behind a per-case hasPayload
        // check, using separate basic blocks so the non-owning arm never loads
        // the poison value.  When the case has no payload, `same = tagSame`
        // is sufficient — a non-owning case holds nothing to dispose regardless
        // of bytes.  When the case has a payload and tags match, the original
        // ptrSame comparison detects self-assignment (§28.7).  When tags differ,
        // doDispose=true regardless (the switch arm handles the actual disposal).
        llvm::Value* oldVal = builder_.CreateLoad(fieldTy, fieldAddr, "ocfs.old");
        llvm::Value* tagOld = builder_.CreateExtractValue(oldVal, {0u}, "ocfs.tagOld");
        llvm::Value* tagNew = builder_.CreateExtractValue(newVal, {0u}, "ocfs.tagNew");
        llvm::Value* tagSame = builder_.CreateICmpEQ(tagOld, tagNew, "ocfs.tagSame");
        // Determine if the active case has an owning payload to dispose.
        // choiceCasePayloadStruct: empty payload → { i8 }, non-empty → { ptr }.
        auto cases = choiceCasesOf(res->declaration);
        llvm::Value* hasPayload = nullptr;
        for (std::size_t i = 0; i < cases.size(); ++i) {
            const sema::ChoiceCaseSymbol* cc = cases[i];
            bool caseHasPayload = cc && cc->caseDecl && !cc->caseDecl->payload.empty();
            llvm::Value* thisTagVal = llvm::ConstantInt::get(i32(), static_cast<unsigned>(i));
            llvm::Value* tagIsThis = builder_.CreateICmpEQ(tagOld, thisTagVal, "ocfs.tagIsCase");
            llvm::Value* thisHasPayload = builder_.CreateSelect(
                tagIsThis,
                caseHasPayload ? llvm::ConstantInt::getTrue(llvm_) : llvm::ConstantInt::getFalse(llvm_),
                llvm::ConstantInt::getFalse(llvm_));
            if (!hasPayload)
                hasPayload = thisHasPayload;
            else
                hasPayload = builder_.CreateOr(hasPayload, thisHasPayload, "ocfs.hasPayload");
        }
        if (!hasPayload) hasPayload = llvm::ConstantInt::getFalse(llvm_);
        auto* owningBB = llvm::BasicBlock::Create(llvm_, "ocfs.owning", currentFn_);
        auto* nonOwningBB = llvm::BasicBlock::Create(llvm_, "ocfs.nonowning", currentFn_);
        auto* mergeBB = llvm::BasicBlock::Create(llvm_, "ocfs.tagcmp.merge", currentFn_);
        builder_.CreateCondBr(hasPayload, owningBB, nonOwningBB);
        // owning arm: both cases have payloads; compare payload pointers.
        builder_.SetInsertPoint(owningBB);
        // fix #6182: every leaf of the choice value (see `leavesEqual`).
        llvm::Value* ptrSame = leavesEqual(oldVal, newVal);
        llvm::Value* sameOwning = builder_.CreateAnd(tagSame, ptrSame, "ocfs.same.owning");
        builder_.CreateBr(mergeBB);
        // non-owning arm: no payload to dispose; identity is tag-only.
        builder_.SetInsertPoint(nonOwningBB);
        builder_.CreateBr(mergeBB);
        // merge: phi on hasPayload to pick the right comparison result.
        builder_.SetInsertPoint(mergeBB);
        auto* phi = builder_.CreatePHI(i1(), 2, "ocfs.same");
        phi->addIncoming(sameOwning, owningBB);
        phi->addIncoming(tagSame, nonOwningBB);
        doDispose = builder_.CreateNot(phi, "ocfs.doDispose");
    }
    auto* dispBB = llvm::BasicBlock::Create(llvm_, "ocfs.dispose", currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "ocfs.cont", currentFn_);
    auto* joinBB = llvm::BasicBlock::Create(llvm_, "ocfs.join", currentFn_);
    builder_.CreateCondBr(doDispose, dispBB, contBB);
    builder_.SetInsertPoint(dispBB);
    emitOwningChoiceLocationDisposal(fieldAddr, res);
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
    // Store the new value. For non-nullable: always. For nullable: if we got
    // here, either hasValue was 0 (skip dispose, store anyway) or dispose ran.
    builder_.CreateStore(newVal, fieldAddr);
    // fix #5652 (the TAKER half) / §15.3 *Move-only value types* / §28.7
    // *Reassigning owned fields and locals — drop-on-overwrite* / §28.8.1 *The
    // vacated location* (v0.334). The store above is a WHOLE-VALUE transfer out
    // of a move-only taker, so the TAKER must be vacated with it — the source
    // half of this pair is `lowerUnary`'s owning-CHOICE field arm
    // (LlvmBackend_Exprs2.cpp, fix #5652 field spelling), which `d2a871ca`
    // installed and which structurally CANNOT reach this: its mark is on the
    // FIELD, and the taker at `h.C := t` is a LOCAL. Marking it is exactly
    // `markOwningChoiceMovedFromCore`, whose rationale ("the taker stays the
    // SOLE owner") and zero-store encoding this reuses unchanged.
    //
    // §28.7: "A moved-from or null location therefore stores without disposal
    // — which is precisely how the field-restoration rule's `move`-then-reassign
    // idiom stays single-disposal". §28.8.1 *The vacated location* generalizes
    // the vacated-state posture to every vacated field and slot; §15.3's *Local
    // lifetime* bullet is the local-side half — a whole-value move "leaves the
    // local holding no value rather than a hole, so no pass walks it
    // (…'discharge machinery skips it')".
    //
    // §15.3's *Rules* first bullet is the rule that makes `h.C := t` a MOVE at
    // all, not a copy: "Assignment transfers the value from source to
    // destination, leaving the source in moved-from state." §15.3 also states
    // the source-side consequence for the reassignment form at *Whole-value
    // reassignment*: "The new value arrives with its own per-slot states —
    // `a := b;` where `b` (a whole-value move) carries moved-from slots leaves
    // `a` carrying them, with `b`'s restoration obligations transferred to
    // `a`." So the taker's obligations move WITH the value, and the taker's
    // scope-end pass must not also fire.
    //
    // ORDER. AFTER the store, mirroring the local-target sibling
    // `markOwningChoiceLocalMovedFrom(as->target.get(), as->value.get())` in
    // LlvmBackend_Stmts.cpp (#4566), whose comment records the same reason: the
    // value the store read out of the taker slot is already in the field.
    //
    // WHY THIS CANNOT LEAK. `markOwningChoiceMovedFromCore` marks ONLY a bare
    // identifier naming a plain `ast::LocalDecl` local of an OWNING-CHOICE type
    // whose alloca is exactly that choice struct — i.e. a local this backend
    // enrolls in the scope-end active-case pass, the very pass the mark
    // suppresses. A fresh case construction (`h.C := Slot.Full(new R)`), a
    // field read, or a call result is not a bare identifier and is declined, so
    // nothing the arm did not adopt is marked. The reverse failure — failing to
    // mark a taker the field DID adopt — is the double free being fixed here.
    //
    // MEASURED at r23-c28 (d2a871ca) on
    //   using var h := new Holder(); var t := move h.C; h.C := t;
    // `restored` then `dispose c` then heap-use-after-free, READ of size 8 in
    // bz$M.Holder$DisposeCore (ASan on the generated code), of a region freed by
    // `t`'s scope-end active-case pass and allocated in the field initializer:
    // the field took the payload the taker still owned. Loop-amplified by hand on
    // the same base: the disposal-COUNT program double-freed on every one of
    // 200 iterations (400 destructor lines, and ASan aborts the first).
    //
    // `!emittingDisposerBody_` is enforced inside the mark itself
    // (LlvmBackend_Disposal.cpp), for the reason the two `lowerUnary` field arms
    // state: inside a destructor the sole disposal site for an owned location is
    // the auto-dispose pass, so vacating a local there would make it skip a
    // still-owned payload — a LEAK.
    //
    // fix #7858 (§17.8 / §35.4 / §15.3, v0.355): PEEL the `!` (and `move`)
    // layers before the mark, so the marker sees the BARE IDENTIFIER the `!`
    // read denotes.
    //
    // §17.8: "Over a named owned binding, `x!` is therefore classified by its
    // position exactly as the bare read `x` is ... `sink._f := x!;` consumes `x`
    // exactly as `sink._f := x;` does" (spec:3662). So `h.G := o!` is the SAME
    // whole-value transfer as `h.G := o` — the local `o` is the TAKER and must
    // be vacated with the payload — and the plain spelling's field-store caller
    // marks it (this very call site, with a bare `rhsExpr`). The `!` spelling
    // did not: `markOwningChoiceMovedFromCore`'s source test is a BARE
    // IDENTIFIER (`dynamic_cast<const ast::IdentifierExpr*>`), and a
    // `PostfixBangExpr` wrapper is not one, so the mark was DECLINED and the
    // taker kept its scope-end active-case disposal while the field had
    // already taken the payload — a double free.
    //
    // The peel is the SAME one the local-target sibling
    // `markOwningChoiceLocalMovedFrom` (LlvmBackend_Disposal.cpp:8412) applies
    // before it calls the same core — "The `!` and `move` layers, in either
    // order, are peeled to the identifier the core marks". This field-store
    // caller was the one the sibling's comment names as still keeping "their
    // existing shapes" ("the argument and field-store callers of the core keep
    // their existing shapes"), and that is the shape #7858 measures.
    //
    // MEASURED at r30-c1 (7d4c6614) on
    //   var o: OC? := OC.Text(new Res()); var h := new Hold(); h.G := o!;
    // -> AddressSanitizer: heap-use-after-free (READ of size 8) — the payload
    // freed by the field's own disposal and read again by `o`'s scope-end
    // active-case pass. The differential control is the plain spelling
    // (`h.G := o`), which is clean today and stays clean.
    //
    // Only the postfix `!` and the `move` unary are peeled, and only the
    // peeled result is substituted when it is a bare IDENTIFIER — the same
    // admission the sibling uses, so a conditional or a fresh construction
    // still reaches the core unchanged and the core's own conditional arm
    // keeps its per-branch marking.
    const ast::Expr* markSrc = rhsExpr;
    {
        const ast::Expr* core = markSrc;
        while (core) {
            if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(core)) {
                if (!pb->operand) break;
                core = pb->operand.get();
                continue;
            }
            if (auto* u = dynamic_cast<const ast::UnaryExpr*>(core)) {
                if (u->op != "move" || !u->operand) break;
                core = u->operand.get();
                continue;
            }
            break;
        }
        if (core != markSrc && dynamic_cast<const ast::IdentifierExpr*>(core))
            markSrc = core;
    }
    markOwningChoiceMovedFromCore(/*targetLd=*/nullptr, markSrc);
    builder_.CreateBr(joinBB);
    builder_.SetInsertPoint(joinBB);
    return true;
}


// §28.7 / §30.5 (#2173): dispose the prior value of an owned Task-family
// FIELD before storing the new owner — the field analog of the using-var
// task path (it->task in LlvmBackend_Disposal.cpp's emitDisposals). The
// displacement must dispose the OLD task (which disposes its result, §30.5)
// so stale uses fault as DisposedAccessException in checked mode. Mirrors
// lowerOwnedClassFieldStore's load-old → null-guard → identity-guard →
// dispose-old → store-new shape with two crucial differences:
//
//   (a) NULL THE SLOT BEFORE DISPOSING (#2173): a task's disposal may
//       trigger continuations (the bz_task_fire_and_forget completion
//       continuation can resume code that touches `this.f`); if the slot
//       still held the OLD task pointer when the continuation ran, the
//       continuation could re-dispose / observe a freed object. The new
//       task stays in its evaluated SSA temporary while the slot is null,
//       then is stored after disposal, preserving §28.7's required order.
//
//   (b) The disposal pattern is the full using-var task protocol: for an
//       OwningTask<T:class> result, attach the per-T disposer via
//       bz_task_set_result_disposer so an unconsumed result is freed by
//       bz_task_free wherever it lands (matching the scope-end path the
//       class-local owned-task auto-drop follows, #1868); then run the
//       §30.9 fault-ownership error_obj prelude (isError → defer/handle
//       error → fire_and_forget) so a faulted task disposes its exception
//       EXACTLY ONCE; then bz_task_fire_and_forget (or the checked
//       variant in checkedDisposal_ mode).
//
// emitOwnedTaskDisposal does the disposal sequence at the given slot,
// shared by the field-store caller here and the scope-end caller in
// emitOwnedFieldDisposals (the analogous scope-end path).
bool Emitter::lowerOwnedTaskFieldStore(const ast::Expr& target,
                                       llvm::Value* fieldAddr,
                                       llvm::Value* newVal) {
    if (!isOwnedTaskField(target)) return false;
    if (!fieldAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    // Load the old task pointer.
    llvm::Value* oldVal = builder_.CreateLoad(ptrTy(), fieldAddr, "otask.old");

    // Null-guard (a moved-from slot holds null) AND identity-guard (a self-
    // assignment `this.f := this.f` would otherwise dispose the value that
    // is being stored → UAF). Mirrors lowerOwnedClassFieldStore exactly.
    llvm::Value* nullp = llvm::ConstantPointerNull::get(ptrTy());
    llvm::Value* live = builder_.CreateICmpNE(oldVal, nullp, "otask.live");
    llvm::Value* doDispose = builder_.CreateAnd(
        live, builder_.CreateICmpNE(oldVal, newVal, "otask.diff"));

    auto* dispBB  = llvm::BasicBlock::Create(llvm_, "otask.dispose", currentFn_);
    auto* storeBB = llvm::BasicBlock::Create(llvm_, "otask.store", currentFn_);
    auto* contBB  = llvm::BasicBlock::Create(llvm_, "otask.cont", currentFn_);
    builder_.CreateCondBr(doDispose, dispBB, storeBB);
    builder_.SetInsertPoint(dispBB);
    // Per §28.7, disposal of the displaced value precedes the new store. Null the
    // field first so a synchronous fire-and-forget continuation or result
    // destructor cannot observe/re-dispose the old task while its disposal runs.
    // The new value remains in the already-evaluated SSA temporary until storeBB.
    builder_.CreateStore(nullp, fieldAddr);
    // The slot is null while the helper disposes oldVal; storeBB installs the
    // already-evaluated new task only after the helper completes. The helper
    // itself never touches the field slot.
    sema::Symbol* sym = ctx_.exprSymbol(target);
    auto* fs = dynamic_cast<sema::FieldSymbol*>(sym);
    emitOwnedTaskDisposal(fs, oldVal);
    builder_.CreateBr(storeBB);
    builder_.SetInsertPoint(storeBB);
    // Constructor first-assignment (old null) and identity assignment both arrive
    // here directly; the displacement edge arrives only after old-task disposal.
    builder_.CreateStore(newVal, fieldAddr);
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
    return true;
}

void Emitter::armBoxBorrowPin(const ast::Node* declNode,
                              const ast::Type* declType,
                              const ast::Expr* init, llvm::Value* v) {
    if (!declNode || !currentFn_ || disposeStack_.empty()) return;
    // A sidecar alloca does not survive an async / iterator suspension (the
    // same reason collectBoxReleaseEligible declines a suspend-live managed
    // local): a state-machine body keeps the pre-#8444 borrow.
    if (smStateStruct_) return;
    LocalDeclInitView view = localDeclInitView(declNode);
    if (view.isUsing) return;
    const sema::TypeRef* targetTy =
        declType ? ctx_.resolvedType(*declType)
                 : (init ? ctx_.exprType(*init) : nullptr);
    if (!isObjectOrInterfaceTarget(targetTy)) return;
    const bool bindNow = init && v && v->getType()->isPointerTy() &&
                         isBoxBorrowPinSource(init, /*forArgument=*/false);
    // LOCALDECL-ONLY: `boundLater` asks whether a later `:=` rebinds the
    // local; a §21.1 `const` local is never an assignment target, so it is
    // pinned by `bindNow` (which reads `declNode` itself) or not at all.
    auto* ld = dynamic_cast<const ast::LocalDecl*>(declNode);
    const bool boundLater = ld && boxBorrowPinAssigned_.count(ld) != 0;
    if (!bindNow && !boundLater) return;
    llvm::AllocaInst* pin = allocCleanupSlot();
    builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), pin);
    if (bindNow) emitObjectSlotBoxOp(v, /*retain=*/true, pin);
    boxBorrowPins_[declNode] = BoxBorrowPin{pin, currentFn_};
    Disposal d{pin, nullptr};
    d.boxRelease = true;
    d.nullSlotAfterRelease = true;
    disposeStack_.back().push_back(d);
}

void Emitter::rebindBoxBorrowPin(const ast::Expr& target,
                                 const ast::Expr* value, llvm::Value* rhs) {
    if (boxBorrowPins_.empty() || !currentFn_) return;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(&target);
    if (!id) return;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc || !loc->decl) return;
    auto it = boxBorrowPins_.find(loc->decl);
    // The pin belongs to the function that lowered the declaration; a store
    // lowered into another function (a lambda body writing a captured local)
    // leaves it alone -- the pin then simply keeps its last box until the
    // local's scope ends.
    if (it == boxBorrowPins_.end() || it->second.fn != currentFn_) return;
    llvm::AllocaInst* pin = it->second.slot;
    llvm::Value* oldPin = builder_.CreateLoad(ptrTy(), pin, "boxpin.old");
    builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), pin);
    // Retain the new value BEFORE releasing the old pin: they may be the
    // same box.
    if (rhs && rhs->getType()->isPointerTy() &&
        isBoxBorrowPinSource(value, /*forArgument=*/false))
        emitObjectSlotBoxOp(rhs, /*retain=*/true, pin);
    refs_->emitBoxRelease(oldPin);
}

llvm::AllocaInst* Emitter::pinBoxBorrowArgument(llvm::Value* v) {
    if (!v || !v->getType()->isPointerTy() || !currentFn_) return nullptr;
    // No sidecar slot in a state machine (see armBoxBorrowPin); no pin
    // without a scope to own its unwind-path release.
    if (smStateStruct_ || disposeStack_.empty()) return nullptr;
    llvm::AllocaInst* pin = allocCleanupSlot();
    // The call site can run more than once per activation of its scope (a
    // loop condition), and its post-call release is skipped by an unwind:
    // whatever the slot still holds is released here, AFTER the new retain
    // (the two may be the same box).
    llvm::Value* oldPin = builder_.CreateLoad(ptrTy(), pin, "boxpin.arg.old");
    builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), pin);
    emitObjectSlotBoxOp(v, /*retain=*/true, pin);
    refs_->emitBoxRelease(oldPin);
    Disposal d{pin, nullptr};
    d.boxRelease = true;
    d.nullSlotAfterRelease = true;
    disposeStack_.back().push_back(d);
    return pin;
}

// #429 (box RETURN category) / §8.6 / §28.9: see the declaration in
// LlvmBackend_impl.hpp. Scan all locally-compiled method bodies in methodFns_.
// A MethodSymbol is added to boxReturnMethods_ iff its declared return type is
// Object or an interface, it is not imported, and every ReturnStmt in the body
// carries a value whose STATIC TYPE (ctx_.exprType) is a boxable value type or
// nullable value type. An arrow-body method counts iff its expression body has
// a boxable type. A method with no ReturnStmt (empty body or fall-off) is not
// added (it has no returns to count). This pre-pass runs BEFORE any method body
// is lowered, so all isUserMethodBoxReturnCall queries during per-body
// collectBoxReleaseEligible see a fully-populated set.
void Emitter::collectBoxReturnMethods() {
    // fix #6320 (§8.6 / §9.4, v0.338): the bare `this` keyword expression.
    static auto isThisIdent = [](const ast::Expr& e) {
        auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e);
        return id && id->name == "this";
    };
    // Recursive statement scanner: sets `allBox` to false if any ReturnStmt
    // returns a non-boxable value, and sets `hasReturn` to true when any
    // ReturnStmt with a value is found.
    struct Scanner {
        const sema::SemaContext& ctx;
        Emitter& em;
        bool allBox = true;
        bool hasReturn = false;
        // fix #6320 (§8.6 / §9.4, v0.338): a record/choice `this` is boxed
        // at the return (boxForTarget), though sema leaves it untyped.
        bool valueThis = false;

        void scanStmts(const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
            for (auto& s : stmts) scanStmt(s.get());
        }
        void scanStmt(const ast::Stmt* s) {
            if (!s || !allBox) return;
            if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s)) {
                if (rs->value) {
                    hasReturn = true;
                    const sema::TypeRef* srcTy = ctx.exprType(*rs->value);
                    if (!srcTy && valueThis && isThisIdent(*rs->value))
                        return;
                    if (!srcTy ||
                        (!em.isBoxableValueType(srcTy) &&
                         !em.isNullableValueTy(srcTy))) {
                        allBox = false;
                    }
                }
                return;
            }
            if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
                scanStmts(is->ifBranch.body);
                for (auto& br : is->elifBranches) scanStmts(br.body);
                scanStmts(is->elseBody);
            } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
                scanStmts(ws->body);
            } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
                scanStmts(fs->body);
            } else if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
                scanStmts(d->body);
            } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
                scanStmts(ts->body);
                for (auto& c : ts->catches)
                    if (c.body) scanStmt(c.body.get());
                scanStmts(ts->finallyBody);
            } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
                for (auto& arm : cs->arms)
                    scanStmts(arm.stmts);
            }
        }
    };

    for (auto& [sym, fn] : methodFns_) {
        if (ctx_.isImported(sym)) continue;
        // SEAM-ACCESSOR: gated by the `if (ctx_.isImported(...)) continue;`
        // line just above -- never reached for an imported symbol. #3152
        auto* md = dynamic_cast<const ast::MethodDecl*>(sym->decl);
        if (!md || !md->returnType) continue;
        const sema::TypeRef* rt = ctx_.resolvedType(*md->returnType);
        if (!rt || !isObjectOrInterfaceTarget(rt)) continue;
        // fix #6320: an instance method of a record or choice, whose `this`
        // is a value boxed at the return.
        const bool valueThis =
            !symbol_queries::isStaticMethod(sym) && sym->parent &&
            (sym->parent->kind == ast::TypeDeclKind::Record ||
             sym->parent->kind == ast::TypeDeclKind::Choice);

        if (md->bodyKind == ast::MethodBodyKind::Expression && md->exprBody) {
            // Arrow body: the body expression itself is the returned value.
            const sema::TypeRef* srcTy = ctx_.exprType(*md->exprBody);
            if (srcTy && (isBoxableValueType(srcTy) || isNullableValueTy(srcTy)))
                boxReturnMethods_.insert(sym);
            else if (!srcTy && valueThis && isThisIdent(*md->exprBody))
                boxReturnMethods_.insert(sym);
        } else if (md->bodyKind == ast::MethodBodyKind::Block && !md->stmts.empty()) {
            Scanner sc{ctx_, *this};
            sc.valueThis = valueThis;
            sc.scanStmts(md->stmts);
            if (sc.allBox && sc.hasReturn)
                boxReturnMethods_.insert(sym);
        }
        // Abstract or empty block body: not a box return method.
    }
    // fix #10219 (§28.9, §12.1, §8.6, v0.361): a producer that sits
    // in a vtable slot. The verdict above is a fact about ONE body, and a call
    // through the slot may run another (§12.1: an `override` shares its
    // base's slot) -- one this module cannot see when it is compiled later
    // (#10261). The module's box operations are then guarded at run time
    // (installGuardedBoxOps); nothing about the static verdict changes.
    for (const sema::MethodSymbol* ms : boxReturnMethods_)
        if (isVirtual(ms)) { dispatchedBoxProducerModule_ = true; break; }
}


// fix #2879 (spec §8.5 / §28.3 / §28.9, v0.240): the STRING twin of
// collectBoxReturnMethods. Populate objectStringReturnMethods_ BEFORE any
// method bodies are lowered, so isUserMethodObjectStringReturnCall has a
// complete set when its callers (`tryLowerConsoleCall` and the interpolation
// `appendPart` lambda in LlvmBackend_Exprs.cpp) query it.
//
// A MethodSymbol is added to objectStringReturnMethods_ iff:
//   (1) its declared return type is Object or an interface
//       (isObjectOrInterfaceTarget) — same shape as the box pre-pass;
//   (2) it is not imported — the callee body runs THIS module's codegen, so
//       the +1 producer classification holds;
//   (3) it is not an operator — operators are special-lowered and may have
//       hidden call-arg lifetimes (mirroring the box pre-pass's exclusion);
//   (4) every ReturnStmt in its body carries a value whose AST is a +1
//       string producer (isPlusOneStringProducer); the boolean predicate
//       mirrors the box pre-pass's isBoxableValueType / isNullableValueTy
//       gate, but for strings: a runtime concat, an interpolation, a
//       numeric `.ToString()`, a string `+`, a string slice, an `??` /
//       `case` / `if` expression of the same kind, or — recursively — a
//       call to another method in objectStringReturnMethods_.
//
// An arrow-body method counts iff its expression body itself is a +1 string
// producer. A method with no ReturnStmt (empty body or fall-off) is NOT
// added (it has no returns to count). A method whose body has a single
// missing-value ReturnStmt is also excluded (its return is the void/default
// `()`). Local naming follows the box pre-pass's `Scanner` struct: a closure
// walks the body and ANDs "every return is a producer" while ORing
// "any return exists" (a body with no returns cannot be classified).
void Emitter::collectObjectStringReturnMethods() {
    LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    struct Scanner {
        const sema::SemaContext& ctx;
        Emitter& em;
        bool allProducer = true;
        bool hasReturn = false;

        void scanStmts(const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
            for (auto& s : stmts) scanStmt(s.get());
        }
        void scanStmt(const ast::Stmt* s) {
            if (!s || !allProducer) return;
            if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s)) {
                if (rs->value) {
                    hasReturn = true;
                    if (!em.isPlusOneStringProducer(rs->value.get())) {
                        allProducer = false;
                    }
                }
                return;
            }
            if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
                scanStmts(is->ifBranch.body);
                for (auto& br : is->elifBranches) scanStmts(br.body);
                scanStmts(is->elseBody);
            } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
                scanStmts(ws->body);
            } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
                scanStmts(fs->body);
            } else if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
                scanStmts(d->body);
            } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
                scanStmts(ts->body);
                for (auto& c : ts->catches)
                    if (c.body) scanStmt(c.body.get());
                scanStmts(ts->finallyBody);
            } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
                for (auto& arm : cs->arms) scanStmts(arm.stmts);
            }
        }
    };

    for (auto& [sym, fn] : methodFns_) {
        if (ctx_.isImported(sym)) continue;
        // SEAM-ACCESSOR: gated by the `if (ctx_.isImported(...)) continue;`
        // line just above -- never reached for an imported symbol. #3152
        auto* md = dynamic_cast<const ast::MethodDecl*>(sym->decl);
        if (!md || !md->returnType) continue;
        const sema::TypeRef* rt = ctx_.resolvedType(*md->returnType);
        if (!rt || !isObjectOrInterfaceTarget(rt)) continue;

        if (md->bodyKind == ast::MethodBodyKind::Expression && md->exprBody) {
            // Arrow body: the body expression itself is the returned value.
            if (isPlusOneStringProducer(md->exprBody.get()))
                objectStringReturnMethods_.insert(sym);
        } else if (md->bodyKind == ast::MethodBodyKind::Block && !md->stmts.empty()) {
            Scanner sc{ctx_, *this};
            sc.scanStmts(md->stmts);
            if (sc.allProducer && sc.hasReturn)
                objectStringReturnMethods_.insert(sym);
        }
        // Abstract or empty block body: not an object string return method.
    }
}


// fix #2879 (spec §8.5 / §28.3 / §28.9, v0.240): predicate form of
// objectStringReturnMethods_. A CallExpr whose resolved callee is a USER-
// DEFINED, LOCALLY-COMPILED MethodSymbol (backed by an ast::MethodDecl, not
// imported, not an operator) that appears in objectStringReturnMethods_ —
// i.e. a method whose declared return type is Object/interface AND whose body
// provably always returns a +1 string producer. Such a call hands back
// EXACTLY +1: the fresh string the callee's body minted. The caller is the
// +1 owner.
//
// Parallel to isUserMethodBoxReturnCall for boxes. Cross-module imported
// methods are excluded (their callee does NOT run THIS module's
// collectObjectStringReturnMethods classification).
//
// fix #3349 (spec §8.5 / §28.3 / §28.9, v0.240): INTERFACE-DISPATCH sibling.
// The direct-Object shape (a CallExpr whose exprSymbol is a concrete class
// MethodSymbol in objectStringReturnMethods_) is admitted by the fast path
// above. The interface-dispatch shape (`var o: IFoo := h; o.Fresh()`) sees
// the abstract interface MethodSymbol, not the concrete implementation —
// the predicate is correctly negative there in #2879, and the call leaks the
// callee's +1. Extend the predicate to walk the receiver's static type to
// the concrete MethodSymbol, gated on the receiver being statically
// resolvable to a single concrete implementation:
//   * class receiver: findMethodByName walks the class hierarchy to the
//     override (mirrors the #2879 sibling at one indirection deeper).
//   * interface receiver: enumerate locally-compiled implementer classes;
//     admit ONLY when EXACTLY ONE such class's method is in
//     objectStringReturnMethods_ (multi-implementor interfaces could dispatch
//     to a non-producer override and over-release — that gate is what keeps
//     the fix conservative; see the (F) NO-ADMIT ORACLE shape in
//     object_temp_string_leak_interface_dispatch_3349_test.cpp).
bool Emitter::isUserMethodObjectStringReturnCall(const ast::Expr* init) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(init);
    if (!call || !call->callee) return false;
    auto* sym = ctx_.exprSymbol(*call->callee);
    auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
    if (!ms) return false;
    if (ms->isOperator) return false;
    if (ctx_.isImported(ms)) return false;
    // Fast path: the #2879 direct-Object shape (concrete-method call).
    if (objectStringReturnMethods_.count(ms)) return true;

    // fix #3349: walk the receiver's static type to the concrete MethodSymbol.
    // Both the class-typed and interface-typed receivers feed through this
    // single indirection — `findMethodByName` resolves a class hierarchy
    // member, the interface arm resolves the implementer enumeration.
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || !ma->target) return false;
    const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::Named || !recvTy->declaration)
        return false;
    if (recvTy->declaration->kind == ast::TypeDeclKind::Class) {
        // Receiver is statically a class — findMethodByName walks the class
        // hierarchy for the override (or the method itself, when not
        // overridden). Admit iff THAT concrete MethodSymbol is in
        // objectStringReturnMethods_ — the producer classification is per-
        // concrete-method, not per-interface-method, so the (E) OVER-RELEASE
        // ORACLE (a method returning a stored field) is naturally excluded.
        if (auto* concrete = witnesses_->findMethodByName(recvTy->declaration, ms->name))
            return objectStringReturnMethods_.count(concrete) != 0;
        return false;
    }
    if (recvTy->declaration->kind == ast::TypeDeclKind::Interface) {
        // Receiver is statically an interface — enumerate LOCALLY-COMPILED
        // implementer classes (skipping imported ones — their bodies do not
        // run THIS module's collectObjectStringReturnMethods). The
        // "single-implementor gate": admit ONLY when EXACTLY ONE such
        // implementer exists in the entire program AND that one is a
        // producer (its method is in objectStringReturnMethods_). Multi-
        // implementor interfaces could dispatch to a non-producer override
        // and over-release, so we leave that case deliberately un-admitted
        // — even if one of the multiple is a producer. Counting the TOTAL
        // implementers (rather than just producer-implementers) is the
        // conservative direction: with one implementer, dispatch always
        // reaches that one; with two or more, dispatch could land on any.
        int total = 0;
        sema::MethodSymbol* admit = nullptr;
        for (const auto& symI : ctx_.symbols()) {
            auto* c = dynamic_cast<const sema::TypeSymbol*>(symI.get());
            if (!c || c->kind != ast::TypeDeclKind::Class) continue;
            if (ctx_.isImported(c)) continue;
            std::vector<const sema::TypeSymbol*> supers;
            collectTypeAndBases(c, supers);
            bool implIface = false;
            for (auto* s2 : supers)
                if (s2 == recvTy->declaration) { implIface = true; break; }
            if (!implIface) continue;
            total++;
            if (auto* concrete = witnesses_->findMethodByName(c, ms->name))
                if (objectStringReturnMethods_.count(concrete)) admit = concrete;
        }
        return total == 1 && admit != nullptr;
    }
    return false;
}


// fix #8214 (§28.9 / §4.6 / §8.6, v0.355): collect the OBJECT-STRING STORAGE
// fields: every Object/interface-typed instance field and auto-property of a
// class compiled in this module. A `:=` store of a STRING-typed source into
// one of them RETAINS the string (lowerObjectStringFieldStore), and the
// string-escape walk reads that store's right-hand side as a safe read, so the
// source keeps (and releases) its own +1 while the field holds another.
//
// narrow #8214 fix-forward: membership is NOT a claim that the field holds
// only strings, and nothing RELEASES on it. An earlier version admitted a
// field only when every store it could see carried a string and then released
// the field on overwrite and on disposal. That classification was not sound:
// it did not see a store inside a lambda body, a `??=` store, or a store made
// by another module into a public field, and a read such as `o := h.O` into
// an `Object` local that outlives `h` keeps an un-retained alias. Each of those
// turned the release into a string release of a class instance or a
// use-after-free. Retaining needs no classification (the SOURCE's static type
// says it is a string), so every such store retains and the field's +1 leaks.
// The slot type `Object` has no owner that could release it soundly until a
// runtime discriminator exists (#8215 / #5059).
// fix #8537 (§28.9 / §8.6, v0.357): a `string` leaving a method, lambda or
// block getter through an `Object`- or interface-typed RETURN.
//
// §28.9 makes a string's lifetime the runtime's: it must stay valid for as
// long as anything can still reach it. A `string`-typed return honours that
// by MINTING — the callee retains a borrowed value (a parameter, a field, a
// retained-and-released local) so the caller receives a reference of its
// own. The same value returned through `Object` (§8.6: a reference type is
// not boxed, so the result IS the string's pointer) minted nothing: the
// caller got a +0 alias of a string whose only references belonged to
// someone else, and stored it raw (an `Object` slot has no runtime
// discriminator to retain through). `h.O := Conv.F(x);` then dangled as soon
// as `x`'s scope-end release ran — the heap-use-after-free of #8537, in the
// block-bodied, expression-bodied, virtual and lambda spellings alike, and
// for a field source as much as a parameter.
//
// So the `Object`/interface return takes the reference the `string` return
// takes, under the same two exclusions: a +1 PRODUCER's own reference
// transfers, and so does that of a local which owns one it will not release
// (`returnedStringLocalOwnsPlusOne`, plus its `Object`-typed twins below). The
// value qualifies when some layer under a run of `!` and pointer-preserving
// `as` is STATICALLY `string`; an `Object`-typed value with no such layer may
// be a class instance and is left alone.
//
// The caller of an `Object`-returning method cannot release the result (it
// does not know it is a string), so this reference is never dropped: the
// trade is the bounded leak for the dangling read, as #8214 and #8307 made it
// for the `Object` field store.
void Emitter::mintObjectReturnStringRef(llvm::Value* v, const ast::Expr* value,
                                        const sema::TypeRef* declRet) {
                                            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!v || !value || !v->getType()->isPointerTy()) return;
    if (!isObjectOrInterfaceTarget(declRet)) return;
    auto isStr = [](const sema::TypeRef* t) {
        return t && t->kind == sema::TypeRef::Kind::Primitive &&
               t->primitive == sema::PrimitiveType::String;
    };
    const ast::Expr* e = value;
    bool stringLayer = false;
    for (;;) {
        if (!e) return;
        if (isStr(ctx_.exprType(*e))) stringLayer = true;
        if (isPlusOneStringProducer(e)) return;  // its own +1 transfers
        if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            e = pb->operand.get();
            continue;
        }
        auto* tt = dynamic_cast<const ast::TypeTestExpr*>(e);
        if (!tt || tt->op != "as" || !tt->testType || !tt->operand) break;
        const sema::TypeRef* asTy = ctx_.resolvedType(*tt->testType);
        if (!isStr(asTy) && !isObjectOrInterfaceTarget(asTy)) break;
        e = tt->operand.get();
    }
    if (!stringLayer) return;
    if (returnedStringLocalOwnsPlusOne(e)) return;
    // The `Object`-typed locals that own a reference the return transfers:
    // a string-aliased slot retained at bind and not released at scope end
    // (#2900), and a +1-producer-initialized local the escape walk left
    // unreleased (`returnedStringLocalOwnsPlusOne` answers only for a
    // `string`-typed one).
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
        auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
        if (loc && loc->decl) {
            const void* declNode = static_cast<const void*>(loc->decl);
            if (currentFn_ == objectStringReleaseEligibleFn_ &&
                objectStringBorrowAll_.count(declNode) &&
                !objectStringReleaseEligible_.count(declNode))
                return;
            // fix #10773 (§28.9 / §8.6, v0.361): the +1-PRODUCER-initialized
            // local the escape walk left UNRELEASED. The exclusion reads that
            // set as "the return TRANSFERS its +1, so no mint is needed" — but
            // the walk's verdict is not the last word on whether the local's
            // reference is dropped at scope end. The three RETURNED-BY-NAME
            // arms (fix #9727 `capturedStringReturnedOwned`, #9754
            // `capturedStringReturnedEscaping`, #9772
            // `capturedStringCellOwned`) arm a scope-end release for
            // such a local ANYWAY — the #9754 entry slot, the #9727 deferred
            // content release, the #9772 slot release — and every one of them
            // makes `returnedStringLocalOwnsPlusOne` answer FALSE (the
            // reference is released, not transferred), so the `string`-typed
            // return of the same local MINTS (mint + release = balanced).
            //
            // Without this the `Object`-typed return of that local minted
            // NOTHING while the callee's scope-end release still fired: the
            // callee freed the very string it handed back, and the caller's
            // `Object` dangled — the heap-use-after-free of #10773
            // (`static method Mk(i: int): Object  var s := i.ToString() + "x";
            // return s;`), which the `string`-typed twin of the same body
            // does not have.
            //
            // The three exclusions are the arms that DO arm a release; a local
            // none of them covers keeps the transfer the block above reads.
            if (currentFn_ == stringReleaseEligibleFn_ &&
                stringLocalCandidates_.count(declNode) &&
                !stringBorrowAll_.count(declNode) &&
                !stringReleaseEligible_.count(declNode) &&
                !capturedStringReturnedOwned(declNode) &&
                !capturedStringReturnedEscaping(declNode) &&
                !capturedStringCellOwned(declNode)) {
                LocalDeclInitView view = localDeclInitView(loc->decl);
                if (view.init && !view.isUsing &&
                    isPlusOneStringProducer(view.init))
                    return;
            }
        }
    }
    refs_->emitStringRetain(v);
}

// fix #8214 (§28.9 / §4.6 / §8.6, v0.355): store `newVal` (a string) into the
// class Object/interface field at `fieldAddr`, giving the field an INDEPENDENT
// +1. A +1 producer is TRANSFERRED (no retain — its single reference becomes the
// field's); anything else is RETAINED via bz_string_retain (the field's count
// is independent of the source's, so the source's own scope-end release still
// balances — the string-escape walk's #8214 relaxation keeps that release
// armed).
//
// The displaced old value is NOT released, and the owner's disposer does not
// release the field either (narrow #8214 fix-forward): the field's +1 LEAKS.
// Nothing proves the slot holds only strings (collectObjectStringStorageFields
// says why), so no release may be keyed on the field. Retaining is sound per
// STORE: the source's static type is a string.
bool Emitter::lowerObjectStringFieldStore(const ast::Expr& target,
                                           llvm::Value* fieldAddr,
                                           llvm::Value* newVal,
                                           const ast::Expr* valueExpr) {
                                               LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!isObjectStringFieldLvalue(target, valueExpr)) return false;
    if (!fieldAddr || !newVal) return false;
    if (!newVal->getType()->isPointerTy()) return false;
    // A +1 producer is TRANSFERRED (no retain — its single reference becomes
    // the field's); anything else is RETAINED. `x as Object` carries the
    // OPERAND's value (§17.4: the result is a borrow of `x`), so a +1
    // producer OPERAND transfers its reference through the conversion — the
    // conversion's own result type (`Object`) says nothing about the value.
    bool producer = isPlusOneStringProducer(valueExpr);
    if (!producer) {
        if (auto* tt = dynamic_cast<const ast::TypeTestExpr*>(valueExpr)) {
            if (tt->op == "as" && tt->operand)
                producer = isPlusOneStringProducer(tt->operand.get());
        }
    }
    if (!producer) refs_->emitStringRetain(newVal);
    // fix #8215 (§28.9, v0.357): a dynamic box-storage field's displaced value
    // may be a box this field owns; release it (guarded by the run-time box
    // test -- a displaced string or class instance is left alone).
    sema::Symbol* dynSym = ctx_.exprSymbol(target);
    // fix #10254 (§28.9, v0.361): a kept dynamic function-value field holds
    // its own reference to every function value it holds, so the one a
    // string displaces is given back (run-time fnval test, as the
    // type-parameter string arm in lowerStmt does).
    const bool dynBox = isDynBoxStorageMember(dynSym);
    const bool dynFnval = isDynFnvalStorageMember(dynSym);
    llvm::Value* dynOld =
        (dynBox || dynFnval)
            ? builder_.CreateLoad(ptrTy(), fieldAddr, "dynbox.str.old")
            : nullptr;
    builder_.CreateStore(newVal, fieldAddr);
    if (dynBox) emitObjectSlotBoxOp(dynOld, /*retain=*/false);
    if (dynFnval) emitObjectSlotFnvalOp(dynOld, /*retain=*/false);
    // narrow #8214 fix-forward: the DISPLACED value is NOT released. It may
    // be a class instance, a box or a function value stored by a lambda body,
    // a `??=`, or another module, and a string release of it corrupts the
    // heap. Leaving it unreleased is the pre-#8214 behaviour for the slot: a
    // leak, never a use-after-free.
    return true;
}

// fix-forward #9061 (§28.9, v0.359): the RETURN of a minting method (see
// collectDynFnvalReadSides) gives its caller a reference of its own: a kept
// field's value is retained (on the run-time function-value test, so a class
// instance, a string or a box returned from the same field is left alone); a
// minting call's reference transfers; `null` carries nothing. Only the
// method's OWN body mints: a `return` in a lambda lowered inside it belongs
// to the lambda.
void Emitter::mintDynFnvalReturnRef(const ManagedValue& mv,
                                    const ast::Expr* value) {
    llvm::Value* v = mv.value();
    if (!v || !value || !v->getType()->isPointerTy()) return;
    auto it = currentMethod_ ? methodFns_.find(currentMethod_)
                             : methodFns_.end();
    if (it == methodFns_.end() || it->second != currentFn_ ||
        !fnvalMintMethods_.count(currentMethod_)) {
        // §28.9 (v0.361): any other method's `Object` return is a named
        // `Object` slot (see keepFnValueAtObjectSlot).
        if (currentReturnTypeNode_)
            keepFnValueAtObjectReturn(
                mv, ctx_.resolvedType(*currentReturnTypeNode_), value);
        return;
    }
    if (dynamic_cast<const ast::NullLiteralExpr*>(value)) return;
    if (isDynFnvalMintCall(value)) return;  // its reference transfers
    // #9543 lane C (§28.9, v0.361): a lambda literal boxed at the `Object`
    // return carries its formation's +1, which no scope-end release of the
    // callee sees: it transfers. Every other function-typed value retains
    // (a borrow; a +1 the callee kept would leak, never dangle).
    if (dynamic_cast<const ast::LambdaExpr*>(expr_queries::peelPostfixBang(value))) return;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return;
    emitObjectSlotFnvalOp(v, /*retain=*/true);
}


// #9543 lane C (§28.9 / §8.1, v0.361): S20, a FUNCTION value bound to an
// `Object` local (`var o: Object := h.cb;`). The binding stores the value's
// object view and takes no reference, so a borrowed value dangled once its
// holder died (`(o as Fn)!()` after `h`'s scope end) and a lambda literal's
// formation +1 was never released. When every use of `o` is one the
// reference need not outlive (dynFnvalMintPinSafe: an inspection, a callee
// cast, a store into a kept field whose store retains, a rebinding of `o`),
// the local's value gets a reference of its own held in a scope-end pin: the
// value is retained (a lambda literal is left to the closure-local release
// the escape walk already arms for it). The pin slot is separate from `o`'s, so a rebinding does not
// change what it releases. Any other use leaves the base behaviour.
bool Emitter::armObjectFnvalLocalPin(const ast::LocalDecl* ld,
                                     const ast::Type* declTypeNode,
                                     const ast::Expr* init, llvm::Value* v) {
    if (!ld || !init || !v || !v->getType()->isPointerTy()) return false;
    if (ld->isUsing || ld->isBindAtomClause || !declTypeNode) return false;
    const sema::TypeRef* declType = ctx_.resolvedType(*declTypeNode);
    if (!declType || declType->kind != sema::TypeRef::Kind::Primitive ||
        declType->primitive != sema::PrimitiveType::Object)
        return false;
    const sema::TypeRef* it = ctx_.exprType(*init);
    if (!it || it->kind != sema::TypeRef::Kind::Function) return false;
    if (!currentFn_ || disposeStack_.empty() || smStateStruct_ ||
        emittingDisposerBody_ || !currentMethod_)
        return false;
    auto mf = methodFns_.find(currentMethod_);
    if (mf == methodFns_.end() || mf->second != currentFn_) return false;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return false;
    // A lambda literal's formation +1 is the closure-local discipline's
    // (the escape walk arms the local's own scope-end release when it does
    // not escape): adopting it here as well would release it twice.
    if (dynamic_cast<const ast::LambdaExpr*>(init)) return false;
    if (!dynFnvalMintPinSafe(ld)) return false;
    emitObjectSlotFnvalOp(v, /*retain=*/true);
    llvm::AllocaInst* pin = allocCleanupSlot();
    builder_.CreateStore(v, pin);
    Disposal d{pin, nullptr};
    d.objectFnvalRelease = true;
    disposeStack_.back().push_back(d);
    return true;
}

// fix-forward #9061 (§28.9, v0.359): the MINT PIN. `var g := h.Get()` over a
// minting method binds a value that carries its own reference
// (mintDynFnvalReturnRef); the pin holds that reference in a hidden entry-
// block slot and releases it at the local's scope end, on the normal and the
// unwind path alike (the #8444 box-borrow pin's mechanism). No retain here:
// the mint IS the reference. An unpinnable local (dynFnvalMintPinSafe)
// leaves it unreleased -- the bounded leak.
void Emitter::armDynFnvalMintPin(const ast::LocalDecl* ld,
                                 const ast::Expr* init, llvm::Value* v) {
    if (fnvalMintMethods_.empty() || !ld || !init || !v) return;
    if (!v->getType()->isPointerTy()) return;
    if (ld->isUsing || ld->isBindAtomClause) return;
    if (!currentFn_ || disposeStack_.empty() || smStateStruct_ ||
        emittingDisposerBody_ || !currentMethod_)
        return;
    auto it = methodFns_.find(currentMethod_);
    if (it == methodFns_.end() || it->second != currentFn_) return;
    if (!isDynFnvalMintCall(init)) return;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return;
    if (!dynFnvalMintPinSafe(ld)) return;
    llvm::AllocaInst* pin = allocCleanupSlot();
    builder_.CreateStore(v, pin);
    Disposal d{pin, nullptr};
    d.objectFnvalRelease = true;
    disposeStack_.back().push_back(d);
}

// fix #10254 (§28.9 / §8.1, v0.361): arm the pin the read side admitted
// (fieldReadPinLocals_, by objectFieldReadPinSafeIn) -- retain the bound value
// when it is a function value (a run-time test; a class instance, string or
// box is left alone), hold it in a hidden entry-block slot, release it at the
// local's scope end on the normal and the unwind path alike. The field stays
// a counted slot on that reference, so where this frame has no scope-end list
// to put the pin in, the retain is still taken: a bounded leak, never a
// release under a live reader.
bool Emitter::armObjectFieldReadPin(const ast::LocalDecl* ld,
                                    const ast::Expr* init, llvm::Value* v) {
    if (!ld || !init || !v || !v->getType()->isPointerTy()) return false;
    if (ld->initializer.get() != init || !fieldReadPinLocals_.count(ld))
        return false;
    const sema::Symbol* fs = ctx_.exprSymbol(*init);
    if (!fs || !isDynFnvalStorageMember(fs)) return false;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return false;
    emitObjectSlotFnvalOp(v, /*retain=*/true);
    if (!currentFn_ || disposeStack_.empty() || smStateStruct_ ||
        emittingDisposerBody_)
        return true;
    llvm::AllocaInst* pin = allocCleanupSlot();
    builder_.CreateStore(v, pin);
    Disposal d{pin, nullptr};
    d.objectFnvalRelease = true;
    disposeStack_.back().push_back(d);
    return true;
}

// #10546 (§28.9 / §28.11, v0.361): a local bound from a READ of a paired
// collection's `Object`-typed element slot (`var o := st.Pop();`,
// `var o := a[0];`) is a COUNTED slot: it takes a reference of its own on a
// function-value occupant (a run-time test, so a class instance, a string or
// a box is left alone) and releases it at its scope end (the pin, the #9061
// mechanism). The slot's own reference may then go back while the reader
// still holds the value (§28.11's *reference out*).
//
// The retain goes through the RUNTIME's occupant test
// (`bz_obj_fnval_retain`), not the inline one (`emitObjectSlotFnvalOp`): the
// read's confirmation (`confirmFnSlotReadTaken`) must see the reader's own
// retain through the read it confirms, so that the slot's reference goes back
// by the rule (`bz_seq_objfn_let_go`) instead of as a lent one.
//
// Only a local every use of which keeps nothing past its scope qualifies
// (`dynFnvalMintPinSafe`); a local that may carry the value past its scope
// keeps the base behaviour (the bounded leak, never a release under a live
// reader).
bool Emitter::armObjectCollReadPin(const ast::LocalDecl* ld,
                                   const ast::Expr* init, llvm::Value* v) {
    if (!ld || !init || !v || !v->getType()->isPointerTy()) return false;
    if (ld->isUsing || ld->isBindAtomClause) return false;
    if (ld->initializer.get() != init) return false;
    // The local's type: `Object` (the read's own type — the element slot's).
    const sema::TypeRef* it = ctx_.exprType(*init);
    if (!it || it->kind != sema::TypeRef::Kind::Primitive ||
        it->primitive != sema::PrimitiveType::Object || it->nullable)
        return false;
    if (!isObjPairedCollElementRead(init)) return false;
    if (!currentFn_ || disposeStack_.empty() || smStateStruct_ ||
        emittingDisposerBody_ || !currentMethod_)
        return false;
    auto mf = methodFns_.find(currentMethod_);
    if (mf == methodFns_.end() || mf->second != currentFn_) return false;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return false;
    if (!dynFnvalMintPinSafe(ld)) return false;
    // The reader's own reference (occupant-tested, through the runtime).
    builder_.CreateCall(
        runtime_.declare("bz_obj_fnval_retain", llvm::Type::getVoidTy(llvm_),
                         {ptrTy()}),
        {v});
    // The read the value came from: the slot's reference goes back by the rule
    // now that the reader holds one of its own.
    if (!confirmSeqFnTakeOut(v)) confirmFnSlotReadTaken(v);
    // The pin: the scope-end release (on the normal and the unwind path).
    llvm::AllocaInst* pin = allocCleanupSlot();
    builder_.CreateStore(v, pin);
    Disposal d{pin, nullptr};
    d.objectFnvalRelease = true;
    disposeStack_.back().push_back(d);
    return true;
}

void Emitter::pinExprValue(const ast::Expr* e, llvm::Value* v) {
    PinnedValue p;
    p.v = v;
    if (v && lastManaged_ && lastManaged_->value() == v &&
        lastManaged_->kind() == RcKind::Closure)
        p.mv = lastManaged_;
    exprValueOverride_[e] = p;
}

bool Emitter::isBoxStorageMember(const sema::Symbol* m) {
    return boxStorageFields_.count(static_cast<const void*>(m)) != 0;
}

bool Emitter::isDynBoxStorageMember(const sema::Symbol* m) {
    return m &&
           dynBoxStorageFields_.count(static_cast<const void*>(m)) != 0;
}

bool Emitter::isDynFnvalStorageMember(const sema::Symbol* m) {
    return m &&
           dynFnvalStorageFields_.count(static_cast<const void*>(m)) != 0;
}

bool Emitter::isObjectStringStorageMember(const sema::Symbol* m) {
    return objectStringStorageFields_.count(static_cast<const void*>(m)) != 0;
}

// ---- fix #6288 (§37.8, §9.7, v0.387): the holders of a record value ----

const sema::TypeRef* Emitter::stringAggregateTy(const sema::TypeRef* ty,
                                                llvm::Type* llTy) {
    if (!ty || !llTy || !llTy->isStructTy() || emittingGenericTemplateBody_)
        return nullptr;
    const sema::TypeRef* t = types_->substitute(ty, subst_.semaTypes());
    if (!t || lowerTypeRef(t) != llTy) return nullptr;
    const ComponentPlan plan = componentPlanOf(t);
    const bool record =
        plan.shape == PlanShape::Record || plan.shape == PlanShape::DictEntry;
    return record && plan.everyString ? t : nullptr;
}

void Emitter::emitAggregateStrings(llvm::Value* addr, const sema::TypeRef* ty,
                                   LeafOp op) {
    emitPlanLeaves(addr, componentPlanOf(ty), RcKind::Aggregate, op,
                   LeafReach::EveryString);
}

llvm::AllocaInst* Emitter::holdAggregateStrings(llvm::Value* v,
                                                const sema::TypeRef* ty) {
    llvm::AllocaInst* slot = entryAlloca(v->getType());
    // As `allocCleanupSlot`: a release can be reached without the store.
    if (!smStateStruct_ || !smSelf_) zeroInitEntrySlot(slot);
    if (smStateStruct_) keepSlotInFrame(slot);
    builder_.CreateStore(v, slot);
    emitAggregateStrings(slot, ty, LeafOp::Retain);
    return slot;
}

const sema::TypeRef* Emitter::returnedAggregateTy() {
    if (!currentFn_) return nullptr;
    if (asyncResumeFn_ && currentFn_ == asyncResumeFn_)
        return stringAggregateTy(asyncResultSemaType_, asyncResultTy_);
    llvm::Type* retTy = currentFn_->getReturnType();
    if (!retTy->isStructTy()) return nullptr;
    if (const ast::Type* node = returnReprTypeNode())
        if (const sema::TypeRef* t =
                stringAggregateTy(ctx_.resolvedType(*node), retTy))
            return t;
    return stringAggregateTy(currentLambdaReturnSemaTy_, retTy);
}

AggregateHold Emitter::holdReturnedAggregate(llvm::Value* v) {
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!v || !bb || terminatorOrNull(bb)) return {};
    const sema::TypeRef* ty = returnedAggregateTy();
    if (!ty || v->getType() != lowerTypeRef(ty)) return {};
    return {holdAggregateStrings(v, ty), ty, currentFn_};
}

void Emitter::passReturnedAggregate(const AggregateHold& held) {
    if (!held.slot || !held.type || terminatorOrNull(builder_.GetInsertBlock()))
        return;
    // More than one `await` can read the result of a task, so it is counted.
    emitAggregateStrings(held.slot, held.type,
                         asyncResumeFn_ && currentFn_ == asyncResumeFn_
                             ? LeafOp::Keep
                             : LeafOp::Pass);
}

void Emitter::claimAggregateResult(ResultReadClaims& claims,
                                   const ast::Expr* e) {
    if (!e) return;
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
        claimAggregateResult(claims, c->thenValue.get());
        claimAggregateResult(claims, c->elseValue.get());
    } else if (auto* b = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
        claimAggregateResult(claims, b->operand.get());
    } else if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e);
               b && b->op == "??") {
        claimAggregateResult(claims, b->left.get());
        claimAggregateResult(claims, b->right.get());
    } else {
        claims.add(e);
    }
}

void Emitter::settleAggregateResult(llvm::Value* v, const sema::TypeRef* ty) {
    if (!v || !ty) return;
    const sema::TypeRef* t = stringAggregateTy(ty, v->getType());
    if (!t) return;
    llvm::Function* savedFn = std::exchange(
        currentFn_, builder_.GetInsertBlock()->getParent());
    llvm::AllocaInst* slot = entryAlloca(v->getType());
    builder_.CreateStore(v, slot);
    emitAggregateStrings(slot, t, LeafOp::Settle);
    currentFn_ = savedFn;
}

void Emitter::receiveAggregateResult(const ast::Expr& e, llvm::Value* v) {
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!v || !v->getType()->isStructTy() || !bb || terminatorOrNull(bb))
        return;
    // Only a call of a user body gives a floating string. A read of a variable,
    // a field or an element does not.
    const sema::Symbol* sym = ctx_.exprSymbol(e);
    const bool body =
        dynamic_cast<const ast::CallExpr*>(&e) ||
        dynamic_cast<const ast::NullCondCallExpr*>(&e) ||
        dynamic_cast<const ast::NullCondMemberExpr*>(&e) ||
        dynamic_cast<const sema::PropertySymbol*>(sym) ||
        ((dynamic_cast<const ast::BinaryExpr*>(&e) ||
          dynamic_cast<const ast::UnaryExpr*>(&e)) &&
         sema::userOperatorSymbol(ctx_, &e)) ||
        (dynamic_cast<const ast::IndexExpr*>(&e) && sym);
    if (!body || aggregateResultHeld_.count(&e)) return;
    const sema::TypeRef* ty = stringAggregateTy(ctx_.exprType(e), v->getType());
    if (!ty) return;
    if (disposeStack_.empty() || emittingDisposerBody_)
        return settleAggregateResult(v, ty);
    // Held to the end of the full expression. A value that is only read is
    // then given back; one that is passed on may be kept by a place that does
    // not count, so a string that no place has counted by then stays.
    llvm::AllocaInst* slot = holdAggregateStrings(v, ty);
    Disposal d{slot, nullptr};
    d.heldAggregate = true;
    d.heldAggregateEnd =
        k8ResultReadCalls_.count(&e) ? LeafOp::Release : LeafOp::Keep;
    d.clsRef = ty;
    disposeStack_.back().push_back(d);
    K8RecvTemp t{slot, currentFn_};
    t.heldAggregate = ty;
    t.heldAggregateEnd = d.heldAggregateEnd;
    k8RecvTemps_.push_back(t);
}

bool Emitter::localCanHoldAggregate(const ast::Node* decl) {
    // A local that is proven the only owner of a fresh value
    // (`recordStringFields`) gives back the value's own references.
    return decl && currentFn_ && !disposeStack_.empty() &&
           !(currentFn_ == recordCallResultReleaseEligibleFn_ &&
             recordCallResultReleaseEligible_.count(
                 static_cast<const void*>(decl)));
}

void Emitter::holdLocalAggregate(const ast::Node* decl, const sema::TypeRef* ty,
                                 llvm::Value* v) {
    llvm::Type* llTy = v ? v->getType() : ty ? lowerTypeRef(ty) : nullptr;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!localCanHoldAggregate(decl) || !bb || terminatorOrNull(bb)) return;
    const sema::TypeRef* t = stringAggregateTy(ty, llTy);
    if (!t) return;
    llvm::AllocaInst* slot = holdAggregateStrings(
        v ? v : llvm::Constant::getNullValue(llTy), t);
    aggregateHolds_[decl] = AggregateHold{slot, t, currentFn_};
    Disposal d{slot, nullptr};
    d.heldAggregate = true;
    d.clsRef = t;
    disposeStack_.back().push_back(d);
}

AggregateHold* Emitter::aggregateHoldOf(const ast::Expr& target) {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(&target);
    auto* local = id ? dynamic_cast<const sema::LocalSymbol*>(
                           ctx_.exprSymbol(*id))
                     : nullptr;
    auto it = local ? aggregateHolds_.find(local->decl) : aggregateHolds_.end();
    return it != aggregateHolds_.end() && it->second.fn == currentFn_
               ? &it->second
               : nullptr;
}

void Emitter::rebindLocalAggregate(AggregateHold& hold, llvm::Value* v) {
    if (!v || v->getType() != hold.slot->getAllocatedType()) return;
    // The new value may hold the strings of the old one: take, then give back.
    llvm::AllocaInst* taken = entryAlloca(v->getType());
    builder_.CreateStore(v, taken);
    emitAggregateStrings(taken, hold.type, LeafOp::Retain);
    emitAggregateStrings(hold.slot, hold.type, LeafOp::Release);
    builder_.CreateStore(builder_.CreateLoad(v->getType(), taken), hold.slot);
}

}  // namespace bezel::codegen
