// Emitter: local declarations and the disposal a local owes at scope exit.
// Belongs here: lowerLocalDecl, the register...Disposal and unwindOwned... methods,
// using-variables, and building a local from a collection literal.

#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/OwningReturnFaces.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/ExprQueries.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "sema/GenericParams.hpp"  // fix #3143: the ONE both-sources generic-param walk (§14.1/§12.9/§2.5)
#include "sema/BuiltinTaskFamily.hpp"  // fix #11467 (§2.3 / §2.7 rule 2, v0.377) — builtinTaskFamilyHeadName: the ONE built-in Task-family predicate, shared with sema

#include "common/DisposalKind.hpp"   // §28.9/§28.12: the shared disposal anchor
#include "common/OwnershipFacts.hpp"  // #1414 stage 4: shared ownership-facts core

namespace bezel::codegen {

// #383 / §28: forward declaration — defined later in this file. A reference
// TypeRef carrying a vtable (a Named class/interface). Used by the §28.3
// unwind-disposal eligibility helpers above its definition.
static bool isClassOrInterfaceRef(const sema::TypeRef* rt);

// fix #10748 (§15.4 / §7.7, v0.361): supply the CONTEXTUAL target type of a
// COLLECTION LITERAL that is the RIGHT operand of a DEGENERATE `??` — the
// `null ?? [1, 2, 3]` shape.
//
// §15.4: "A collection literal has no standalone type. It is well-typed only
// in a context that provides the target type: a type annotation, or the
// parameter type of a method call." §7.7: the degenerate join's result type
// is the RIGHT operand's type — and a collection literal has none of its own,
// so the CONTEXT supplies it.
//
// The type is supplied ON THE LITERAL's own type — the channel §15.4 already
// uses for a lambda's collection-literal body (the sema propagates the
// lambda's target return type onto the literal's exprType) — so the shared
// "materialize this literal against this target type" helper
// (`lowerReturnCollectionLiteral`, reached through `lowerCoalesce`'s
// degenerate arm) builds the SAME collection the direct-literal initializer
// builds, against the SAME target type.
//
// The DEGENERATE join is the shape whose LEFT arm is statically null: the
// left is never null, so the join has exactly one reachable arm and the
// result IS the right operand's value (§7.7's typing, and #9575's degenerate
// path). A `??` whose left arm is a VALUE keeps its own target type — the
// left operand's type `T` (§7.7) — and is NOT this shape.
void supplyCoalesceCollectionLiteralTarget(sema::SemaContext& ctx,
                                           const ast::Expr* expr,
                                           sema::TypeRef* targetTy) {
    if (!targetTy) return;
    auto* cl = expr_queries::degenerateCoalesceCollectionLiteral(expr);
    if (!cl) return;
    ctx.setExprType(cl, targetTy);
}

void Emitter::lowerLocalDecl(const ast::Node* declNode, const ast::Expr* init,
                    const ast::Type* declType) {
                        LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
                        LegacyOwnership legacyBox(*this, RcKind::Box);  // #9543 P0.4
    // §27.5 / §28.9 (#969): record this local's block-nesting depth so the
    // boxedCellFree registration can tell whether a captured local lives in an
    // enclosing scope (and must not have its capture cell freed at an inner
    // lambda's scope). disposeStack_ already holds this local's scope.
    if (declNode && !disposeStack_.empty())
        recordDeclScopeDepth(declNode);  // fix #4523
    // §15.1 / §16: collection literal `[e1, e2, …]` used as an inline-array
    // initializer.  lowerExpr returns null for CollectionLiteralExpr (not a
    // general expression), so handle it here where we have the slot.
    if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(init)) {
        // #465 / §15.4: a collection literal whose declared target is a HEAP
        // collection (`Array<T>` / `OwningArray<T>` / Stack / Queue, §15.2) must
        // materialize a real heap object — NOT the inline-array flat store below.
        // The inline path emits a 2-index GEP into `arrTy`, but a heap collection
        // lowers `arrTy` to a bare `ptr` (a pointer to the runtime bz_array_t),
        // so that GEP is malformed IR ("Invalid indices for GEP pointer type")
        // and the verifier aborts. Materialize via the runtime instead (same
        // bz_array_alloc + bz_array_add the `new`/`.Add` paths use) and store the
        // resulting pointer. Handles the empty literal `[]` too (§15.4: admitted
        // for every collection target — an empty heap array of Count 0).
        if (!cl->isDict && declType) {
            if (const sema::TypeRef* collTy = ctx_.resolvedType(*declType)) {
                if (llvm::Value* arr =
                        materializeHeapCollectionLiteral(cl, collTy)) {
                    llvm::AllocaInst* slot = entryAlloca(ptrTy());
                    locals_[declNode] = slot;
                    // §30.2 (#2132): a heap collection built from a `[...]`
                    // LITERAL and held across an `await` must round-trip through
                    // the async frame — this early-return path bypasses the
                    // general slot path's smAllocaToField_ registration, so wire
                    // it here or the slot is never spilled/restored (garbage
                    // pointer on resume → SEGV on read / leak on scope-end drop).
                    mapSuspendLocalSlot(declNode, slot);
                    builder_.CreateStore(arr, slot);
                    // fix #9460 (§28.3's consume table K3.1 / §28.3.4's
                    // owned-local-read row / §15.4 / §28.11, v0.360): the
                    // OWNING slot CONSUMED an UNMARKED read of a named owned
                    // binding — the ownership pass recorded the consume
                    // (`CollectionLiteralExpr::elementsConsumed`), so the
                    // binding's slot is nulled here: its own scope-end free
                    // then finds a null slot and disposes nothing, and the
                    // collection's cascade frees the element exactly once.
                    nullOwningLiteralConsumedSlots(cl);
                    // #1871 / §28.9 / §28.11: reclaim the backing of an eligible
                    // borrowing-`Array<T>` LITERAL local at scope end
                    // (bz_array_free(backing, null)). `Array<T>` is trivial-dispose
                    // (no-op Dispose) but its backing storage is "reclaimed with the
                    // instance" (§28.9/§28.11) — here a compiler-emitted scope-end
                    // free. This literal path early-returns, bypassing the shared
                    // #1003 reclaim block at the end of lowerLocalDecl, so register
                    // it directly. Gated on borrowingArrayFreeEligible_
                    // (collectBorrowingArrayFreeEligible proved the local never
                    // escapes AND its element policy is backing-only — a null
                    // per-element disposer), so the free is exactly-once (no UAF, no
                    // double-free). OwningArray/Stack/Queue literals are NOT in the
                    // set (only name-head "Array" with a null element disposer is
                    // collected), so their owned disposal path is untouched.
                    if (currentFn_ == borrowingArrayFreeEligibleFn_ &&
                        borrowingArrayFreeEligible_.count(
                            static_cast<const void*>(declNode)) &&
                        !disposeStack_.empty()) {
                        Disposal d{slot, nullptr};
                        d.collection = true;  // per-element disposer null
                        // fix #2660 / §15.4: `var xs: Array<Array<int>> :=
                        // [[1,2],[3]]` — the root's free above reclaims only the
                        // outer bz_array_t; install the interior-node free when
                        // (and only when) the tree is a proven aggregate.
                        if (llvm::Function* nodeFree =
                                literalTreeNodeDisposerFor(declNode, collTy))
                            d.collectionElemDisposer = nodeFree;
                        // fix #2791 / §8.6 / §15.4 (v0.240): the literal's elements
                        // are all §8.6 boxes (the #2771 `boxForTarget` minted them)
                        // when the declared element type is Object/interface AND
                        // every element source is a boxable value type. The header
                        // disposer was stamped by materializeHeapCollectionLiteral
                        // above; mirror it here so the scope-end bz_array_free call
                        // actually invokes it (the default null disposer for a
                        // ClassBorrow element policy would leave the boxes leaked —
                        // exactly 24 B/element under LSan). Set BEFORE the
                        // literalTreeNodeDisposerFor branch above only when the
                        // literal isn't a tree aggregate, so the two never collide.
                        if (!d.collectionElemDisposer) {
                            const sema::TypeRef* elt =
                                (!collTy->genericArgs.empty())
                                    ? collTy->genericArgs[0] : nullptr;
                            bool litAllBoxes =
                                elt && isObjectOrInterfaceTarget(elt) &&
                                !cl->elements.empty();
                            if (litAllBoxes) {
                                for (const auto& elPtr : cl->elements) {
                                    if (!elPtr) continue;
                                    const sema::TypeRef* srcTy =
                                        ctx_.exprType(*elPtr);
                                    if (!srcTy ||
                                        (!isBoxableValueType(srcTy) &&
                                         !isNullableValueTy(srcTy))) {
                                        litAllBoxes = false;
                                        break;
                                    }
                                }
                            }
                            if (litAllBoxes)
                                d.collectionElemDisposer = boxElementDisposerThunk();
                        }
                        // fix #5414 (§4.4 / §28.9 / §28.11, v0.315): a non-owning
                        // `Array<Rec>` literal (or Stack/Queue) whose element is a
                        // class/interface/Shared<T>/Weak<T> owns those elements and must
                        // dispose each at scope-end free. The class/interface disposer
                        // (elementDisposerThunk, which calls the vtable Dispose) is
                        // the same one OwningArray uses — the owning-family element
                        // policy gives the correct disposer for the non-owning case.
                        // Without this branch, d.collectionElemDisposer stays null and
                        // bz_array_free(arr, null) skips element disposal → every
                        // element leaks. The existing string-element branch below handles
                        // strings (RuntimeManaged, co-owned +1 release). The box-element
                        // branch above handles §8.6 box elements (boxElementDisposerThunk).
                        // fix #5173 / §28.11 (v0.315): GATED ON ALL-FRESH element
                        // sources. A literal element naming an existing holder is a
                        // borrow that holder still owns; a borrowing collection must
                        // not dispose it (slot table, borrow column: "elements
                        // untouched"). Without this gate the array becomes a second
                        // disposer and the two collide — s15_4_0007 SEGV'd.
                        if (!d.collectionElemDisposer) {
                            const sema::TypeRef* elt =
                                (!collTy->genericArgs.empty())
                                    ? collTy->genericArgs[0] : nullptr;
                            if (elt && elt->kind == sema::TypeRef::Kind::Named &&
                                elt->declaration &&
                                (elt->declaration->kind == ast::TypeDeclKind::Class) &&
                                expr_queries::collectionLiteralElementsAllFresh(cl)) {
                                d.collectionElemDisposer =
                                    elementPolicyFor(elt, /*owningFamily=*/true).disposerThunk;
                            }
                        }
                        // fix #2774 / §28.9 / §15.4 (v0.282): for an `Array<string>`
                        // literal, install stringElementReleaseThunk so the scope-
                        // end bz_array_free call releases each co-owned +1 the
                        // materializeHeapCollectionLiteral insert path retained
                        // (`litIsStrArr` → `emitStringRetain`). Without it the array
                        // backing reclaims only the bz_array_t + data buffer — the
                        // strings inside the slots would leak (and the backing
                        // itself was never reclaimed before this whole reclaim block
                        // was widened to admit string elements). Mirrors the
                        // materializer-path derivation at the end of lowerLocalDecl
                        // (~13983-13990). Non-string RuntimeManaged elements
                        // (closures) are still excluded by isBorrowingArrayLiteralLocal,
                        // so this branch only fires for strings.
                        // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): a
                        // `string?` element is the same §28.11 *runtime-managed
                        // reference* row as a `string` one (§3.6's *Nullable forms*
                        // rule reads the element category of `V?` as `V`,
                        // nullability stripped), so a literal-built
                        // `Array<string?>` co-owns a +1 per element exactly as
                        // `Array<string>` does. The `!nullable` gate was issue
                        // #9064 / #8485.
                        if (!d.collectionElemDisposer) {
                            const sema::TypeRef* elt =
                                (!collTy->genericArgs.empty())
                                    ? collTy->genericArgs[0] : nullptr;
                            // fix #9100 / §3.6 rule 2 / §14.1 / §28.11
                            // (v0.359): the release half of the pair (the
                            // literal's retain is the take half) — the ARRAY
                            // family's slot lifecycle is paired, so it reads
                            // the SUBSTITUTED element type; the other kinds
                            // keep the declaration-site reading (the STACK /
                            // QUEUE, issue #8453).
                            if (isStringElementSlotPaired(collTy, elt))
                                d.collectionElemDisposer = stringElementReleaseThunk();
                            // fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the
                            // FUNCTION-typed twin — a function element is the
                            // same §28.11 *runtime-managed reference* row (a
                            // shared-reference slot), so a literal-built
                            // `Array<() -> R>` co-owns a +1 per cell (the
                            // literal insert path's take) and the scope-end
                            // free gives one back per slot.
                            //
                            // The kind gate is the PAIRED one (`Array`) and the
                            // element type is read RESOLVED (§3.6 rule 2 /
                            // §14.1), so the take and the give-back agree.
                            else if (isFunctionElementSlotPaired(collTy, elt))
                                d.collectionElemDisposer =
                                    functionElementReleaseThunk();
                        }
                        // fix #5173 / §28.11: for a borrowing Array<T> with
                        // class/interface/Shared<T>/Weak<T> elements (whose owning-
                        // family policy has a non-null disposer thunk), set
                        // collArrayDynamicFree so the scope-end bz_array_free_dynamic
                        // call consults the ClassOwned header-disposer stamped by
                        // materializeHeapCollectionLiteral above. Without this, the
                        // class-element entries admitted by the #5173 isBorrowingArray-
                        // LiteralLocal change above would use the null-disposer path
                        // (collArrayDynamicFree=false, collectionElemDisposer=null)
                        // and the stamped header would never be consulted, leaving
                        // each class element leaked (measured: 3 × 56 B direct leaks
                        // at main for the three-element repro case).
                        // fix #5173 / §28.11 (v0.315): GATED ON ALL-FRESH element
                        // sources, same gate and same reason as the #5414 block
                        // above — a literal element naming an existing holder is a
                        // borrow that holder still owns, and consulting the stamped
                        // class disposer here would double-dispose it (s15_4_0007).
                        if (!d.collectionElemDisposer &&
                            expr_queries::collectionLiteralElementsAllFresh(cl)) {
                            const sema::TypeRef* el =
                                (!collTy->genericArgs.empty())
                                    ? collTy->genericArgs[0] : nullptr;
                            if (el && elementPolicyFor(el, /*owningFamily=*/true)
                                       .disposerThunk != nullptr)
                                d.collArrayDynamicFree = true;
                        }
                        disposeStack_.back().push_back(d);
                    }
                    // fix #5414 (§4.4 / §28.9 / §28.11, v0.315) FALLBACK: if the
                    // local was NOT added to borrowingArrayFreeEligible_ (the escape
                    // analysis excluded it for some reason), still register disposal
                    // for a non-owning Array/Stack/Queue of class/interface elements.
                    // The elements from a collection literal ARE fresh (no aliases), so
                    // this fallback is safe: no double-disposal risk, the literal's
                    // backing IS reclaimed (the emitDisposals map deduplicates by addr).
                    // Gated on: not already in borrowingArrayFreeEligible_, not a using
                    // var, collection literal, non-owning Array/Stack/Queue, class element.
                    // fix #5173 / §28.11 (v0.315): the "elements ARE fresh" premise
                    // holds only for a literal whose every source is a fresh producer.
                    // `[c]` names an existing holder, which still owns `c`; disposing
                    // it here as well double-disposes (s15_4_0007 SEGV'd). Same
                    // all-fresh gate as the #5414 block above.
                    if (!borrowingArrayFreeEligible_.count(static_cast<const void*>(declNode)) &&
                        !disposeStack_.empty()) {
                        auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(init);
                        if (cl && !cl->isDict &&
                            expr_queries::collectionLiteralElementsAllFresh(cl)) {
                            if (const sema::TypeRef* ct = ctx_.resolvedType(*declType)) {
                                std::string_view head =
                                    ct->astNode && ct->astNode->name &&
                                    !ct->astNode->name->parts.empty()
                                        ? ct->headName() : std::string_view{};
                                bool isNonOwningArr =
                                    (head == "Array" || head == "Stack" || head == "Queue") &&
                                    !common::isOwningPrefixedName(std::string(head));
                                if (isNonOwningArr && !ct->genericArgs.empty()) {
                                    const sema::TypeRef* elt = ct->genericArgs[0];
                                    if (elt && elt->kind == sema::TypeRef::Kind::Named &&
                                        elt->declaration &&
                                        (elt->declaration->kind == ast::TypeDeclKind::Class)) {
                                        auto slotIt = locals_.find(declNode);
                                        if (slotIt != locals_.end()) {
                                            Disposal fd{slotIt->second, nullptr};
                                            fd.collection = true;
                                            fd.collectionElemDisposer =
                                                elementPolicyFor(elt, /*owningFamily=*/true).disposerThunk;
                                            disposeStack_.back().push_back(fd);
                                        }
                                    }
                                }
                            }
                        }
                    }
                    // fix #2142 / §28.9 / §28.11 (v0.220): reclaim the backing of
                    // an eligible borrowing-`Set<T>` LITERAL local at scope end.
                    // materializeHeapCollectionLiteral dispatches Set/OwningSet to
                    // materializeHeapSetLiteral internally (a bz_dict_t*, NOT a
                    // bz_array_t*, so this is a SEPARATE eligibility set from the
                    // Array branch above — sharing its `d.collection = true` path
                    // would call the wrong runtime free and leak the dict struct +
                    // entries). Set<T> is a borrowing-family collection exactly
                    // like Array<T> (§28.9/#7052's table: trivial-dispose Dispose,
                    // backing "reclaimed with the instance"), so the same implicit-
                    // reclaim obligation applies; #2142 found it was in NEITHER
                    // eligibility set. buildCollectionTempDisposal derives the
                    // correct bz_dict_free wiring (including the Set<string>
                    // dictStringKeys +1 release) from `collTy` — reused rather than
                    // duplicated (it already backs the call-argument temp-disposal
                    // path with the identical Set/Dict dispatch).
                    if (currentFn_ == setLiteralFreeEligibleFn_ &&
                        setLiteralFreeEligible_.count(
                            static_cast<const void*>(declNode)) &&
                        !disposeStack_.empty()) {
                        disposeStack_.back().push_back(
                            buildCollectionTempDisposal(slot, collTy));
                    }
                    // fix #2143 / §28.9 / §28.11 (v0.220): reclaim the backing of
                    // an eligible EMPTY Dictionary-literal `var d: Dictionary<K,V>
                    // := [];` local at scope end. The empty-literal form parses
                    // with `isDict=false` (§15.4 R39: syntactically ambiguous), so
                    // it materializes via THIS branch (materializeHeapCollectionLiteral
                    // redirects an empty literal targeting a dict-type-name to
                    // materializeHeapDictLiteral internally) rather than the
                    // dedicated non-empty dict-literal branch below — hence this
                    // second registration site, keyed to the SAME dictLiteralFreeEligible_
                    // set isBorrowingDictLiteralLocal populates for both literal
                    // shapes. An empty dict has no entries, so no value disposer is
                    // ever invoked — `buildCollectionTempDisposal` still derives it
                    // correctly (harmlessly unused) from `collTy`.
                    else if (currentFn_ == dictLiteralFreeEligibleFn_ &&
                        dictLiteralFreeEligible_.count(
                            static_cast<const void*>(declNode)) &&
                        !disposeStack_.empty()) {
                        disposeStack_.back().push_back(
                            buildCollectionTempDisposal(slot, collTy));
                    }
                    return;
                }
            }
        }
        // #534 / stdlib §4.8: dictionary literal `["k1":v1, "k2":v2, …]` — allocate
        // and populate a Dictionary<K,V> (or OwningDictionary<K,V>) via the SAME
        // bz_dict_alloc / bz_dict_set_* calls that `new Dictionary()` + `.Add(k,v)`
        // use. The slot is a bare `ptr` (same as for the new-expr path). The resolved
        // dict TypeRef is read from the declared type annotation; without it we fall
        // through and let lowerExpr return null (unrecoverable, same as before).
        if (cl->isDict && !cl->keys.empty() && declType) {
            if (const sema::TypeRef* dictTy = ctx_.resolvedType(*declType)) {
                if (llvm::Value* tbl = materializeHeapDictLiteral(cl, dictTy)) {
                    llvm::AllocaInst* slot = entryAlloca(ptrTy());
                    locals_[declNode] = slot;
                    // §30.2 (#2132): see the heap-collection-literal path above —
                    // a dict built from a `[k:v, …]` literal held across an await
                    // must be wired into the async frame's spill/restore too.
                    mapSuspendLocalSlot(declNode, slot);
                    builder_.CreateStore(tbl, slot);
                    // fix #9460 (§28.3's consume table K3.1 / §28.3.4's
                    // owned-local-read row / §15.4 / §28.11, v0.360): the
                    // OWNING value slot CONSUMED an UNMARKED read of a named
                    // owned binding — the ownership pass recorded the consume
                    // (`CollectionLiteralExpr::elementsConsumed`), so the
                    // binding's slot is nulled here. Its own scope-end free
                    // then finds a null slot and disposes nothing, and the
                    // dictionary's cascade frees the value exactly once.
                    // (An owning dictionary owns its VALUES, not its KEYS —
                    // stdlib §4.9 — so only the value positions are consumed.)
                    nullOwningLiteralConsumedSlots(cl);
                    // fix #2143 / §28.9 / §28.11 (v0.220): reclaim the backing of
                    // an eligible NON-EMPTY Dictionary-literal local at scope end
                    // (bz_dict_free via buildCollectionTempDisposal, which also
                    // derives the correct per-value disposer — null for a plain
                    // int/value V, the box-free thunk for a record V, the string-
                    // release thunk for a string V). `Dictionary<K,V>` is trivial-
                    // dispose (§28.9/#7052): its backing is "reclaimed with the
                    // instance", but this literal path early-returns, bypassing
                    // the shared #1028 reclaim block at the end of lowerLocalDecl
                    // (that block only matches a ToDictionary()-CALL initializer,
                    // not a literal) — #2143 found the literal form had NO reclaim
                    // path at all, sync or async (the issue's own repro reported
                    // "sync clean", but that was an LSan false-negative on a
                    // single-shot program — a looped repro shows it leaking in
                    // sync too, confirming this is a plain missing-reclaim gap,
                    // not an async-only frame issue). `OwningDictionary<K,V>`
                    // literals are NOT in the eligibility set (isBorrowingDictLiteralLocal
                    // requires name-head exactly "Dictionary"); a `using var`
                    // OwningDictionary already gets its disposal from
                    // registerUsingDisposal, unaffected by this change.
                    if (currentFn_ == dictLiteralFreeEligibleFn_ &&
                        dictLiteralFreeEligible_.count(
                            static_cast<const void*>(declNode)) &&
                        !disposeStack_.empty()) {
                        Disposal dd = buildCollectionTempDisposal(slot, dictTy);
                        // fix #2660 / §15.4: `var groups: Dictionary<string,
                        // Array<int>> := ["primes": […]]` — the root free above
                        // reclaims only the bz_dict_t; install the interior-node
                        // free for a proven aggregate. buildCollectionTempDisposal
                        // used to yield a null value disposer for a collection-
                        // typed V, but fix #5106 (§15.4/§28.9/§28.11, v0.313)
                        // added a `dictValueBoxFreer` arm that now returns a FLAT
                        // thunk (a NULL inner disposer) whenever V is itself a
                        // borrowing builtin collection — exactly the aggregate
                        // shape this block exists for. fix #5106 follow-up
                        // (v0.313): the `!dd.dictValueDisposer` gate below is
                        // dropped so the proven-aggregate recursive disposer
                        // always wins over that flat shortcut when one is
                        // available (literalTreeNodeDisposerFor itself already
                        // returns null unless `declNode` is a proven aggregate
                        // root, so a non-aggregate collection-typed V is
                        // unaffected — it keeps the flat #5106 thunk).
                        if (!dd.dictStringKeys)
                            if (llvm::Function* nodeFree =
                                    literalTreeNodeDisposerFor(declNode, dictTy))
                                dd.dictValueDisposer = nodeFree;
                        // fix #5106 (§15.4/§28.9/§28.11, v0.313): otherwise
                        // the FLAT value free, only for a root proven in
                        // `dictFlatValueFreeSafe_` (see its comment).
                        if (!dd.dictValueDisposer)
                            dd.dictValueDisposer =
                                literalRootFlatValueFreer(declNode, dictTy);
                        disposeStack_.back().push_back(dd);
                    }
                    return;
                }
            }
        }
        // #559: if the declared type is a hash-backed Set/OwningSet and
        // materializeHeapSetLiteral returned null (unrecognised element type —
        // a sema error), do NOT fall through to the inline-array GEP path: that
        // path treats the Set's `ptr` slot as a struct → malformed IR → crash.
        // A missing-materialization here means sema already diagnosed the type
        // mismatch; just skip.
        if (!cl->isDict && declType) {
            if (const sema::TypeRef* collTy = ctx_.resolvedType(*declType)) {
                if (isCollectionTypeName(collTy)) {
                    std::string_view cn =
                        collTy->astNode && collTy->astNode->name &&
                        !collTy->astNode->name->parts.empty()
                            ? collTy->headName()
                            : std::string_view{};
                    if (cn == "Set" || cn == "OwningSet")
                        return;  // materialization failed; safe no-op
                }
            }
        }
        if (!cl->isDict && !cl->elements.empty()) {
            llvm::Type* arrTy = declType ? lowerType(declType) : nullptr;
            if (!arrTy) {
                // Infer from the first element.
                llvm::Value* first = lowerExpr(*cl->elements[0]);
                if (!first) return;
                arrTy = llvm::ArrayType::get(first->getType(),
                                             cl->elements.size());
            }
            llvm::AllocaInst* slot = entryAlloca(arrTy);
            locals_[declNode] = slot;
            // §30.2 (#2132): an inline (value) array built from a `[...]` literal
            // held across an await must round-trip through the async frame too —
            // this early-return path bypasses the general slot-path registration.
            mapSuspendLocalSlot(declNode, slot);
            // Store each element via GEP.
            auto* aty = llvm::dyn_cast<llvm::ArrayType>(arrTy);
            llvm::Type* elemTy = aty ? aty->getElementType() : i32();
            const sema::TypeRef* declSemaTy =
                declType ? ctx_.resolvedType(*declType) : nullptr;
            for (std::size_t i = 0; i < cl->elements.size(); ++i) {
                if (!cl->elements[i]) continue;
                llvm::Value* ev = lowerCollectionElementAtTargetType(
                    *cl->elements[i],
                    declSemaTy ? declSemaTy->arrayElement : nullptr);
                ManagedValue evMv = followManaged(ManagedValue{}, ev);  // #9543 step F1
                if (!ev) {
                    // fix #3712 (§3.2 / §15.1 / §17.11, v0.286): a UNIT-typed
                    // element (`()`) is not a lowering failure; fall through
                    // with the placeholder zero value and let the ordinary
                    // per-element store code below run unchanged (its type
                    // matches `elemTy` exactly, so the int-coercion and
                    // coerceToNullableSlot steps are both no-ops for it).
                    ev = lowerCollectionLiteralElementOrUnitNull(
                        *cl->elements[i], elemTy);
                    if (!ev) {
                        // #1386: ICE — lowerExpr returned null for a
                        // local-decl inline-array initializer element.
                        ctx_.diagnostics().report(
                            Severity::Error, cl->elements[i]->span.begin,
                            "internal: lowerExpr returned null for local-decl "
                            "inline-array initializer element — #1386");
                        continue;
                    }
                }
                // fix #4335 / #4317 (§15.1 / §8.6, v0.298): the 4th of
                // #4317's four inline-array store call sites — the
                // LocalDecl-init branch here in `lowerLocalDecl`, the only
                // one held back from that commit because this file was held
                // for other concurrent work (#4315/#4322). Mirror the three
                // Stmts.cpp sites: box a value-typed (record) element into
                // its box representation before the store below. `declType`
                // is the DECLARED local type; for an `[N]IHolder`-typed
                // local this resolves to the `InlineArray` TypeRef whose
                // `arrayElement` is the interface `IHolder` — exactly the
                // `declTy` boxForTarget needs to classify an interface
                // target. The inference fallback (`declType == nullptr`,
                // `arrTy` derived from the first element) has no sema
                // TypeRef to hand; `nullptr` is the safe no-op per
                // boxForTarget's own guard (returns v unchanged on a null
                // declTy) — and an *inferred* array type could not have
                // deduced an interface element from a `new RecHolder(...)`
                // first element in the first place, so the only case that
                // matters (the declared-element-type case) is covered.
                // boxForTarget is a no-op for a CLASS element (already a
                // bare pointer, isBoxableValueType false) and for any
                // non-Object/interface element type, so every
                // already-working shape is unaffected — see the
                // `*_class_element_unaffected_control` rows in #4317's
                // test file (the analogous `local_decl_*` row that would
                // have detected this exact gap was deliberately omitted
                // there, with a `NOT FIXED HERE` header note naming it).
                {
                    const sema::TypeRef* arrSemaTy =
                        declType ? ctx_.resolvedType(*declType) : nullptr;
                    const sema::TypeRef* elemSemaTy =
                        (arrSemaTy &&
                         arrSemaTy->kind == sema::TypeRef::Kind::InlineArray)
                            ? arrSemaTy->arrayElement
                            : nullptr;
                    ev = boxForTarget(ev, elemSemaTy, cl->elements[i].get());
                    // fix #10620 (§5.1 / §15.4 / §15.1, v0.361): the element
                    // is CONVERTED to the declared element type before it is
                    // stored — the ONE helper every other collection-literal
                    // element slot applies (`coerceArrayElementToElementType`,
                    // fix #10535 / #10570). The integer-only fallback below
                    // handled int→int and left an int→floating or
                    // float→double element at its SOURCE bits (`[2]double :=
                    // [5000000000L, 1L]` read back 2.47e-314). A nullable
                    // element gets the widened PAYLOAD here; the carrier is
                    // lifted by `coerceToNullableSlot` below.
                    if (elemSemaTy)
                        ev = inlineArraySlotValue(
                            ev, elemSemaTy, cl->elements[i].get());
                }
                // Coerce element to the array's element type if needed.
                if (ev->getType() != elemTy) {
                    if (ev->getType()->isIntegerTy() && elemTy->isIntegerTy()) {
                        unsigned eb = ev->getType()->getIntegerBitWidth();
                        unsigned db = elemTy->getIntegerBitWidth();
                        ev = db > eb ? builder_.CreateSExt(ev, elemTy)
                                     : builder_.CreateTrunc(ev, elemTy);
                    }
                }
                // §28.9 (v0.361): an inline `[N]F` element keeps the
                // reference it is given (see the element store in
                // lowerAssignment).
                if (protoUniformFn() && elemTy == ptrTy() && cl->elements[i] &&
                    isFnValuedExpr(*cl->elements[i]))
                    protoRecordAdopt(followManaged(evMv, ev), cl->elements[i].get());
                llvm::Value* gep = builder_.CreateGEP(
                    arrTy, slot, {builder_.getInt32(0), builder_.getInt32(i)});
                // #813 / §15.1: wrap into the nullable-value slot struct
                // `{i8, T}` for an `[N]T?` literal initializer.
                builder_.CreateStore(coerceToNullableSlot(elemTy, ev), gep);
            }
            // #9543 (§37.8, §15.1, v0.375): the local's slots are its own; its
            // scope end releases them (`holdsStringSlots`). A record or choice
            // element keeps the walk-gated release of #5357 until the
            // aggregate step of #9543 gives it the same rule.
            {
                const sema::TypeRef* tr = nullptr;
                if (declType) tr = ctx_.resolvedType(*declType);
                if (!tr && !cl->elements.empty() && cl->elements[0])
                    tr = ctx_.exprType(*cl->elements[0]);
                if (holdsStringSlots(tr)) {
                    if (!smStateStruct_) registerInlineArrayRelease(slot, tr);
                } else if (tr && !tr->nullable &&
                    tr->kind == sema::TypeRef::Kind::InlineArray &&
                    inlineArrayElementCarriesString(tr) &&
                    currentFn_ == inlineArrayStringCallResultReleaseEligibleFn_ &&
                    inlineArrayStringCallResultReleaseEligible_.count(
                        static_cast<const void*>(declNode)) &&
                    !disposeStack_.empty()) {
                    registerInlineArrayRelease(slot, tr);
                }
            }
            return;
        }
    }
    // fix #541 / §7.1 / §17.14: when a lambda is assigned to an explicitly-typed
    // local whose declared type is a function type with a NULLABLE VALUE return
    // (e.g. `var f: (string)->int? := (k)=>42`), set expectedFunctionType_ so
    // that lowerLambda derives the correct `{i8,T}` LLVM return type for the
    // closure function — exactly as buildOrderedArgs does for function arguments.
    // Without this, lowerLambda has no context, derives `i32` from the body
    // literal, and emits `ret i32 42` into a function whose call site expects
    // `{i8,i32}` → IR verification failure.
    //
    // fix #4525 (§27.3, v0.338): a lambda initializer of a local with NO
    // declared function type is "a context with no target type", so whatever
    // target an enclosing expression armed is not its own and is cleared for
    // it. The one enclosing target that survives into a lambda body is a
    // function-typed RETURN (`(int) -> () -> string`, #731's descent), and a
    // helper closure declared in such a body — `var g := lambda() => k;`
    // ahead of `return lambda() => …;` — took that returned function's
    // return type (`ret i32` in a `ptr` function, IR verifier).
    const sema::TypeRef* savedExpectedForLambdaDecl = expectedFunctionType_;
    const ast::LambdaExpr* savedTargetSlotLambdaForDecl = targetSlotLambda_;
    if (init && dynamic_cast<const ast::LambdaExpr*>(init)) {
        const sema::TypeRef* declTR =
            declType ? ctx_.resolvedType(*declType) : nullptr;
        if (declTR && declTR->kind == sema::TypeRef::Kind::Function) {
            expectedFunctionType_ = declTR;
            // fix #9622: this literal is at the declared local's target slot.
            targetSlotLambda_ = static_cast<const ast::LambdaExpr*>(init);
        } else
            expectedFunctionType_ = nullptr;
    }
    // fix #4342 (§9.7 / §28.3 / §28.9, v0.298): arm the
    // `recordCallResultInitOutermost_` flag for the duration of the init
    // lowering ONLY when this decl is a record-typed
    // LocalDecl/LocalConstDecl in `recordCallResultReleaseEligible_` AND
    // its initializer is a `CallExpr` — the shape `lowerCallDispatch`
    // captures at entry to gate the call-wide #4322 argument-release
    // suppression. A `NewExpr` init (`var p := new P(...)`) goes through
    // `lowerNew`, never `lowerCallDispatch`, so the flag is irrelevant
    // for it (and the constructor's own argument release path covers the
    // +1 producer arguments the NewExpr sees). The save/restore around
    // the init lowering makes the flag transparent to NESTED LocalDecl
    // inits (rare but legal — `var x := (var y := Mk(); y)` was never
    // accepted by sema anyway, so a simpler nested-lowering concern does
    // not arise; the save/restore is for safety in case a future code
    // path introduces one).
    const bool savedRecordCallResultInitOutermost =
        recordCallResultInitOutermost_;
    auto* slotReadCall = dynamic_cast<const ast::CallExpr*>(init);
    if (!owningReturns_->callsSlotRead(slotReadCall)) slotReadCall = nullptr;
    if (init && currentFn_ == recordCallResultReleaseEligibleFn_ &&
        recordCallResultReleaseEligible_.count(
            static_cast<const void*>(declNode)) &&
        dynamic_cast<const ast::CallExpr*>(init)) {
        // #9203: a record read out of a dictionary holds nothing of the
        // arguments, so their releases stay as they are.
        if (slotReadCall)
            owningReturns_->request(slotReadCall);
        else
            recordCallResultInitOutermost_ = true;
    }
    // fix #4300: also arm the Class-with-Record/Choice-field flag for a
    // Class-typed local in classCallResultWithRecordFieldEligible_ whose
    // initializer is a CallExpr.
    const bool savedRecordCallResultInitOutermostClassWithRecordField =
        recordCallResultInitOutermostClassWithRecordField_;
    if (init && currentFn_ == recordCallResultReleaseEligibleFn_ &&
        classCallResultWithRecordFieldEligible_.count(
            static_cast<const void*>(declNode)) &&
        dynamic_cast<const ast::CallExpr*>(init)) {
        recordCallResultInitOutermostClassWithRecordField_ = true;
    }
    // fix #4462 (§30.5 Pattern A, §30.6, v0.306): for a `using var x := await t;`
    // LocalDecl where `t` is a BOUND plain `Task<T:class>`, the consuming binding
    // (the using-var) takes ownership of T at scope end via cascade-dispose. If
    // the task's own result slot remains populated, the kind-1 disposer attached
    // by the producer's `emitAsyncPatternAResultDecision` (fired when the
    // producer's body is `return await Task.FromOwnedResult(new X)`, the §30.5
    // kind-2 chained path with `bz_task_needs_caller_disposal` returning 1)
    // runs at the TASK's scope end on the same freed T — a heap-use-after-free
    // invisible on plain builds (#2633 oracle) and deterministic under ASan.
    // Arm `awaitConsumesPlainTaskResult_` for the duration of `lowerExpr(*init)`
    // so `lowerAwait`'s extended `takeResultAfter` decision fires for plain
    // `Task<T:class>` (the OwningTask half already fires unconditionally), and
    // `emitAwaitSuspend`'s existing `bz_task_take_result(awaitedTask, ...)` call
    // clears `t->result` so the disposer check skips at destroy time. The flag
    // is read once inside `lowerAwait` (no nested emit of the same expression,
    // and the save/restore below guarantees correctness on any nested
    // LocalDecl init the future might add). Gated to (a) `using var` modifier
    // (not `var x := await t;` borrow — that path MUST leave the slot populated
    // for the disposer to fire at t's scope end), (b) plain Task (not
    // OwningTask, which has its own takeResultAfter path), (c) class-typed T
    // (Pattern A — elementPolicyFor's ClassOwned category). The chained kind-3
    // case is unaffected because `chainedReturnBorrowedTaskSource` reads from a
    // different emitter state and produces no result_disposer in the first place.
    // // per §30.5 Pattern A, §30.6, v0.306
    // LOCALDECL-DEBT: #4462 — the consume flag arms ONLY for a `using var
    // x := await t;` binding (`ld->isUsing` gate below), and `using var`
    // is admitted only on `LocalDecl`, never on `const` locals (the
    // const-binding form doesn't exist for the owned/using family). A
    // const-local `await` is a borrow and is correctly handled by the
    // existing `var x := await t;` shape (no `awaitConsumesPlainTaskResult_`
    // arm) — no §21.1 `const` local can reach this site.
    const bool savedAwaitConsumesPlainTaskResult =
        awaitConsumesPlainTaskResult_;
    if (init) {
        // LOCALDECL-DEBT: #4462 — `using var` only admits LocalDecl.
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(declNode)) {
            if (ld->isUsing) {
                if (auto* un = dynamic_cast<const ast::UnaryExpr*>(init)) {
                    if (un->op == "await" && un->operand) {
                        const sema::TypeRef* taskTy = ctx_.exprType(*un->operand);
                        // Detect `Task<T:class>` specifically — not
                        // OwningTask<T>, which has its OWN `takeResultAfter`
                        // path fired unconditionally by `lowerAwait`. Use the
                        // shared `isTaskTypeName` predicate (handles both the
                        // astNode-name and the builtinClassSym shapes Task
                        // takes), then `headName() == "Task"` to exclude the
                        // OwningTask twin.
                        bool isPlainClassTask =
                            taskTy && isTaskTypeName(taskTy) &&
                            taskTy->headName() == "Task" &&
                            !taskTy->genericArgs.empty() &&
                            taskTy->genericArgs[0] &&
                            elementPolicyFor(taskTy->genericArgs[0],
                                             /*owningFamily=*/true).cat ==
                                ElementPolicy::Category::ClassOwned;
                        if (isPlainClassTask)
                            awaitConsumesPlainTaskResult_ = true;
                    }
                }
            }
        }
    }
    // #4602: a local's initializer is a binding, not a retention — the
    // local's own later uses are marked where they retain the value.
    if (checkedDisposal_ && init) cdBenign_.insert(init);
    // fix #9082 / #9138 (§28.3.11 *Unbound owned temporaries*, §28.3.10
    // *Owned-local discharge requirement*, v0.359): arm
    // `chainCallResultHandedOff_` with the CHAIN CALL the initializer hands
    // off, so the CG60 chain-call arm knows the result is BOUND to this local
    // and registers no scope-end disposal of its own.
    //
    // WHY. §28.3.11 disposes an unbound owned temporary at the end of its full
    // expression, and says of a BOUND one that it "is governed by the
    // corresponding transfer or discharge rule and is not disposed under this
    // rule (it would otherwise be disposed twice)": the bound local's own
    // regime disposes it exactly once — §28.3.10's affine auto-drop, or the
    // program's explicit discharge. The CG60 arm registered a SECOND
    // scope-end disposal (on its own temp slot), so the value was freed twice:
    // an ASan heap-use-after-free in `main` (the second disposal READS the
    // object the first one freed).
    //
    // THE SHAPE. The initializer is a call whose CALLEE is a call — that is
    // the chain-call shape the CG60 arm serves (`call.callee` is a CallExpr, so
    // the callee is a temporary function value and the invocation goes through
    // the closure-call path). A postfix null-forgiving `E!` is peeled, because
    // the ownership pass classifies it exactly as it classifies `E`
    // (§17.8: "`x!` is purely a type-system assertion … classifies nothing").
    //
    // The member carries the CALL NODE, so only the chain call that IS this
    // initializer is handed off: a chain call NESTED in an argument position
    // (`var x := Take(C.Make()());`) is a different node and keeps §28.3.11's
    // temporary disposal — that call's result is not bound to a local at all.
    //
    // fix #9270 (§28.3.11, §28.8, v0.359): the arms of a CONDITIONAL
    // initializer are deliberately NOT handed off here (`handArmsOff=false`).
    // The ownership pass classifies a local bound to a conditional whose arm is
    // a chain call as a BORROW (it never drops that local and rejects a
    // transfer out of it: #9331), so the arm's own CG60 registration is the
    // value's ONLY disposal; handing the arm off leaks every value (measured).
    // THIS FLAG IS COUPLED to #9331's classification: the day the ownership pass
    // treats such a local as OWNED (§20 *Ownership*: owned arms meet to owned),
    // the local's own drop fires on top of the arm's registration and this flag
    // MUST flip to `true` in the same change, or the value is disposed TWICE.
    // (The `??` right operand and the expression-`case` arms of #9340 follow
    // the same flag.)
    // §37.6 (v0.387): a local that disposes its value at its scope's end
    // (`localDisposesItsValue`) takes the chain calls that value comes from: a
    // `using var` each of them, a plain local those that stand under no cast.
    // F5 #4694 (stdlib §5 "`GroupBy` semantics", §29.11, v0.360): a GroupBy
    // call bound to a local is STORED as a deferred node (lazy until its first
    // enumeration); every other initializer lowers as before.
    // LOCALDECL-ONLY: a §21.1 `const` cannot bind a GroupBy result (sema
    // rejects it as an owned production), so no const local reaches here.
    const auto* storedGroupBy = dynamic_cast<const ast::LocalDecl*>(declNode);
    if (storedGroupBy && !isGroupByCall(init)) storedGroupBy = nullptr;
    // fix #10748 (§15.4 / §7.7, v0.361): a COLLECTION LITERAL as the RIGHT
    // operand of a DEGENERATE `??` (`null ?? [1, 2, 3]`) takes its target
    // type from THIS position — the local's declared type.
    //
    // §15.4: "A collection literal has no standalone type. It is well-typed
    // only in a context that provides the target type: a type annotation, or
    // the parameter type of a method call" — and a local declaration's
    // annotation is such a context. §7.7: the degenerate join's result type
    // is the RIGHT operand's type, and the right operand is a literal with no
    // type of its own, so the CONTEXT supplies it.
    //
    // The supply happens HERE, before the initializer is lowered, so the
    // shared "materialize this literal against this target type" helper
    // (`lowerReturnCollectionLiteral`, reached through `lowerCoalesce`'s
    // degenerate arm) builds the SAME collection the direct-literal
    // initializer builds — against the SAME target type. Without it the
    // literal did not lower at all: the join degraded to a null behind
    // codegen's #2434 note and the local kept a ZERO-initialized value, so
    // `var b: Array<int> := null ?? [1, 2, 3];` read `b.Count` 0 where §7.7
    // and §15.4 require 3 (issue #10748).
    if (declType && init)
        supplyCoalesceCollectionLiteralTarget(ctx_, init,
                                               ctx_.resolvedType(*declType));
    // fix #6288 (§37.8, v0.387): the local takes its own references to the
    // strings of a record value; see `holdLocalAggregate` below.
    const sema::TypeRef* aggregateTy =
        !localCanHoldAggregate(declNode) ? nullptr
        : declType                       ? ctx_.resolvedType(*declType)
        : init                           ? ctx_.exprType(*init)
                                         : nullptr;
    if (aggregateTy)
        aggregateTy = stringAggregateTy(aggregateTy, lowerTypeRef(aggregateTy));
    ResultReadClaims takenByLocal(aggregateResultHeld_);
    if (aggregateTy) claimAggregateResult(takenByLocal, init);
    // LOCALDECL-ONLY: a §21.1 `const` is never `using` and never auto-dropped.
    const auto* const usingLocal = dynamic_cast<const ast::LocalDecl*>(declNode);
    const bool armsOwnedByLocal = usingLocal &&
                                  usingLocal->initializer.get() == init &&
                                  localDisposesItsValue(usingLocal);
    llvm::Value* v =
        storedGroupBy
            ? lowerGroupByMaterialize(*static_cast<const ast::CallExpr*>(init),
                                      /*deferred=*/true,
                                      /*scopeOwned=*/!storedGroupBy->type &&
                                          storedGroupByScopeOwned_.count(
                                              storedGroupBy))
            : lowerChainCallHandedOff(init, !armsOwnedByLocal
                                                ? ChainCallTaker::Binding
                                                : usingLocal->isUsing
                                                      ? ChainCallTaker::UsingLocal
                                                      : ChainCallTaker::DroppedLocal);
    // #9543 step F1: the initializer's value with the handle of the cleanup
    // that parked it, if one did.
    ManagedValue initMv = followManaged(ManagedValue{}, v);
    expectedFunctionType_ = savedExpectedForLambdaDecl;
    targetSlotLambda_ = savedTargetSlotLambdaForDecl;
    // fix #4342: restore the flags (saved above) so a subsequent LocalDecl
    // in the same enclosing scope starts from the right state. The early-
    // return paths below — the `if (diverged_) return;` after the throw-
    // init divergence check, and the lambda-capture / disposal /
    // closureRelease paths further down — all run AFTER this point, so a
    // single restore here covers them all.
    recordCallResultInitOutermost_ = savedRecordCallResultInitOutermost;
    recordCallResultInitOutermostClassWithRecordField_ =
        savedRecordCallResultInitOutermostClassWithRecordField;
    // fix #4462: restore the consume flag (mirrored with the arm above).
    awaitConsumesPlainTaskResult_ = savedAwaitConsumesPlainTaskResult;
    // §9 / §9.1 (#1759): `var q := this` in a record method copies the record
    // value. `this` lowered to the receiver POINTER (CG29 / §9.2); load the
    // struct so the local holds a value-semantics copy, not the pointer bits — a
    // `var` local would otherwise infer a `ptr` slot from currentThis_'s type
    // and read `q.field` as garbage. A no-op for every initializer that is not
    // the receiver pointer (coerceThisRecordValue's own guards).
    if (v)
        if (const sema::TypeSymbol* rec = currentReceiverRecordType())
            v = coerceThisRecordValue(v, recordStruct(rec));
    // CG40: a diverging initializer (`var x := throw E;`) terminated the
    // block; allocate the slot but emit no store.
    if (diverged_) return;
    // §8.6: when the local is declared Object/interface and the initializer is
    // a value type, box it — `var o: Object := new Rect(3,4)` allocates a heap
    // wrapper whose first word is the value type's box vtable, so `is`/`as`/
    // dispatch recognize the boxed value (findings 05/06/08/12/13). A reference
    // source (class/string/interface) is left as its bare pointer (#399).
    // fix #2915: the guard used to be `if (v && declType)`. A unit-typed
    // initializer has NO lowered value (§4.7's `()` lowers to LLVM `void`), so
    // that `v &&` was exactly what kept `var o: Object := ();` from boxing —
    // the slot stayed zero (a NULL Object) and only the #2434 `internal:` note
    // was emitted. boxForTarget is a no-op for every other null-`v` shape (it
    // bails on a null value once past the unit case), so dropping the guard
    // changes nothing else.
    // fix #3095 (§4.7, v0.252): the `()?` sibling of that rescue, at the same
    // site and for the same reason — `var v: ()? := ();` has no lowered
    // initializer either, and §4.7 gives `()?` "two values, `null` and `()`",
    // so leaving the slot at its all-zero (null) pattern is a WRONG VALUE, not
    // a harmless no-op. A no-op for every non-`()?` declared type, so
    // fix #4342 (§9.7 / §28.3 / §28.9, v0.298): see the save/restore and
    // arming of `recordCallResultInitOutermost_` ABOVE the init lowering
    // (just before `lowerExpr(*init)`); it covers every code path between
    // there and here. The flag is restored BEFORE this `boxForTarget`
    // arm so a re-entry into lowering that touches the flag sees the
    // pre-LocalDecl state, not the LocalDecl's.
    // boxForTarget's Object case below is reached exactly as before.
    if (declType) {
        sema::TypeRef* declTy0 = ctx_.resolvedType(*declType);
        llvm::Value* uv = unitValueForTarget(v, declTy0, init);
        // fix #6998 review (§16.3, §5.1, v0.340): a `Range<T>` initializer of
        // an `IEnumerable<T>` local is wrapped by the coercion below, whose
        // `preIterWrap` comparison arms the scope-end dispose; letting
        // boxForTarget wrap it first would hide the mint from that test.
        if (uv != v)
            v = uv;
        else if (!isRangeToIEnumerableCoercion(ctx_.exprType(*init), declTy0)) {
            // §28.9 (v0.361): the `Object` local takes the temp's reference
            // (an owned local's is decided where the pin is, below).
            if (managedAs(initMv, v).parked())
                keepFnValueAtObjectSlot(managedAs(initMv, v), declTy0, init);
            v = boxForTarget(v, declTy0, init);
            initMv = followManaged(initMv, v);
        }
    }
    // §29.2 (#552): when a user class (implementing IEnumerable<T>) is assigned
    // to a local declared as IEnumerable<T>, wrap it in a thin sm-compatible
    // enumerator exactly as buildOrderedArgs does at call sites.  Without this,
    // `using var items: IEnumerable<T> := new MyRange(...)` followed by
    // `for var x in items do` silently miscompiles (vtable[2] = Dispose, not
    // MoveNext) because lowerIEnumerableBuiltinFor's vtable-dispatch path
    // assumes the IEnumerable<T>-typed value IS already an enumerator.
    //
    // fix #2975 (§29.7 / §28.3 / §28.2, v0.240): remember whether this coercion
    // ACTUALLY produced an iterator-format value. Every arm below either builds
    // a fresh wrapper/drain (an iterator-format object) or — in
    // `wrapUserClassAsIEnumerable`'s five decline paths — hands `v` straight
    // back UNCHANGED, leaving the raw class instance in the slot. The scope-end
    // registrations used to predict "a user-class init is wrapped" from the
    // static types and dispatched vtable slot 1 on the decline, calling the
    // class's `itmap$` GLOBAL as a function (measured wild jump). `v !=
    // preIterWrap` is the coercion's own report of what it did, so no arm can
    // drift from it — a new wrap helper is covered the day it is added, and a
    // new decline path is covered the day it is added.
    llvm::Value* preIterWrap = v;
    // fix #4750 / #4772 (§29.1 / §29.2 / §28.3; stdlib §4.5 / §4.13, v0.307):
    // the NAMED-LOCAL face of a builtin `coll.Drain()` view —
    // `using var view := pool.Drain();`. The member call itself lowers to no
    // value (only the for-in desugaring and the GetOwningEnumerator dispatch
    // recognise the shape, by walking back to this initializer), so the slot
    // was degraded to zero under #2434. That was survivable for the families
    // the GetOwningEnumerator dispatch re-derives, and a null-vtable SIGSEGV
    // for the rest (`view.GetOwningEnumerator()` over an OwningStack /
    // OwningLinkedList view dispatches slot 4 on the slot's value).
    //
    // stdlib §4.13 says what belongs in the slot: "every owning collection's
    // `Drain()` mints a fresh drain-view frame — a caller-owned enumerable
    // over the collection, never the collection re-exposed". The source gate
    // is therefore the OWNING-COLLECTION family (`isOwningCollectionHead` —
    // the heads that declare `Drain()`), minus the dictionary head, whose
    // drain yields `DrainedEntry<K, V>` through its own machinery. The frame
    // is NOT chosen here: the collection value is handed to the §29.2
    // coercion authority `wrapAsIEnumerableForTarget` at the view's own
    // `IOwningEnumerable<T>` type, which picks the leaf by the source's
    // backing — forward array (OwningArray / OwningQueue / the class-element
    // OwningSet), LIFO array (OwningStack, stdlib §4.11) or node list
    // (OwningLinkedList) — and each leaf mints its draining frame through
    // `owningDrainWrapForHead`. Every one of those frames BORROWS the
    // collection (stdlib §4.5: "disposing the drain view does not dispose the
    // array"), so the only thing this decl claims is the frame itself, via
    // the `v != preIterWrap` self-report below. A fresh-producer receiver
    // (`MakePool().Drain()`) is left alone: re-lowering it would evaluate the
    // producer twice.
    if (!v && init) {
        auto* dce = dynamic_cast<const ast::CallExpr*>(init);
        auto* dma = dce ? dynamic_cast<const ast::MemberAccessExpr*>(
                              dce->callee.get())
                        : nullptr;
        const sema::TypeRef* viewTy = ctx_.exprType(*init);
        if (dma && dma->member == "Drain" && dma->target &&
            dce->args.empty() &&
            builtinTypeName(viewTy) == "IOwningEnumerable" &&
            !dynamic_cast<const ast::CallExpr*>(dma->target.get()) &&
            !dynamic_cast<const ast::NewExpr*>(dma->target.get())) {
            std::string_view srcHead =
                builtinTypeName(ctx_.exprType(*dma->target));
            if (common::isOwningCollectionHead(srcHead) &&
                !common::isDictionaryName(srcHead)) {
                llvm::Value* coll = lowerExpr(*dma->target);
                if (coll && coll->getType()->isPointerTy()) {
                    bool made = false;
                    llvm::Value* frame = wrapAsIEnumerableForTarget(
                        coll, viewTy, dma->target.get(),
                        /*ownLazyPipeline=*/false, &made,
                        /*srcOwnedByCallee=*/false);
                    if (made && frame && frame != coll) v = frame;
                }
            }
        }
    }
    if (v && declType && init) {
        const sema::TypeRef* declTR = ctx_.resolvedType(*declType);
        // fix #3419 (§29.2 / stdlib §4.12–§4.13, v0.283): the local-decl MINT
        // gate. It and `wrapAsIEnumerableForTarget`'s gate are the same
        // decision at two faces and must widen together — they did not when
        // #3355 widened one of them, which is #3392.
        // fix #5329 (§29.2 / §2.5 / stdlib §4, v0.313): the local-decl MINT
        // gate is half of the pair the paragraph above says "must widen
        // together" — #5308 widened the other half
        // (`wrapAsIEnumerableForTarget`'s target gate) and left the `astNode`
        // conjunct here, so the pair drifted exactly as #3392 describes. An
        // imported formal's TypeRef has no `astNode`; `headName()` already
        // falls back to `importedName`. The head test alone is the gate.
        if (declTR && declTR->kind == sema::TypeRef::Kind::Named &&
            !declTR->declaration && !declTR->headName().empty() &&
            common::isSyncIterFormatEnumerableHead(declTR->headName())) {
            const sema::TypeRef* initTR = ctx_.exprType(*init);
            // fix #747 R43 / §29.2: an Array<T> initializer assigned to an
            // IEnumerable<T> local must ALSO be wrapped in a vtable-backed
            // enumerator — only the user-class case was handled here, so
            // `var seq: IEnumerable<int> := someArray; for var x in seq do`
            // left `seq` holding the raw bz_array_t* and the for-loop's
            // IEnumerable vtable dispatch (lowerIEnumerableBuiltinFor) read the
            // array layout as a vtable → SIGSEGV. Mirrors the call-site wrapping
            // in buildOrderedArgs. Richer interfaces (IList/IReadOnlyList) keep
            // the array-backed protocol and are not wrapped.
            //
            // fix #1177 / §4.5 / §12.1: extend from Array-only to ALL
            // bz_array_t-backed owning collections — OwningArray, OwningBuffer,
            // Stack/OwningStack, Queue/OwningQueue. A local declared as
            // `IEnumerable<T>` and initialized from any of these previously
            // stored the raw bz_array_t* rather than a vtable-backed wrapper,
            // so lowerIEnumerableBuiltinFor's vtable-dispatch path read a
            // non-existent vtable slot 4 → SIGSEGV even on an empty collection.
            // Also handles (Owned)LinkedList<T> via the node-walking wrapper,
            // mirroring the same split in buildOrderedArgs. The fix is here
            // (at the local-variable initializer site) rather than in
            // lowerIEnumerableBuiltinFor because by the time for-in lowering
            // runs the slot already holds the unwrapped value; wrapping here
            // keeps every IEnumerable<T> local holding a proper vtable object.
            // fix #3419 (§29.2, v0.283): the SOURCE axis, shared with
            // `wrapAsIEnumerableForTarget`'s `actualIsArray` and
            // `nestedIEnumViewNeeded`'s `isArrayBacked` — three verbatim copies
            // of the same seven names before this commit.
            //
            // fix #5329 (§29.2 / §2.5 / stdlib §4, v0.313): the `astNode &&
            // name && parts` conjunct on the three predicates below is the
            // local-decl face of the same defect the argument/return face got
            // in `wrapAsIEnumerableForTarget` in the same commit. An imported
            // declaration's type is reconstructed from module metadata and has
            // NO `astNode` — its head is `TypeRef::importedName`, which
            // `headName()` already falls back to (`TypeRef::headName`) — so
            // the conjunct left all three false for every imported-typed
            // initializer, the raw collection pointer was stored in the
            // `IEnumerable<T>` local, and the following for-in vtable-dispatched
            // on it and jumped to a null pc. MEASURED on d27e5597:
            // `AddressSanitizer: SEGV on unknown address 0x000000000000
            // (pc 0x000000000000)`, exit 1, for `var e: IEnumerable<int> := a;`
            // where `a` is an `Array<int>` returned by an imported method. The
            // head test alone is the gate, as in `nestedIEnumViewNeeded`
            // (11373), which already reads `headName()` with no such conjunct.
            bool initIsArray = initTR &&
                initTR->kind == sema::TypeRef::Kind::Named &&
                // fix #8257 (§29.2 / stdlib §4.19, v0.355): read the SOURCE
                // head through the DUAL-SHAPE authority (`builtinTypeName`),
                // not through `headName()`. A `FrozenArray<T>` reaches this
                // site in TWO TypeRef shapes: the ANNOTATION shape (a
                // declaration-less Named with an `astNode`, whose head
                // `headName()` reads) and the stdlib §4.19 `From(...)`
                // factory-result shape (`declaration =
                // builtinClassSym("FrozenArray")` — a non-null declaration
                // with no TypeDecl and no module, no `astNode` and no
                // `importedName`, so `headName()` reads EMPTY for it). The
                // registry's wrap-source predicate is name-keyed, so the
                // factory shape was INVISIBLE to it: the raw `bz_array_t*` was
                // stored in the `IEnumerable<T>` local and the following
                // for-in vtable-dispatched on the array's first word (a
                // SEGV in `main`). `builtinTypeName` is the SAME dual-shape
                // read `isCollectionTypeName` already uses for this exact
                // two-shape problem, and it is strictly narrower than
                // `headName()` for the shapes that are not builtins: an
                // IMPORTED USER class reads as "" here (so a user class named
                // `Array` cannot reach the wrap), where `headName()` read its
                // imported name.
                common::isArrayEnumeratorWrapSourceName(builtinTypeName(initTR));
            // fix #1069 / stdlib §4.10 / §29.2: a `Set<T>`/`OwningSet<T>` bound to
            // an explicit `IEnumerable<T>` local, mirroring the buildOrderedArgs
            // and RETURN splits (wrapAsIEnumerableForTarget). A CLASS-element set
            // is bz_array_t-backed and its backing IS the dense element array, so
            // it takes the plain (borrowing) array wrapper; a DICT-backed set is a
            // hash table and is snapshotted below.
            bool initIsClassSet =
                !initIsArray && initTR &&
                (initTR->headName() == "Set" ||
                 initTR->headName() == "OwningSet") &&
                genericBackingType(initTR, 0, /*isSet=*/true, nullptr) == nullptr;
            bool initIsDictSet =
                !initIsArray && initTR &&
                (initTR->headName() == "Set" ||
                 initTR->headName() == "OwningSet") &&
                genericBackingType(initTR, 0, /*isSet=*/true, nullptr) != nullptr;
            if (initIsArray || initIsClassSet) {
                // §29 / §12.9 (#1850): a nested covariant view whose elements
                // are themselves array-backed collections viewed as pure
                // IEnumerable<T> (Array<Array<Dog>> → IEnumerable<IEnumerable<Dog>>)
                // needs the per-element re-wrapping nested enumerator — the plain
                // wrapper hands out raw bz_array_t* elements the inner for-in then
                // vtable-dispatches on → SIGSEGV. #2486: this nested factory is
                // NOT yet Stack-aware (filed as #2487); left untouched here.
                if (nestedIEnumViewNeeded(initTR, declTR))
                    v = wrapNestedArrayAsIEnumerable(v, initTR, declTR);
                else if (initTR->headName() == "Stack" ||
                         initTR->headName() == "OwningStack")
                    // #2486 (stdlib §4.11 "Iteration order" v0.195; language
                    // spec §29.1): a Stack<T>/OwningStack<T> bound to an
                    // explicit `IEnumerable<T>` local is a SEPARATE dispatch
                    // point from wrapAsIEnumerableForTarget's argument/return
                    // coercion (this local-decl init path duplicates the same
                    // actualIsArray logic independently, LlvmBackend_Setup.cpp
                    // — confirmed by direct probe: fixing only
                    // wrapAsIEnumerableForTarget left this site still forward-
                    // order). Reuse #2471's wrapStackAsIEnumerator (the SAME
                    // reverse machinery as the argument/return sites and the
                    // explicit .GetEnumerator()/for-loop paths) instead of the
                    // forward wrapArrayAsIEnumerable, so all coercion
                    // positions agree on top-to-bottom (pop) order). Still a
                    // plain BORROW by default — same contract as the unchanged
                    // wrapArrayAsIEnumerable call below.
                    //
                    // fix #2987 (§28.3 / §28.9 / §29.2, v0.240): an UNBOUND
                    // `new` of a Stack/OwingStack bound here is the SAME shape
                    // #2975 manifestation 3 fixed for Array/Queue/OwningBuffer,
                    // but with a different fix shape — there is no OWNING
                    // forward-machinery variant, only the borrowing
                    // wrapStackAsIEnumerator existed. Free the source backing
                    // at the declaration site is unsound (the local is iterated
                    // *after* the declaration — see issue body); the
                    // structurally correct fix is an OWNING variant of the
                    // reverse machinery (wrapOwnedStackAsIEnumerator), exactly
                    // mirroring wrapOwnedArrayAsIEnumerable's role for the
                    // forward machinery. Gated on the initializer being a
                    // `new` EXPRESSION for the same alias-rejection reason as
                    // the Array case: a producer-init IDENTIFIER source is
                    // still owned by that identifier and taking ownership here
                    // would DOUBLE-FREE it. A `new` at this site is bound to
                    // no other name by construction.
                    v = (dynamic_cast<const ast::NewExpr*>(init) != nullptr)
                        ? wrapOwnedStackAsIEnumerator(v, declTR)
                        : wrapStackAsIEnumerator(v, declTR);
                // fix #2975 manifestation 3 (§28.3 / §28.9 / §29.2, v0.240):
                // an UNBOUND `new` of an array-family collection widened at
                // this decl site. `wrapArrayAsIEnumerable` builds a BORROWING
                // enumerator whose slot-1 Dispose is `free(self)` — the
                // wrapper frame only — which is right when the source has its
                // own owner, and a LEAK when it does not: the `new` here is
                // bound to no other name, so nothing else ever frees the
                // backing. MEASURED on 618c0c8: 200 iterations of `using var
                // e: IEnumerable<int> := new Array<int>(2);` leaked 11200
                // bytes in 400 allocations under LSan, while the SAME loop at
                // an `IList<int>`/`ICollection<int>`/`IReadOnlyList<int>` head
                // — which take no wrap and keep the array-backed protocol —
                // was clean. Use the OWNING enumerator instead: its slot-1
                // Dispose frees the backing AND the frame, exactly once, which
                // is the same treatment #2299 already gave the RETURN coercion
                // (wrapAsIEnumerableForTarget's `srcOwnedByCallee` arm) for
                // this identical shape. The two coercion sites duplicate this
                // dispatch independently (see #2486's note directly above), so
                // the local-decl site had to be fixed here as well.
                //
                // Gated on the initializer being a `new` EXPRESSION, not on
                // the wider "callee-owned producer" predicate the return site
                // uses: at a local-decl site a producer-init IDENTIFIER (`var
                // a := new Array<int>(2); var e: IEnumerable<int> := a;`) is
                // still owned by `a`, which disposes it — taking ownership
                // here would double-free. A `new` at this site is bound to no
                // other name by construction. It is also EMPTY by construction
                // (a collection constructor argument is a capacity, not
                // contents), which is why the owning wrapper's `bz_array_free
                // (arr, null)` element-disposer-less free is complete here: a
                // temporary that no name can reach can have had nothing added
                // to it.
                else if (dynamic_cast<const ast::NewExpr*>(init) != nullptr)
                    v = wrapOwnedArrayAsIEnumerable(v, declTR);
                else
                    v = wrapArrayAsIEnumerable(v, declTR);
            } else if (isRangeToIEnumerableCoercion(initTR, declTR) &&
                       !v->getType()->isPointerTy()) {
                // fix #6998 (§16.3, §5.1, v0.340): `Range<T>` -> IEnumerable<T>.
                // fix #6998 review: keyed on the builtin symbol (#6973), so a
                // user `class Range` takes the user-class arm below.
                v = wrapRangeAsOwnedIEnumerable(v, initTR, declTR);
            } else if (initIsDictSet) {
                // fix #1069 / stdlib §4.10 / §5: snapshot the hash table's element
                // keys (bz_lazy_from_set) and drain them into a fresh array behind
                // an OWNING enumerator (bz_lazy_to_array also disposes the lazy
                // source). The local owns ONLY the snapshot — the source set is
                // untouched, so an owning set still disposes each element exactly
                // once at its own binder's scope end. registerIterableSourceDisposal
                // frees the snapshot at this local's scope end (`wrappedHere`).
                //
                // fix #2987 (§28.3 / §28.9 / §29.2, v0.240): the snapshot is
                // INDEPENDENT of the source set (it owns its own key table — the
                // #389 `bz_lazy_from_set` API materialises a fresh key snapshot,
                // distinct from the live source), so it is sound to free the
                // source right here at the local-decl site for the same
                // "unbound `new` ⇒ sole owner" shape the RETURN coercion's
                // #2299 fix transplanted (`freeDictSourceNow(v)` under
                // `srcOwnedByCallee`). Gated on the initializer being a `new`
                // EXPRESSION for the same alias-rejection reason the Array
                // arm uses: a producer-init IDENTIFIER source is still owned
                // by that identifier and freeing it here would DOUBLE-FREE
                // when the identifier's own scope end fires. A `new` at this
                // site is bound to no other name by construction. MEASURED on
                // the pre-fix compiler: 200 iterations of `using var e:
                // IEnumerable<int> := new Set<int>();` leaked 17600 bytes in
                // 200 allocations under LSan.
                uint64_t ksz = 0;
                genericBackingType(initTR, 0, /*isSet=*/true, &ksz);
                llvm::Value* srcSet = v;  // capture the source set BEFORE the snapshot
                auto* setFn = runtime_.declare("bz_lazy_from_set", ptrTy(), {ptrTy(), i64()});
                llvm::Value* lazy = builder_.CreateCall(
                    setFn, {srcSet, builder_.getInt64((int64_t)ksz)}, "setenum.lazy");
                v = drainLazyPipelineToOwnedIEnumerable(lazy, declTR);
                if (dynamic_cast<const ast::NewExpr*>(init) != nullptr)
                    freeDictSourceNow(srcSet);
            } else if (initTR &&
                       builtinTypeName(initTR) == "SortedSet") {
                // fix #3695 (stdlib §4.18 / stdlib §4.1 / §29.2 / §28.3, v0.286): the local-decl
                // face of the SAME missing arm `wrapAsIEnumerableForTarget` gets.
                // `var en: IEnumerable<int> := s;` (s: SortedSet<int>) used to
                // store the raw `bz_dict_t*` in the slot and the following
                // `en.GetEnumerator()` vtable-dispatched on it — measured SIGSEGV
                // (rc 139), the identical symptom the RETURN / ARGUMENT coercion
                // faces show. Route through `wrapSortedSetAsIEnumerable`, the
                // SAME helper the explicit `.GetEnumerator()` and `for x in s`
                // surfaces already use (the `wrapSortedSetAsIEnumerable` call
                // sites in LlvmBackend_Calls2.cpp / LlvmBackend_Stmts.cpp), so the
                // local-decl face is
                // structurally identical to those rather than a separately
                // (and incorrectly) re-derived one. SortedSet is ALWAYS
                // hash-backed (`where T: IComparable<T>` excludes class elements),
                // so the `wrapSortedSetAsIEnumerable` snapshot+sort+wrap is the
                // right authority — mirroring the SortedDictionary arm just below.
                //
                // OWNERSHIP. The snapshot is INDEPENDENT of the source set (the
                // wrapper's slot-1 Dispose frees the snapshot's array exactly
                // once at this local's scope end via `wrappedHere`'s
                // `registerIterableSourceDisposal`); the source set is freed
                // here ONLY for the unbound-`new` shape, on the same
                // alias-rejection gate the Set/Dictionary/LinkedList arms use
                // — a producer-init IDENTIFIER source is still owned by that
                // identifier, so freeing here would DOUBLE-FREE at its own
                // scope end, while a `new` at this site is bound to no other
                // name by construction. `freeDictSourceNow(v, null)` is the
                // right free: SortedSet is a hash table of keys with no values.
                //
                // ORDERING. Snapshot FIRST, then free the source. The snapshot
                // is built FROM the live source dict (bz_dict_keys_gen reads
                // key bytes from it), and the snapshot is independent of the
                // source's allocation once built — so reversing the order
                // would UAF on the source's key bytes.
                //
                // fix #4099 (stdlib §4.18, v0.306 follow-up): the local-decl
                // twin of `wrapAsIEnumerableForTarget`'s check. A SortedSet<T>
                // initializer here used to silently admit an element type
                // eligible ONLY via auto-hashable (§9.2) or class/interface
                // identity. Reject before the wrap, mirroring the indexer /
                // for-in surface fix #3976 closed. The poison-value slot
                // stores a well-formed no-op; the compile fails on the Error
                // regardless.
                if (reportSortedElementNeedsCompareTo(
                        initTR, initTR->genericArgs[0], init->span.begin,
                        "the `IEnumerable<T>` coercion")) {
                    v = llvm::PoisonValue::get(ptrTy());
                } else {
                    llvm::Value* srcSet = v;  // capture BEFORE the snapshot
                    llvm::Value* wrap = wrapSortedSetAsIEnumerable(srcSet, declTR);
                    if (wrap) {
                        v = wrap;
                        if (dynamic_cast<const ast::NewExpr*>(init) != nullptr)
                            freeDictSourceNow(srcSet, /*valDisposer=*/nullptr);
                    }
                }
            } else if (initTR && isDictTypeName(initTR) &&
                       builtinTypeName(initTR) == "SortedDictionary") {
                // fix #4099 (stdlib §4.17, v0.306 follow-up): the SortedDictionary
                // local-decl twin of `wrapAsIEnumerableForTarget`'s check. A
                // SortedDictionary<K, V> initializer here used to silently
                // admit a key type eligible ONLY via auto-hashable (§9.2) or
                // class/interface identity. The plain Dictionary<K, V> arm
                // below is unaffected (its `where K: IEquatable<K>` constraint
                // admits any key with structural equality — the right
                // contract for an unordered map). Reject before the wrap
                // helper's `dictEntryWrapShapeSupported` gate (which itself
                // declines the rich-key shapes with a historical fall-through
                // to the raw bz_dict_t* — fail-loud, not silent-admit, but
                // unreachable in the rejection lane without this check
                // landing first). Mirrors fix #3976's indexer / for-in
                // surface.
                if (reportSortedElementNeedsCompareTo(
                        initTR, initTR->genericArgs[0], init->span.begin,
                        "the `IEnumerable<DictionaryEntry<K, V>>` coercion")) {
                    v = llvm::PoisonValue::get(ptrTy());
                } else if (dictEntryWrapShapeSupported(declTR, initTR)) {
                    llvm::Value* srcDict = v;
                    llvm::Value* wrap =
                        wrapSortedDictionaryAsIEnumerable(srcDict, declTR);
                    if (wrap) {
                        v = wrap;
                        if (dynamic_cast<const ast::NewExpr*>(init) != nullptr)
                            freeDictSourceNow(srcDict);
                    }
                }
            } else if (initTR && isDictTypeName(initTR) &&
                       dictEntryWrapShapeSupported(declTR, initTR)) {
                // fix #3519 (§29.2 / §28.9 / §28.3, v0.283; stdlib §4.8 /
                // §4.17): the local-decl face of the SAME missing arm this
                // commit adds to `wrapAsIEnumerableForTarget`. `var e:
                // IEnumerable<DictionaryEntry<int,int>> := d;` stored the raw
                // `bz_dict_t*` in the slot and the following for-in
                // vtable-dispatched on it — measured SIGSEGV (rc 139), the
                // identical symptom the RETURN face shows, so the two faces
                // are widened together per #3419 rather than one at a time
                // (widening one and leaving the other is #3392's shape).
                // Reuses the existing `wrapDictionaryAsIEnumerable` /
                // `wrapSortedDictionaryAsIEnumerable` authorities and the
                // existing `isDictTypeName` classifier — no new predicate.
                //
                // The snapshot is INDEPENDENT of the source dictionary, so the
                // source is freed here only for the unbound-`new` shape, on
                // exactly the alias-rejection gate the Array / Set /
                // LinkedList arms use: a producer-init IDENTIFIER source is
                // still owned by that identifier and freeing it here would
                // DOUBLE-FREE at its own scope end, while a `new` at this site
                // is bound to no other name by construction. The wrapper frame
                // + snapshot are claimed by the coercion's own self-report
                // (`v != preIterWrap`), so no claim-side edit is needed.
                llvm::Value* srcDict = v;
                llvm::Value* wrap =
                    (builtinTypeName(initTR) == "SortedDictionary")
                        ? wrapSortedDictionaryAsIEnumerable(srcDict, declTR)
                        : wrapDictionaryAsIEnumerable(srcDict, declTR);
                if (wrap) {
                    v = wrap;
                    if (dynamic_cast<const ast::NewExpr*>(init) != nullptr)
                        freeDictSourceNow(srcDict);
                }
            } else if (initTR && isLinkedListTypeName(initTR)) {
                // #1177: (Owned)LinkedList<T> is node-based (bz_llist) — wrap
                // with the node-walking enumerator, mirroring buildOrderedArgs.
                // Still a plain BORROW by default — same contract as the
                // unchanged #1069/#1177 case the borrowing wrap gives every
                // named-source LinkedList caller.
                //
                // fix #2987 (§28.3 / §28.9 / §29.2, v0.240): an UNBOUND `new`
                // of an (Owned)LinkedList bound here is the SAME shape the
                // Array and Stack local-decl fixes address, with the same
                // alias-rejection predicate — a producer-init IDENTIFIER
                // source is still owned by that identifier, so taking
                // ownership here would DOUBLE-FREE it. A `new` at this site
                // is bound to no other name by construction. Use the OWNING
                // wrap instead: its slot-1 Dispose frees the backing bz_llist
                // AND the wrapper frame, exactly once, mirroring
                // wrapOwnedArrayAsIEnumerable for the array family. MEASURED
                // on the pre-fix compiler: 200 iterations of `using var e:
                // IEnumerable<int> := new LinkedList<int>();` leaked 11144
                // bytes in 199 allocations under LSan (issue body #2987
                // "manifestation 3, NOT measured" — now measured at this
                // fix's commit).
                v = (dynamic_cast<const ast::NewExpr*>(init) != nullptr)
                    ? wrapOwnedLinkedListAsIEnumerable(v, declTR)
                    : wrapLinkedListAsIEnumerable(v, declTR);
            } else if (initTR && isLazyEnumerableType(initTR)) {
                // #1911 / stdlib §5 / §29.11: a lazy LINQ pipeline (Select/Where/…
                // → a bz_lazy_t*) bound to an EXPLICIT `IEnumerable<T>` local. The
                // lazy vtable has only 4 slots (td/Dispose/MoveNext/Current) and
                // its Current returns a POINTER to the element, whereas the for-in
                // over an IEnumerable<T> local drives the §29.11 iterator vtable —
                // it reads slot 4 (GetEnumerator, OUT OF BOUNDS for the 4-slot lazy
                // vtable → a garbage function-pointer call → SIGSEGV) and expects
                // Current BY VALUE. Drain the pipeline once into a fresh owned
                // Array<T> (bz_lazy_to_array also disposes the pipeline, releasing
                // its inline-lambda closures) and wrap that array in an OWNING
                // vtable-backed enumerator: the for-in's slot-4/Current protocol is
                // then satisfied, and scope-end iterEnumDispose
                // (registerIterableSourceDisposal) frees the drained array exactly
                // once (leak-free). An INFERRED local (`var xs := xs.Select(…)`)
                // keeps its concrete lazy type and iterates via lowerLazyLinqFor —
                // only the interface-widened binding needs this bridge. The
                // drain+owning-wrap is shared with the RETURN variant (#1916).
                //
                // F5 #4694 (stdlib §5, §29.11, v0.360): a STORED GroupBy stays
                // deferred behind the single-consumption wrapper instead (the
                // #5612 argument shape): the drain would enumerate it here and
                // free the groupings the pointer snapshot still names. The
                // wrapper's slot-1 Dispose discharges the node once.
                if (isGroupByCall(init))
                    v = wrapLazyFrameAsSingleUseIEnumerable(v, declTR);
                else
                    v = drainLazyPipelineToOwnedIEnumerable(v, declTR);
            } else if (initTR && initTR->kind == sema::TypeRef::Kind::Named &&
                       initTR->declaration) {
                // fix #2424 (§28 preamble/§28.9, §29.1, v0.235): a genuinely
                // UNOWNED temporary source (`var s: IEnumerable<int> := new
                // IntRange(...);` — the `new` result is bound to no other
                // name anywhere) has no independent disposer; THIS coercion's
                // own wrapper must be the one to reclaim it (via the ownsSrc
                // flag wrapUserClassAsIEnumerable now threads into the
                // generated wrapper). A NAMED source (`var r := new
                // IntRange(...); var s: IEnumerable<int> := r;`) is disposed
                // at ITS OWN scope end by the ordinary local/param/field
                // disposal machinery — freeing it again here would
                // double-free. Mirrors lowerIEnumerableFor's
                // `sourceIsNamedOwner` test (LlvmBackend_Stmts.cpp), the
                // sibling fix for the analogous for-in desugaring gap.
                // fix #2485 (§9.2/§22.8/§29.11, v0.235): isAutoPropertyStorage
                // — see LlvmBackend_Stmts.cpp's `sourceIsNamedOwner`
                // (lowerIEnumerableBuiltinFor) for the confirmed
                // heap-use-after-free this same misclassification produces
                // when the source is an imported auto-property.
                bool srcIsNamedOwner = false;
                if (sema::Symbol* sym = ctx_.exprSymbol(*init)) {
                    if (dynamic_cast<sema::LocalSymbol*>(sym) != nullptr ||
                        dynamic_cast<sema::ParameterSymbol*>(sym) != nullptr ||
                        dynamic_cast<sema::FieldSymbol*>(sym) != nullptr) {
                        srcIsNamedOwner = true;
                    } else if (dynamic_cast<sema::PropertySymbol*>(sym) !=
                               nullptr) {
                        // narrow #6387 siblings (§28.9 / §28.6 / §28.2,
                        // v0.338): a property READ is a LEND — "a getter
                        // never transfers a reclamation obligation to its
                        // reader" — so EVERY property read is a named owner
                        // here and the wrapper must never reclaim it. This is
                        // the same widening #6387 applied at
                        // LlvmBackend_Assign.cpp's `wrapAsIEnumerableForTarget`
                        // user-class arm, which is the identical idiom on the
                        // identical `/*ownsSrc=*/!srcIsNamedOwner` handoff.
                        //
                        // The arm this replaces asked
                        // `isAutoPropertyStorageSymbol` — "does this property
                        // have compiler-generated backing storage?" — a
                        // DIFFERENT question, whose NO answer was read here as
                        // "this read produces a fresh value the wrapper may
                        // own". MEASURED for a hand-written getter
                        // (`property Seq: SelfA get => _a; end Seq;` bound by
                        // `var e: IEnumerable<int> := h.Seq;`):
                        // heap-use-after-free, READ of size 8 in
                        // `Holder$DisposeCore`, freed by
                        // `bz$userenumenum$SelfA$SelfA$Dispose` (the wrapper
                        // reclaiming the holder's field), allocated in
                        // `Holder$ctor`. The FIELD-receiver twin of the same
                        // program (which takes the `FieldSymbol` arm above and
                        // never consults the predicate) is clean — so the
                        // property arm is the discriminator, not the shape.
                        //
                        // Nothing is given up: this arm is entered only when the
                        // INITIALIZER's static type is a USER CLASS, and sema
                        // REJECTS a getter returning a freshly-produced owned
                        // value of exactly that shape ("a property or indexer
                        // getter may not return a freshly-produced owned value
                        // — a getter is a borrow-producing position ... expose
                        // the factory as a method returning `owned T`",
                        // §28.6), so the "fresh value" reading has no case
                        // here. An auto-property is a `PropertySymbol` and its
                        // answer does not change; §28.2 keeps the holder's
                        // release point the only reclamation point.
                        srcIsNamedOwner = true;
                    }
                }
                v = wrapUserClassAsIEnumerable(v, initTR->declaration, declTR,
                                                /*ownsSrc=*/!srcIsNamedOwner,
                                                /*srcTy=*/initTR);
            }
        }
    }
    // fix #2975: record the coercion's own verdict (see `preIterWrap` above).
    //
    // fix #3384 (§28.6 / §29.2 / §28.3, v0.283): the verdict is now the SOLE
    // authority for the DECL-SITE ownership claim as well (see
    // `registerIterableSourceDisposal`), so record it PER LOWERING rather than
    // stickily. A decl body lowered more than once — a generic method emitted
    // once per instantiation — would otherwise carry an earlier instantiation's
    // WRAPPED verdict into a lowering in which the coercion DECLINED
    // (`wrapUserClassAsIEnumerable` has five decline paths), and a claim over a
    // frame that was never minted is a double-free, strictly worse than the leak
    // this fix closes. Both readers of the set
    // (`registerIterableSourceDisposal` and, through it,
    // `rawUserClassInBuiltinInterfaceSlot`) ask immediately after this call
    // returns — `lowerStmt`'s LocalDecl arm calls `lowerLocalDecl` and then the
    // registrations — so clearing a stale verdict here cannot lose one that is
    // still needed.
    if (declNode) {
        if (v && v != preIterWrap)
            iterFormatWrappedDecls_.insert(declNode);
        else
            iterFormatWrappedDecls_.erase(declNode);
    }
    llvm::Type* declaredTy = declType ? lowerType(declType) : nullptr;
    // fix #4812 (§12.7 / issue #490, v0.307): a §12.7-narrowed BARE
    // TYPE-PARAMETER read at the UNSPECIALIZED generic template stub. Widening
    // #4812's sema fix now types a T-typed simple variable at its narrowed
    // type inside `if v is <ConcreteType> then …` (mirroring the existing
    // Object-carrier rule), so `var s: string := v;` for `v: T` narrowed to
    // `string` type-checks. At a MONOMORPHIZED site (T actually substituted
    // to `string`) this is correct and `v`'s lowered LLVM type already equals
    // `declaredTy` (ptr == ptr) — no mismatch, this guard is a no-op. But the
    // UNSPECIALIZED stub (#490: "never executed … the specialization path
    // compiles the concrete version") has no substitution to consult, so a
    // bare type-parameter identifier lowers as its ARBITRARY erased
    // placeholder representation (measured: `i32`) regardless of the
    // narrowed type sema published — an `i32` read into a `string`-declared
    // (`ptr`) slot. Storing it verbatim produces an ill-typed slot (the
    // #490 guard below only catches `v == nullptr`, not a wrongly-typed `v`),
    // and every subsequent use (`s.Length`) then GEPs a string struct off an
    // `i32` base — malformed IR, verifier abort, on a block that never runs.
    // Detect exactly this shape — the initializer is a bare identifier whose
    // OWN declared type (not narrowed) is a bare type parameter — and degrade
    // `v` to the same #2434/#490 "doesn't have to be correct, just
    // IR-verifiable" zero-init answer already given every other erased-generic
    // mismatch in this function. Scoped to the exact mismatch shape rather
    // than a blanket `subst_.semaTypes().empty()` check so a genuine
    // (non-generic) type mismatch elsewhere still surfaces as-is rather than
    // being silently absorbed.
    //
    // fix-forward #4812 (§12.7, v0.307): MUST use `isBareTypeParamRef`, not a
    // hand-rolled "Named, no declaration, no generic args" shape test. Per
    // #3122's own comment (ExprTypecheck.cpp, narrowFromTypeTest), that bare
    // shape is ALSO exactly how a value-builtin TYPE ANNOTATION resolves
    // (Guid/DateTime/TimeSpan/DateOnly/TimeOnly/ExceptionInfo/JsonOptions/
    // ReadOnlyStringSpan/…: `isBuiltinTypeRefName` is the only thing that
    // tells the two apart). The hand-rolled test above lacked that exclusion,
    // so `var back: Guid? := g;` (`g`'s OWN declared type is the bare-Named
    // `Guid` shape, no declaration, no generic args) matched it too: `v` (the
    // legitimate non-nullable `Guid` value awaiting the ordinary nullable-wrap
    // below) was discarded and degraded to a zero `Guid?`, so every nullable
    // value-builtin/value-struct-builtin identifier-initializer silently lost
    // its value — MEASURED regression across 16 tests (nullable_value_
    // builtin_1954, nullable_value_builtin_element_4585,
    // nullable_value_struct_builtin_2763, elem_stride_4593's
    // linkedlist_nullable_guid_membership). `isBareTypeParamRef` already
    // carries the needed `!isBuiltinTypeRefName(headName())` exclusion (see
    // its own comment), so it accepts a genuine unsubstituted type parameter
    // and rejects every value-builtin annotation.
    if (v && declaredTy && v->getType() != declaredTy) {
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(init)) {
            if (sema::Symbol* sym = ctx_.exprSymbol(*id)) {
                const sema::TypeRef* symDeclTy = nullptr;
                if (auto* ls = dynamic_cast<const sema::LocalSymbol*>(sym))
                    symDeclTy = ls->declType;
                else if (auto* ps =
                             dynamic_cast<const sema::ParameterSymbol*>(sym)) {
                    symDeclTy = ps->resolvedDeclType;
                    if (!symDeclTy && ps->declType)
                        symDeclTy = ctx_.resolvedType(*ps->declType);
                }
                if (isBareTypeParamRef(symDeclTy)) {
                    v = nullptr;
                }
            }
        }
    }
    // #914: a narrowed value-nullable initializer (sema accepted the assignment
    // because null-flow proved it non-null) lowered to the {flag, value} struct,
    // but the local is declared NON-nullable — unwrap to its value.
    if (v && declaredTy) v = unwrapNarrowedNullable(v, declaredTy);
    // §5.1: when the local is declared with an explicit wider numeric type
    // and the initializer lowered to a narrower numeric LLVM type (e.g.
    // `var d: double := n;` with `n: int`), materialize the implicit widening
    // sema already admitted. Without this the int's raw bits are stored into
    // the FP slot and every read reinterprets them (issue #408 / finding [15]:
    // an `anyext from i32` f64 load that the backend cannot select, or a
    // subnormal value). The slot is then sized to the converted value's type.
    // issue #421 / #410: thread the initializer's signedness so an unsigned
    // source (e.g. `var d: double := someUint`) widens via UIToFP/ZExt instead
    // of the signed default — otherwise a large uint would read as negative.
    if (v && declaredTy)
        v = coerceNumericToType(v, declaredTy,
                                init && isUnsignedTargetExpr(*init));
    // fix #6554 (§5.1 "Constant narrowing", v0.338) — the CODEGEN half of
    // relaxing that rule's source gate, and the half that makes the relaxation
    // sound rather than merely permissive. §5.1 as amended is VALUE-BASED: a
    // compile-time constant of any integer type lands in any integer slot
    // whose range contains it. Sema re-types the initializer's RECORDED type,
    // but the producer still lowers at its own width — `const N: long := 5;`
    // loads its declared i64 slot whatever `ctx_.exprType` says afterwards, and
    // `coerceNumericToType` above is §5.1's WIDENING direction only.
    //
    // This has to happen HERE, before `slotTy` is derived from `v->getType()`
    // on the next line, not at the store: the slot is SIZED from the value, so
    // coercing only at the store leaves an i64 local behind an i8 declaration
    // and every later read re-widens it. MEASURED on the #6554 tip, with
    // `var b: byte := N` over a `long` const:
    //
    //   %1 = alloca i64                 ; slot sized from the i64 VALUE
    //   %3 = load i64, ptr %2           ; the const's own i64 slot
    //   store i64 %3, ptr %1
    //   %5 = zext i64 %4 to i32         ; emitPrimitiveToString's Byte arm
    //   Type too small for ZExt -> "IR verification failed"
    //
    // so the program was ADMITTED by sema and then died in the verifier — a
    // relaxation that trades a correct §5.1 rejection for malformed IR is not
    // a fix. `Console.WriteLine(b)`, `b.ToString()` and `$"{b}"` all reached
    // it; `int(b)`, a `long(b)` comparison and an `Array<byte>` element did
    // not, because those coerce at their own site.
    //
    // `coerceInitializerToSlot` is the ONE definition of "bring an initializer
    // to the width of the slot it is about to be stored into" (#2903) and
    // already carries §5.1's OTHER direction: an integer strictly wider than
    // an integer slot is truncated. That is value-preserving HERE because sema
    // admitted the initializer only after checking the constant FITS the slot
    // (§5.1's "a constant whose value does not fit the target's range is a
    // compile error at the conversion site — never a silent truncation"), so
    // no information is dropped. It is a no-op for a value already at the
    // slot's width, and it declines every pair §5.1 does not convert (a struct,
    // a pointer, a `bool`), so it adds no conversion of its own. Signedness
    // comes from the initializer expression, the same source the widening call
    // above reads.
    if (v && declaredTy)
        v = coerceInitializerToSlot(v, declaredTy,
                                    init && isUnsignedTargetExpr(*init));
    llvm::Type* slotTy = v ? v->getType() : (declaredTy ? declaredTy : i32());
    // issue #490 / §14.2: in an INFERRED-TYPE local (`var n := x.Member`) in a
    // generic method body, the initializer may return nullptr in the
    // UNSPECIALIZED template stub (e.g. a constraint-bound method call on a
    // T-erased i32 receiver returns nullptr per the #484 guard). In that case
    // both v and declaredTy are null, so slotTy defaults to i32 above. When the
    // initializer's sema-typed return is a REFERENCE type (string, class, or
    // interface — all lower to ptr), an i32 slot causes the next use of the
    // local (e.g. n.Length or n.SomeMethod()) to emit a string/class GEP or
    // call with an i32 base → malformed IR → LLVM assertion crash.
    //
    // Fix: when v=null AND declaredTy=null (unannotated inferred-type local)
    // AND init carries a sema exprType that lowers to something other than i32,
    // prefer the sema type for the slot. This keeps the slot correctly typed in
    // the unspecialized stub so subsequent uses emit valid (if undef-valued) IR.
    // The SPECIALIZED body (emitGenericSpecialization) sees a concrete recv ptr
    // and returns a real value — it is unaffected by this guard.
    if (!v && !declaredTy && init) {
        if (const sema::TypeRef* initTy = ctx_.exprType(*init)) {
            llvm::Type* inferredTy = lowerTypeRef(initTy);
            if (inferredTy && inferredTy != i32())
                slotTy = inferredTy;
        }
    }
    // Prefer the declared type when the value's type is less specific —
    // e.g. `var arr: [N]T := null` produces a ptr null literal but the
    // slot must be [N x ptr], not just ptr.
    if (declaredTy && slotTy != declaredTy) {
        if (llvm::isa<llvm::ArrayType>(declaredTy) &&
            (v == nullptr || dynamic_cast<const ast::NullLiteralExpr*>(init)))
            slotTy = declaredTy;
    }
    // CG-nullable: when the declared type is a nullable-prim struct but
    // the value is a plain primitive, wrap it: int? := 5 → {true, 5}.
    // Also fix: int? := null should produce the null struct, not ptr null.
    if (declaredTy && llvm::isa<llvm::StructType>(declaredTy) && v) {
        if (v->getType() != declaredTy) {
            if (auto* st = llvm::dyn_cast<llvm::StructType>(declaredTy)) {
                if (st->getNumElements() == 2 &&
                    st->getElementType(0) == nullablePrimHasValTy()) {
                    auto* vNullSt = llvm::dyn_cast<llvm::StructType>(v->getType());
                    bool vIsNullableStruct =
                        vNullSt && vNullSt->getNumElements() == 2 &&
                        vNullSt->getElementType(0) == nullablePrimHasValTy();
                    if (v->getType()->isPointerTy() &&
                        llvm::isa<llvm::ConstantPointerNull>(v)) {
                        // null → {false, 0}
                        v = llvm::ConstantAggregateZero::get(declaredTy);
                    } else if (vIsNullableStruct) {
                        // #840 / §5.1 / §7: a nullable→nullable LIFTED widening
                        // (`var d: double? := n` with `n: int?`). Keep hasValue;
                        // convert the inner value to the target inner type
                        // (int→double SIToFP, int→long SExt/ZExt, …). Before this
                        // the int? struct was stored as-is into the double? slot,
                        // losing the value. A same-inner-type source never reaches
                        // here (v->getType() == declaredTy short-circuits above).
                        llvm::Value* hasVal =
                            builder_.CreateExtractValue(v, {0u}, "lift.has");
                        llvm::Value* srcInner =
                            builder_.CreateExtractValue(v, {1u}, "lift.in");
                        llvm::Value* conv = coerceNumericToType(
                            srcInner, st->getElementType(1),
                            init && isUnsignedTargetExpr(*init));
                        if (conv->getType() == st->getElementType(1)) {
                            llvm::Value* res = builder_.CreateInsertValue(
                                llvm::UndefValue::get(declaredTy), hasVal, {0u});
                            v = builder_.CreateInsertValue(res, conv, {1u});
                        }
                    } else {
                        // #839 / §5.1 / §7: widen/convert a narrower numeric
                        // initializer to the nullable's inner type BEFORE wrapping
                        // — `var x: long? := 42` needs the int literal widened
                        // i32→i64; `var d: double? := someInt` needs SIToFP.
                        // Without this the exact-type-match check below failed and
                        // the value was stored UNWIDENED into the {i8, T} slot
                        // (slotTy was still set to the nullable struct) — a layout
                        // / value corruption (e.g. long? read back as garbage).
                        llvm::Value* inner = coerceNumericToType(
                            v, st->getElementType(1),
                            init && isUnsignedTargetExpr(*init));
                        if (inner->getType() == st->getElementType(1)) {
                            // plain prim → {true, value}
                            llvm::Value* res = builder_.CreateInsertValue(
                                llvm::UndefValue::get(declaredTy),
                                llvm::ConstantInt::get(nullablePrimHasValTy(), 1),
                                {0u});
                            v = builder_.CreateInsertValue(res, inner, {1u});
                        }
                    }
                    slotTy = declaredTy;
                }
            }
        }
    }
    // #1619 / §4.7: the unit type `()` has exactly one value and lowers to
    // LLVM `void` (lowerTypeRef's Kind::Unit case, LlvmBackend_Layout.cpp) —
    // correct when `void` names a function's RETURN type, but `void` is not
    // a valid `alloca` operand: LLVM's DataLayout has no size/alignment case
    // for it, so IRBuilder::CreateAlloca(void) hits an internal
    // `llvm_unreachable` that this libLLVM build compiles to a hardware trap
    // (SIGILL) rather than an assertion message. `slotTy` reaches here as
    // `void` whenever a local is declared with unit type — explicitly
    // (`var u: () := ();`) or via type inference from a unit-typed
    // initializer (the `!v && !declaredTy` branch above re-derives `void`
    // from the initializer's sema type). A unit-typed local has no data to
    // store — substitute a one-byte placeholder slot; its contents are never
    // meaningfully read (there is only one unit value, so nothing
    // distinguishes one placeholder byte pattern from another).
    //
    // fix #3527 follow-up: asked through `unitStorageTy` rather than spelled
    // inline — and note this site spelled the placeholder `i8()` while every
    // other spelled it `unitPlaceholderTy()`. Both are `getInt8Ty`, so the
    // behaviour is identical, but two names for one decision is exactly the
    // drift the shared helper exists to close. `unitStorageTy` also tolerates a
    // null argument, which this line did not; `slotTy` is non-null here either
    // way, so that is a strict widening of the guard.
    slotTy = unitStorageTy(slotTy);
    // §29.3: in an iterator MoveNext body, map locals to state-struct fields
    // so they persist across yield returns.
    llvm::AllocaInst* slot = nullptr;
    if (smStateStruct_ && smSelf_) {
        auto fit = smLocalFields_.find(declNode);
        if (fit != smLocalFields_.end()) {
            // Use the struct field as the "slot" — it's a GEP result.
            // We can't store a GEP as an AllocaInst, so we must use a
            // different path: store the GEP in a separate alloca-of-ptr
            // that points to the struct field. Or simply: create an alloca
            // that shadows the struct field (load/store to it), and at each
            // yield point save/restore all locals from the struct.
            // SIMPLEST CORRECT APPROACH: create an alloca AND store it in
            // the struct field by GEP. At each yield, save the alloca to struct.
            // For now: use entryAlloca but track it for save/restore.
            slot = entryAlloca(slotTy);
            // Record this slot → field mapping for yield save/restore.
            mapSuspendLocalSlot(declNode, slot);
            locals_[declNode] = slot;
            // Restore from struct at this point (in case we're in state > 0).
            llvm::Value* fptr = builder_.CreateStructGEP(
                smStateStruct_, smSelf_, fit->second);
            llvm::Value* saved = builder_.CreateLoad(slotTy, fptr);
            // Only restore if state != 0 (first entry); use v if state=0.
            // For simplicity: always load from struct, then overwrite with init below.
            // (State 0: struct field is 0-initialized; override with init is correct.)
            // Actually: just DON'T restore — let the init below set the value.
            // The struct field will be set by the yield handler when saving.
            (void)saved;  // will be overwritten by init
        }
    }
    if (!slot) {
        slot = entryAlloca(slotTy);
        mapSuspendLocalSlot(declNode, slot);  // §27.5: the local is born here
    }
    locals_[declNode] = slot;
    // #4602 (§28.2, v0.338): this local's checked-mode scope-end release may
    // free its block (see collectCdFreeEligible). A state-machine local lives
    // in a frame with its own teardown, so it never qualifies.
    if (checkedDisposal_ && !(smStateStruct_ && smSelf_) &&
        cdFreeEligibleDecls_.count(static_cast<const void*>(declNode)))
        cdFreeEligibleSlots_.insert(slot);
    // CG-generic: record the concrete substitution for this local so that
    // method calls on it (e.g. sp2.GetFirst()) can recover the concrete type
    // args even when the sema type is still generic. Prefer the active
    // subst_ (set during field access), but fall back to
    // lastCallGenericSubst_ (set during method calls that return generic types).
    //
    // fix #9032 (§14.1, §27.5, v0.359): the map is keyed on the AST decl node,
    // which every instantiation of a generic body shares, so an earlier
    // instantiation's entry (`Use$spec` at T = string: {T -> ptr}) outlived its
    // function and was read back while lowering the NEXT emission of the same
    // body (the default `T`-placeholder one, whose subst_ is empty and so
    // never overwrote it). `f()` through `var f := lambda() => p` then lowered
    // as `call ptr` in the placeholder body's `i32`-returning lambda — an IR
    // verifier failure that depended only on which emission came first. A local
    // belongs to ONE emission: drop whatever a previous emission recorded.
    localGenericSubst_.erase(declNode);
    if (slotTy->isPointerTy()) {
        if (!subst_.llvmTypes().empty())
            localGenericSubst_[declNode] = subst_.llvmTypes();
        else if (!lastCallGenericSubst_.empty()) {
            localGenericSubst_[declNode] = lastCallGenericSubst_;
            lastCallGenericSubst_.clear();
        }
    }
    // fix #3421 (§4.7, v0.283) — DEFENCE IN DEPTH at the site that crashed.
    // `v` is void-typed here only if some producer hands back an LLVM `void`
    // value. `lowerExpr` now normalises every one of those to nullptr (§4.7: a
    // unit-typed expression HAS no lowered value, and the `()` literal has
    // always been lowered that way), so this is unreachable from a clean front
    // end. It stays because the failure mode it guards is the worst one
    // available: `CreateStore` with a `void` operand goes straight into
    // `DataLayout::getABITypeAlign`, which has no case for an unsized type and
    // reaches an `llvm_unreachable` that this libLLVM build compiles to `ud2` —
    // `bezelc` died with SIGILL, no diagnostic, no source location, nothing
    // telling the user what was rejected. A compiler that says it cannot beats
    // one that emits invalid IR, and beats one that traps by a wider margin.
    //
    // Severity::Error, UNLIKE the #2434 degrade note below it, and the
    // difference is not a matter of taste. #2434 is a Warning because its
    // population is real: #2434's own empirical lit-corpus check found six
    // currently-LEGAL programs reaching it (the §3/#605 permissive surface, the
    // `where T: new()` template stub), so an Error there is a false reject.
    // This guard's population is EMPTY by construction — no legal program can
    // present a void-typed lowered value once the producer normalises — which
    // is exactly the "ICE guard, fails the build, safe whatever it substitutes"
    // shape #2924 records as the reason it does not pin Error sites by name.
    // Nothing is silently shipped either way: `v` is cleared first, so the
    // branches below emit a well-formed zero-init rather than invalid IR, and
    // the Error stops the object from being written.
    //
    // `init` is necessarily non-null when this fires (a void value can only
    // come from lowering an initializer), so the report is guarded rather than
    // given a synthetic location; `v` is cleared either way, so no path reaches
    // the store below holding it.
    if (v && v->getType()->isVoidTy()) {
        if (init)
            ctx_.diagnostics().report(
                Severity::Error, init->span.begin,
                "internal: a local's initializer lowered to an LLVM `void` value, "
                "which has no size and cannot be stored (\xC2\xA7""4.7 "
                "\xE2\x80\x94 a unit-typed expression has no lowered "
                "value; every producer must report it as one) "
                "\xE2\x80\x94 #3421");
        v = nullptr;
    }
    if (v) {
        builder_.CreateStore(v, slot);
        // fix #6566 (§28.11 *The element slot policy*, v0.357): a local bound
        // from an array indexer-get of a string-embedding element holds its
        // own reference on the strings it copied out.
        bindCoOwnedArrayCopyOut(declNode, init, v, /*isDecl=*/true);
    } else if (slotTy->isPointerTy() && declType &&
               isStringTypeRefNonNull(ctx_.resolvedType(*declType))) {
        // #429 / §4.6: a `var s: string;` (no initializer) lowers to a `ptr`
        // slot. Zero-initialize it to null so a later reassignment's release-old
        // (lowerStringLocalReassign) reads null (a no-op) rather than garbage —
        // the slot starts owning "no string". DA (§7.9) still requires assignment
        // before use, so this null is never observed by user code.
        builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), slot);
    } else if (llvm::dyn_cast<llvm::ArrayType>(slotTy)) {
        // §15.1: inline arrays are zero-initialized when declared
        // without an initializer (like all locals with explicit type).
        builder_.CreateStore(llvm::ConstantAggregateZero::get(slotTy),
                             slot);
    } else if (!v) {
        // #2423: a last-resort safety net for any OTHER slot shape (a scalar,
        // a struct — e.g. the `{i1, i64}` layout of a nullable value-type
        // local — or any future case this function does not special-case)
        // when there is no value to store. Before this, such a slot's
        // `alloca` was left completely unwritten: declared once and later
        // loaded with whatever bytes happened to occupy that stack address —
        // a silent, non-deterministic uninitialized-stack read (confirmed via
        // `BEZEL_DUMP_IR=1` for the #2423 repro: the destination local's
        // alloca was declared and loaded but never stored to anywhere in the
        // function). `getNullValue` covers every LLVM type shape generically:
        // pointers (null), scalars (zero), and aggregates (zero-filled), so a
        // zero-initialized owned-pointer-bearing struct slot disposes nothing
        // (a moved-from/absent owned value), consistent with the existing
        // string-slot branch's reasoning above.
        //
        // `v == nullptr` here has TWO distinct causes that this branch must
        // tell apart (#2434):
        //   (a) `init == nullptr` — a declaration-only local (`var x: int;`,
        //       no initializer expression). This is common and legitimate
        //       under definite assignment (Appendix C.1): the slot's zero is
        //       never observed before a later assignment, and DA rejects any
        //       program that would read it first. Silent zero-init is the
        //       correct, unremarkable answer, exactly as the string/array
        //       branches above are silent for the same reason.
        //   (b) `init != nullptr` — an initializer EXPRESSION was present but
        //       `lowerExpr` (or a post-processing step such as
        //       `boxForTarget`/the IEnumerable-wrapping arms above) yielded
        //       no value. Codegen only runs once the front end is clean
        //       (`Driver.cpp` gates `emitModule`/`emitObjectFile` on
        //       `!diagnostics.hasErrors()`), so a program with an initializer
        //       that reaches here already passed sema.
        //
        // #2434 asked for a SIGNAL on case (b) instead of pure silence, and
        // suggested (but did not mandate) an internal-diagnostic idiom
        // matching this file's other "lowerExpr returned null" ICE guards
        // (e.g. the inline-array-literal-element and base-constructor-
        // argument arms above) — EXPLICITLY conditioned on first checking
        // EMPIRICALLY whether any current program legitimately reaches here,
        // since an unconditional Error would then turn a working compile
        // into a hard failure. That check was run (`scripts/agent_check.sh`'s
        // lit track, which covers the whole tests/lit corpus — the targeted
        // gtest filters alone would have missed this): reaching here is NOT
        // always a compiler defect. At least two DISTINCT, currently-
        // legitimate shapes hit case (b) today, both governed by this
        // language's PERMISSIVE typing story rather than any lowering bug:
        //   * §3 / #605's permissive "unknown member" acceptance on a
        //     receiver whose static type cannot carry a complete member set
        //     (`Object`, a primitive, or an unconstrained/under-constrained
        //     generic type parameter) — e.g. `var s := o.Anything();` for
        //     `o: Object`, or `x.ToString()`/`x.GetHashCode()` inside a
        //     method generic over an unconstrained `T` — which sema accepts
        //     BY DESIGN (tests/lit/sema/sema_unknown_member__object_typed_
        //     receiver_permissive.bzl,
        //     .../method_constraint_callsite_746__object_members_on_
        //     unconstrained_t_accepted_1078.bzl,
        //     .../sema_unknown_primitive_method_spec3_4__string_empty_
        //     still_accepted_1034.bzl) but for which codegen has no concrete
        //     member to dispatch to.
        //   * §14.1/§14.2's `where T: new()` generic constraint — `new T()`
        //     for an UNCONSTRAINED-CONCRETELY type parameter (observed in a
        //     method-level generic's body form that is not the call-site
        //     monomorphization) has no concrete type to construct
        //     (.../generic_default_new_constraint_864__part2_*_accepted.bzl,
        //     .../new_type_param_constraint_992__accept_method_level_with_
        //     new_constraint.bzl).
        // All 6 are pre-existing (predate this fix and #2423 both — this
        // fallback merely made them OBSERVABLE for the first time) "clean
        // compile, zero diagnostics" ACCEPT controls in the lit corpus, so an
        // unconditional Error here is exactly the false-reject the issue
        // warned against: it would turn 6 currently-green corpus programs
        // (and, by the same shape, presumably real user code using the same
        // permissive constructs) into hard compile failures for behavior
        // this language's type system already promises to tolerate. So the
        // signal is Severity::Warning, not Error: `DiagnosticEngine::report`
        // (support/Diagnostic.cpp) only increments `errorCount_` — hence
        // `hasErrors()` — for Severity::Error, and `Driver::
        // compileExecutableObject` prints EVERY diagnostic (any severity)
        // unconditionally before returning (src/driver/Driver.cpp, the loop
        // just after the codegen block), so a Warning here is fully visible
        // on stderr without failing the build — "degrade to zero, but say
        // so" without the false-reject an Error would cause. (A regression
        // lit test pins this: it recompiles the §3/#605 Object-permissive
        // shape above and asserts the compile still exits 0 WHILE this
        // warning's text is now present on stderr, where before this fix it
        // was silent.)
        //
        // Guarded on `!ctx_.diagnostics().hasErrors()` for MESSAGE QUALITY
        // (not safety, now that this is a Warning): `lowerExpr` also has
        // "not yet implemented" sites that return nullptr AFTER already
        // reporting their OWN specific Error — e.g. the unhandled-`in`-
        // expression-form fallback (LlvmBackend_Exprs.cpp, "not yet
        // implemented: codegen for this `in` expression form"), reachable
        // from `var x := a in b;` for an operand shape none of that
        // dispatch's branches cover. Stacking this generic warning on top of
        // an already-specific, already-fatal Error would be redundant noise
        // that also mislabels an explained "not yet implemented" limitation
        // as "internal: …". The guard only suppresses THIS diagnostic, never
        // the zero-init store below.
        // ── THREE OUTCOMES, and why THIS order (#2915 + #2935) ──────────────
        //
        // "The initializer produced no lowered value" is not one situation but
        // three, and they must be told apart before anything is reported:
        //
        //   (a) NOTHING IS WRONG — the type's representation simply has no
        //       value. #2915: `()` lowers to LLVM `void`, so a unit-typed
        //       initializer legitimately has no `llvm::Value`. Exempt, silent.
        //   (b) SOMETHING IS DEFINITELY WRONG — #2935: a member call on a
        //       BUILT-IN receiver that neither sema nor codegen could make
        //       sense of. Located Error.
        //   (c) EVERYTHING ELSE — the §3/#605 permissive surface. The
        //       pre-existing #2434 Warning, which must stay a Warning (see the
        //       corpus analysis above).
        //
        // ORDER: (a) is tested first because it is the only one of the three
        // that says "this site is not a degrade at all"; (b) and (c) both
        // presuppose that something failed. Asking "did anything fail?" before
        // "how loudly do we say so?" is the reading that survives a new
        // representation being added later.
        //
        // ⚠ THE ORDER IS PROVABLY IMMATERIAL HERE, which is worth stating so
        // nobody re-derives it under pressure: (a) requires
        // `ctx_.exprType(init)` to be NON-null and of `Kind::Unit`, and (b)
        // requires `ctx_.exprType(call)` — the SAME node, since (b) only fires
        // when `init` IS the call — to be null. An expression cannot both have
        // a unit type and have no type, so the two conditions are DISJOINT and
        // no expression can be claimed by both, in either order.
        //
        // ⚠ WHAT THAT DISJOINTNESS DOES *NOT* BUY, measured rather than
        // assumed — and the reason (b)'s wording is what it is. It would be
        // natural to conclude that a UNIT-returning built-in member call is
        // therefore (a)'s business and can never reach (b). It is not, because
        // sema does not type such a call UNIT — it does not type it AT ALL:
        //
        //     var x := sender.Send(42);   // ChannelSender<int>, stdlib §6.9
        //
        // has no sema type, is not rejected by sema, and lands squarely in (b).
        // Rejecting it is CORRECT (`Send` yields nothing, so it cannot
        // initialize a local; before this it silently zero-initialized `x`) —
        // but an earlier wording of (b) said "no member `Send` on built-in type
        // `ChannelSender`", which is FALSE: `Send` is documented and
        // implemented. The diagnostic below therefore states only what is
        // actually known at this point — the call produced no value — and
        // offers BOTH readings, instead of asserting the member does not exist.
        //
        // ── (b), in full ────────────────────────────────────────────────────
        // fix #2935 (stdlib closed surfaces; language spec §3/#605, v0.240):
        // ONE shape reaching this degrade is never legitimate, and it is the
        // shape #2935 reports — the initializer is a MEMBER CALL ON A BUILT-IN
        // RECEIVER. `r.TotallyBogusMember(1, 2)` on a `Random` compiled clean
        // and evaluated to 0; #2935 was found by writing `Random.NextInt(1, 3)`
        // (the real stdlib §2.7 API is `Next(min, max)`) and having the
        // compiler accept it. A plain user typo silently becoming a plausible
        // numeric 0 is the worst outcome available, and it composes with #2922
        // and #2921 into memory-unsafety rather than mere wrongness.
        //
        // WHY THIS SITE AND NOT THE CODEGEN DISPATCH FALLTHROUGH. That is
        // where "no lowering exists" is known, and it was the first version of
        // this fix — but measuring it against the whole lit corpus refuted it:
        // `lowerCallExpr` returns nullptr BOTH for "no arm lowered this" and
        // for "an arm lowered it and the result is unit"
        // (`tryLowerChannelAndDomainCall`'s `Send` arm emits a real
        // `bz_channel_sender_send` and then returns nullptr — #2963), so a
        // check there false-rejected five green lit programs. This site adds
        // the missing half of the property: a LOCAL DECLARATION DEMANDS A
        // VALUE. A unit-returning method can never legitimately initialize a
        // local, so here — unlike at the dispatch fallthrough — "produced no
        // value" is unambiguously a defect. The same conjunction is applied at
        // the §21.7-protected `return expr;` site (LlvmBackend_Stmts.cpp); the
        // three OTHER value-demanding degrades are deliberately NOT covered,
        // for reasons measured rather than assumed — see that site. (Both
        // residuals are filed as #2966: those three sites, and the same typo
        // written as a bare statement — `r.TotallyBogusMember(1, 2);` — which
        // has no value-demanding consumer at all and stays silent.)
        //
        // The receiver test reads `sema::isBuiltinTypeName` (through the
        // shared `builtinReceiverOfMemberCall`) — the thin predicate over the
        // `builtinTypeArity` table that DEFINES which names resolve to a type
        // with no user `TypeDecl` — rather than restating the three receiver
        // names #2935 lists. That registry is the source collection the
        // population actually comes from, so a built-in added later is covered
        // without an edit here; the three-name list was already too small when
        // written (probing all 18 built-in receivers for this fix found FIVE
        // that accepted a bogus member: also `OwningBuffer<T>` and
        // `CancellationTokenSource`).
        //
        // None of the six §3/#605 permissive programs #2434's own corpus check
        // catalogs is affected: their receivers are `Object` (a Primitive
        // TypeRef), a USER interface, or an unconstrained type parameter —
        // none is a registry built-in — and `new T()` is not a member call.
        //
        // ── (a), in full ────────────────────────────────────────────────────
        // fix #2915 (§4.7): a UNIT-typed initializer is exempt for the same
        // reason as its #2491 return-path twin — `()` lowers to LLVM `void`,
        // so having no lowered value IS the type's representation, not a
        // lowering failure. (`var u: () := ();` stores nothing into the
        // one-byte placeholder slot #1619 substitutes, which is correct: there
        // is exactly one unit value, so no byte pattern distinguishes it.) An
        // `Object`-typed target no longer reaches here at all — boxForTarget
        // now supplies the box above.
        const sema::TypeRef* initTy = init ? ctx_.exprType(*init) : nullptr;
        const bool unitInitializer =
            initTy && initTy->kind == sema::TypeRef::Kind::Unit;
        std::string initMember, initAppliedMember;
        const std::string builtinRecvName =
            unitInitializer ? std::string()
                            : builtinReceiverOfMemberCall(init, &initMember,
                                                          &initAppliedMember);
        // fix #2974 (§11.7/§12.5, stdlib §6.8, v0.240): (b)'s `new` sibling —
        // the initializer is a construction of a BUILT-IN that produced
        // nothing. Same site, same "a local declaration demands a value" half
        // of the property; see unconstructedBuiltinNewName for why it needs no
        // sema conjunct. Tested after (b) only because the two are structurally
        // disjoint (a CallExpr is not a NewExpr), so the order cannot matter.
        const std::string builtinNewName =
            (unitInitializer || !builtinRecvName.empty())
                ? std::string()
                : unconstructedBuiltinNewName(init);
        if (unitInitializer) {
            // (a) — nothing to report.
        } else if (!builtinRecvName.empty() &&
                   !ctx_.diagnostics().hasErrors()) {
            ctx_.diagnostics().report(
                Severity::Error, init->span.begin,
                "`" + initMember + "` on built-in type `" + builtinRecvName +
                "` produced no value, so it cannot initialize this local. `" +
                builtinRecvName + "` has no user declaration, so its member "
                "surface is exactly what the standard library documents for "
                "it: either `" + initMember + "` is not on that surface (a "
                "misspelling), or it is documented but yields nothing here "
                "(#2935 \xE2\x80\x94 if it is documented and should yield a "
                "value, it is unimplemented, #2457)" +
                builtinMemberChainNote(initMember, initAppliedMember));
        } else if (!builtinNewName.empty() &&
                   !ctx_.diagnostics().hasErrors()) {
            ctx_.diagnostics().report(
                Severity::Error, init->span.begin,
                unconstructedBuiltinNewNote(builtinNewName,
                                            "initialize this local"));
        } else if (init && !ctx_.diagnostics().hasErrors() &&
                   !emittingGenericTemplateBody_ &&
                   isBuiltinTextWriterTypeRef(
                       declType ? ctx_.resolvedType(*declType) : initTy)) {
            // narrow #7792 second fix-forward (stdlib §7.4, v0.355): a zero
            // `TextWriter` slot is descriptor 0, so the degrade below would
            // make every later write go to standard input (MEASURED on
            // 225833d4, review probe u05). Never degrade one: sema rejects
            // each shape known to reach here, and any other is an error too.
            ctx_.diagnostics().report(
                Severity::Error, init->span.begin,
                "this `TextWriter` initializer has no representation in this "
                "compiler (it failed to lower to a stream descriptor), so it "
                "is rejected rather than degraded to descriptor 0 "
                "(stdlib \xC2\xA7""7.4, #7792; #2434)");
        } else if (init && !ctx_.diagnostics().hasErrors() &&
                   // fix #7257 (§14.1, §3.6 rule 2, v0.344): in the
                   // UNSPECIALIZED generic TEMPLATE body the initializer is
                   // written against the ABSTRACT type parameter, whose
                   // member surface is not known here — `x[0]` on a bare `T`
                   // has no indexer to lower to, `x.ToString()` on a bare `T`
                   // has no method to dispatch to. The template body is not
                   // an instantiation: §3.6 rule 2 evaluates every generic
                   // requirement PER INSTANTIATION, at the instantiation
                   // site (§14.1 *Instantiation and its site*), and the
                   // instantiation is what the LIVE call binds — the
                   // specialization (`buildSpecializedMethodFn`, which
                   // CLEARS this flag) or the inlined instantiation with the
                   // substitution bound. What the ABSTRACT body fails to
                   // lower says nothing about any instantiation's result, so
                   // #2434's diagnostic — whose stated purpose is to expose a
                   // lowering failure that CAN MATTER — has nothing to expose
                   // here. The established precedent is #6757's gate in
                   // LlvmBackend_Exprs.cpp, which lowers the dead template's
                   // value SILENTLY on the same flag.
                   //
                   // THE ZERO-INITIALISED SLOT IS UNCHANGED: the store below
                   // is outside this branch, so the template's local is still
                   // deterministically zero-initialized. Only the REPORT is
                   // suppressed, and only in the template body — every other
                   // lowering failure (including the LIVE specialization's
                   // own degrade, which is reported from the specialization
                   // where the flag is clear) keeps #2434's warning.
                   //
                   // ⚠ THE ONE EXCEPTION, measured rather than assumed: an
                   // IMPORTED generic method of a non-generic class is NOT
                   // dead across a module boundary — the importer binds the
                   // erased template itself (#6907), so the template body IS
                   // the live code there. The flag cannot distinguish that
                   // case (it is a fact about the IMPORTING module, not about
                   // the body being emitted), so this suppression also silences
                   // the template's warning in that one shape. The wrong
                   // answer that shape can produce is a PRE-EXISTING defect
                   // of the erased-template dispatch path (reported by the
                   // more specific #2477), NOT of this site; `narrow #7257`
                   // records it.
                   !emittingGenericTemplateBody_) {
            ctx_.diagnostics().report(
                Severity::Warning, init->span.begin,
                "internal: lowerLocalDecl's initializer expression failed "
                "to lower to a value for this local's slot (degraded to a "
                "zero-initialized value) — #2434");
        }
        builder_.CreateStore(llvm::Constant::getNullValue(slotTy), slot);
    }
    // §28.3 / §28.10 (v0.180, #1978): a `var y := owned x;` / `using var y :=
    // owned x;` binding marker (#1962) MOVES a named owned source into this new
    // binding. NULL the source slot at the transfer — exactly as the #1918
    // user-method / #1955 ctor arg-lowering transfers do — so the null-guarded
    // unwindOnly disposal is exactly-once for the source `x` (which
    // UnwindIneligibleWalker now leaves ELIGIBLE, #1978): a throw that PRECEDES
    // this binding still finds `x` live and disposes it once (fixes the #1978
    // leak), while a throw AFTER the transfer finds the null source slot and
    // skips it (no double-free with the new binding's own unwind disposal).
    // nullTransferredOwnedLocalSlot self-gates to exactly the slots the walker
    // keeps eligible (a plain `var` owned local or an `owned` parameter), so the
    // `eligible ⟹ nulled` invariant stays EXACT; every other initializer is a
    // no-op here. // per §28.3 v0.180 #1978
    //
    // fix-forward #9461 / §28.3 / §28.8 / §28.10 (v0.360): the binding-position
    // TRANSFER of a named owned source is ONE transfer spelled TWO ways — the
    // #1962 `owned` binding marker (`var y := owned x;` / `using var y := owned
    // x;`) and its §28.3.7 `move` spelling (`var y := move x;` / `using var y
    // := move x;`). §28.8.1 (v0.360) on the identifier-operand form: "`move
    // x` — `x` a named local binding, an `owned` parameter … — is the same verb
    // at a named operand: [K3.4]'s marked transfer", and the ownership pass
    // treats the `move` initializer as "a genuine ownership adoption: `b`
    // becomes the sole owner". So the `move` spelling needs the SAME null the
    // marker spelling got.
    //
    // THAT ASYMMETRY WAS THE #9461 DEFECT. The marker form nulled the source
    // here; the `move` form did not, so an `owned` COLLECTION parameter
    // adopted by `using var hold := move x;` kept its §28.3.10 exception-path
    // cover AND still held the container in its slot: on the throw edge the
    // adopting local's scope-end disposal freed the container and the
    // parameter's cover freed it AGAIN (ASan double-free in `bz_array_free`).
    // With the null written here, the cover is null-guarded and the two edges
    // are each exactly-once: a throw BEFORE the transfer finds the parameter
    // live and disposes it (the #3036 property), a throw AFTER it finds the
    // null slot and skips it (the #9461 property). The cover must NOT be
    // dropped instead — `UnwindIneligibleWalker`'s verdict that the slot was
    // consumed is FLOW-INSENSITIVE (it cannot tell that the throw precedes
    // the transfer, or is on a path that never reaches it), so dropping the
    // cover leaks the container on those edges.
    //
    // THE ONE EXCEPTION, measured rather than assumed: the null may only be
    // written when the DESTINATION binding takes the obligation over (a
    // COLLECTION binding — see `bindingTakesCollectionDisposal`). The three
    // COLLECTION-INTERFACE heads (ICollection / IReadOnlyCollection /
    // IOwningCollection) are the one collection family whose binding has NO
    // disposal of its own, so for those the SOURCE's cover is the sole
    // disposer and the null would leak the container. Every other family keeps
    // the base behaviour of the `move` spelling (no null at all), so the gate
    // can only ever RESTORE base behaviour — it can never introduce a new
    // double free.
    //
    // The source is passed UNWRAPPED (the `move` operand) because
    // `nullStateMachineOwnedParamCapture` reads an IdentifierExpr — a
    // state-machine parameter's real home is its FRAME capture slot, and the
    // frame's terminal-state disposal must skip the transferred value too.
    if (v && init)
        // LOCALDECL-ONLY: a §21.1 `const`'s `owned` marker (`const y := owned
        // x;`) is rejected by sema before codegen (verified: "a const local
        // ... must not take an owned production"; LocalConstDecl also has no
        // initializerHasOwnedMarker field) — null here is correct, #3591.
        if (auto* ldNode = dynamic_cast<const ast::LocalDecl*>(declNode)) {
            if (ldNode->initializerHasOwnedMarker) {
                // The #1962 `owned` BINDING MARKER — unchanged (#1978). It
                // nulls the source unconditionally: the marker is NOT the
                // `move` expression, so `UnwindIneligibleWalker` does not
                // recognise it as a consume and leaves the source ELIGIBLE,
                // and the source's cover is live for the whole body.
                nullTransferredOwnedLocalSlot(init);
                // §29.8 / §30.1 (#973a): inside a state-machine body the
                // parameter's real home is the FRAME capture slot — the alloca
                // just nulled is a per-resume copy, and the frame's
                // terminal-state disposal reads the slot. Null it too, so a
                // CONDITIONALLY adopted `owned` parameter is disposed by the
                // frame only on the path that did not adopt it (the runtime
                // moved-from flag; see
                // common::stateMachineOwnedParamIsFrameNullable). A no-op
                // outside a state-machine body and for any parameter the frame
                // does not capture, and harmless when the adoption is
                // UNCONDITIONAL (the disposal loop already skips such a
                // parameter — sema never flags it) — so this store only ever
                // removes a double-free, never creates a leak.
                nullStateMachineOwnedParamCapture(init);
            } else if (const auto* moveInit =
                           dynamic_cast<const ast::UnaryExpr*>(init)) {
                // The §28.3.7 `move` spelling — fix-forward #9461.
                // `move x.f` / `move coll[i]` are the FIELD / SLOT forms
                // (§28.8.1's replacing move) — their operand is not a named
                // binding, and `nullTransferredOwnedLocalSlot` no-ops on them.
                if (moveInit->op != "move" || !moveInit->operand) { /* no-op */ }
                else if (!bindingTakesCollectionDisposal(ldNode)) {
                    // THE DESTINATION MUST TAKE OVER THE OBLIGATION. The null
                    // disarms the SOURCE's §28.3.10 cover, so it is only sound
                    // when the DESTINATION disposes the value itself. The
                    // question is `registerUsingDisposal`'s own: a COLLECTION
                    // binding registers a collection disposal (the concrete
                    // names, the LIST heads, the LINKED LIST / DICTIONARY
                    // families).
                    //
                    // The three COLLECTION-INTERFACE heads (ICollection /
                    // IReadOnlyCollection / IOwningCollection) are the ONE
                    // collection family with NO disposal of their own — the
                    // collection arms do not answer for them and the value's
                    // runtime backing is erased — so for those the SOURCE's
                    // cover is the SOLE disposer and must stay live. MEASURED
                    // (ASan/LSan, 200 iterations, `bezelc --sanitize=address`):
                    // `Take(x: owned ICollection<int>)` + `var y := move x;` +
                    // throw is CLEAN with the cover and LEAKS with the null
                    // (the container is freed by nobody) — the same shape
                    // through `using var` (the p04b probe).
                    //
                    // Every OTHER family keeps the BASE behaviour of the `move`
                    // spelling (no null at all): the CLASS arm's cover is
                    // already gated by the walker's verdict (the class twin is
                    // clean on the base), and the vtable-less builtins
                    // (Channel / Shared / Mutex / …) never nulled here either.
                    // A gate that only ever TURNS THE NULL OFF can therefore
                    // only restore base behaviour — never introduce a new
                    // double free.
                    //
                    // So the `move` spelling nulls the source exactly where
                    // the base DOUBLE-FREED (#9461): a COLLECTION binding
                    // adopting an `owned` collection parameter.
                } else {
                    // The source is passed UNWRAPPED (the `move` operand)
                    // because `nullStateMachineOwnedParamCapture` reads an
                    // IdentifierExpr — a state-machine parameter's real home is
                    // its FRAME capture slot, and the frame's terminal-state
                    // disposal must skip the transferred value too.
                    const ast::Expr* transferSrc = moveInit->operand.get();
                    nullTransferredOwnedLocalSlot(transferSrc);
                    nullStateMachineOwnedParamCapture(transferSrc);
                }
            }
        }
    // #422 / #429 / §4.6 / §28.9: reference-count this `var` string local. A +1
    // PRODUCER (string `+` / interpolation / range-slice) transfers its single
    // reference into the slot; a BORROW (any other string initializer) is
    // RETAINED so the slot owns an independent +1 (so a later field disposal /
    // overwrite that releases the same heap string cannot dangle this local — no
    // UAF). Either way, a NON-escaping local (proven by the escape walk) is
    // released at scope end. armStringLocalRefcount centralizes the decision and
    // only acts on the `var` string locals collectStringReleaseEligible
    // classified for THIS function (so it never fires on a non-string pointer
    // local). disposeStack_ is non-empty inside any lowered block body.
    if (v)
        armStringLocalRefcount(static_cast<const void*>(declNode), slot, v,
                               init);
    // fix #5253 (§4.6 / §7.9 / §28.9, v0.313): a NO-INITIALIZER `var s:
    // string;` / `var s: string?;` is a borrow candidate too (see
    // collectStringReleaseEligible): its slot starts null — owning nothing —
    // and every later `:=` / `??=` keeps it owning exactly one reference
    // (lowerStringLocalReassign / the `??=` retain, both admitted through
    // stringLocalSlotOwnsRef's stringBorrowAll_ arm). Arm the scope-end
    // release of the FINAL value when the escape walk proved it non-escaping;
    // there is nothing to retain at bind.
    else if (!init && slot && slotTy->isPointerTy() && !disposeStack_.empty() &&
             currentFn_ == stringReleaseEligibleFn_ &&
             stringBorrowRetainEligible_.count(
                 static_cast<const void*>(declNode))) {
        Disposal d{slot, nullptr};
        d.stringRelease = true;
        disposeStack_.back().push_back(d);
    }
    // fix #2900 / §28.9 / §28.3 (v0.240): an Object/interface-typed `var` local
    // whose initializer is a bare string-typed identifier is a string-aliased
    // slot — the Object slot must own its own +1 (the source `s` keeps its
    // own; both releases are sound). RETAIN at the bind site so the slot
    // points to an independently-referenced heap string, and register the
    // state-bit-gated bz_string_release as a Disposal{objectStringRelease} so
    // scope-end reclaims the alias's +1 — gated on the same conservative
    // escape walk the string-typed #2764 path uses (objectStringReleaseEligible_).
    // A `string` literal is an rc sentinel, so the retain is a no-op there; a
    // `+1` producer's `+1` is still in the source's slot (the retain is
    // independent), so both source and alias release independently — no
    // double-free, no leak, no UAF. Reassigned locals additionally get a state
    // bit so a plain `o := <non-string>` flips the slot out of the string
    // path (the box-vs-class discriminator's parallel for strings). Fires
    // only on Object/interface-typed `var` locals (the gate in
    // collectObjectStringReleaseEligible); other shapes are unaffected.
    if (v && v->getType()->isPointerTy() &&
        currentFn_ == objectStringReleaseEligibleFn_ &&
        objectStringBorrowAll_.count(static_cast<const void*>(declNode)) &&
        !objectStringLateLocals_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        // Retain: the Object slot now owns an independent +1.
        refs_->emitStringRetain(v);
        bool reassigned = objectStringReassignedLocals_.count(
            // LOCALDECL-ONLY: this set holds only AssignmentStmt TARGETS;
            // reassigning a §21.1 `const` is a compile error (verified:
            // rejected before codegen), so it can never hold a const's
            // identity — null/`.count(nullptr)`==0 is correct, #3591.
            dynamic_cast<const ast::LocalDecl*>(declNode)) != 0;
        llvm::AllocaInst* state = nullptr;
        if (reassigned) {
            state = entryAlloca(llvm::Type::getInt1Ty(llvm_));
            if (smStateStruct_) keepSlotInFrame(state);
            // Initializer is a string-typed identifier — the slot is a string.
            builder_.CreateStore(builder_.getInt1(true), state);
        }
        if (objectStringReleaseEligible_.count(
                static_cast<const void*>(declNode))) {
            Disposal d{slot, nullptr};
            d.objectStringRelease = true;
            d.objectStringReleaseState = state;
            disposeStack_.back().push_back(d);
        }
    }
    // fix #8598 (§28.9 / §8.6, v0.357): a LATE string-aliased slot — an
    // `Object`/interface-typed local whose own initializer is not a string (a
    // class instance, `null`, or none) and that a later `o := <string>`
    // makes hold a string (collectObjectStringReleaseEligible). It takes NO
    // reference at bind (what it holds now is not a string), so its state bit
    // starts FALSE; the reassignment site retains the string, releases a
    // displaced one, and sets the bit, so the scope-end release below drops
    // exactly the reference the slot holds last. Without it the reassignment's
    // retain had no release at all: a non-escaping, read-only alias leaked one
    // string per call where the pre-fix build was clean (review
    // r42-rev-m37-8598, probes d01 / d02 / d04 / c16 / d05 / d07). An escaping
    // alias registers no release and keeps its reference (the bounded leak).
    if (slot && currentFn_ == objectStringReleaseEligibleFn_ &&
        objectStringLateLocals_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        llvm::AllocaInst* state = entryAlloca(llvm::Type::getInt1Ty(llvm_));
        if (smStateStruct_) keepSlotInFrame(state);
        // A string minted for the slot is the slot's from the start.
        builder_.CreateStore(
            builder_.getInt1(v && isPlusOneStringProducer(init)), state);
        if (objectStringReleaseEligible_.count(
                static_cast<const void*>(declNode))) {
            Disposal d{slot, nullptr};
            d.objectStringRelease = true;
            d.objectStringReleaseState = state;
            disposeStack_.back().push_back(d);
        }
    }
    // fix #2115 / §28.9 / §35.4: a value-like choice local whose construction
    // mints a +1 string payload (e.g. `var a := Msg.Note("he" + "llo");`) owns
    // that payload with no other owner — the §35.3 construction path stores the
    // pointer raw, with no retain tracking, and registerOwningChoiceDisposal
    // skips value-like choices. Register a scope-end tag-switched string release
    // over the active case's string payload(s), gated on the escape walk's
    // non-escaping verdict (valueLikeChoiceStrReleaseEligible_) so a copied /
    // returned / captured / case-matched / reassigned local is never armed (a
    // second release through an alias would double-free). Mirrors the string-
    // local release arming just above; only acts on the value-like choice
    // locals collectStringReleaseEligible classified for THIS function.
    // fix #3416 (§21.1 / §28.9 / §35.4, v0.283): pass `declNode` STRAIGHT
    // THROUGH. It was `dynamic_cast<const ast::LocalDecl*>(declNode)`, which is
    // null for a §21.1 runtime `const` (ast::LocalConstDecl) — so the arming
    // bailed on its `!ld` guard even once the collector admitted the node, and
    // `const a := Msg.Note(p + "llo");` leaked its 38-byte payload string where
    // the `var` twin was clean. The callee now decodes both node kinds through
    // the shared `localDeclInitView`.
    if (slot && v)
        armValueLikeChoiceStrRelease(static_cast<const void*>(declNode), slot,
                                     declNode);
    // fix #4261 (§28.3, v0.298): for a lambda-typed local, lowerExpr just called
    // lowerLambda which saved/restored closureReleaseEligible_ (returning it to
    // the outer function's state — empty). The closure arm below needs declNode in
    // closureReleaseEligible_ to fire. Add it here, after lowerExpr returns,
    // but ONLY if the escape walk did NOT exclude this local (a reassignment
    // marks it escaped — lowerClosureLocalReassign's own release already handles
    // the displaced value; whether the FINAL value is released at scope end is
    // collectClosureReleaseEligible's verdict, fix #8480).
    if (dynamic_cast<const ast::LambdaExpr*>(init) &&
        closureReleaseEligible_.count(static_cast<const void*>(declNode)))
        closureReleaseEligible_.insert(static_cast<const void*>(declNode));
    // fix #8440 / fix #8479 (§27.5 / §28.9, v0.357): a closure local bound
    // from a borrowed read of another function value (`var cmp := g;`) takes
    // its OWN reference here. §28.9: "the type's lifetime is managed by the
    // runtime without user involvement" — the alias is a second name for the
    // value, so an overwrite of the SOURCE (#8479), an overwrite of the alias
    // (#8440) and the env destructor of a lambda that captured the alias
    // (#8478) each release a reference their own holder owns, never the
    // other name's. `closureAliasOwned_` is the
    // classification `collectClosureReleaseEligible` made; the same call put
    // the local on the producer walk, which is what releases this reference.
    // Deliberately NOT gated on `currentFn_ == closureReleaseEligibleFn_`:
    // the captured-cell overwrite has no such gate, and a reference taken in
    // a body whose release sites are off can only leak.
    // #9543: every function-typed local slot holds +1 — retain the
    // initializer (a producer's +1 stays with its statement temp) and release
    // at scope end; the escape analysis below only steers the capture cells.
    bool protoFnLocal = false;
    if (protoUniformFn() && slot && declNode && !disposeStack_.empty() &&
        slot->getAllocatedType()->isPointerTy()) {
        const sema::TypeRef* pt =
            declType ? ctx_.resolvedType(*declType)
                     : (init ? ctx_.exprType(*init) : nullptr);
        // An untyped `var q := hn?.M` (§27.6, §7.5): sema records no function
        // type for the `?.` method reference, and its value is the parked
        // join the reference formed. A specialization's `var t: T` at a
        // function `T` is a function-typed local like any other (§14.2).
        if (protoFnType(resolveTypeParamRef(pt)) ||
            (!declType && v && managedAs(initMv, v).parked() &&
             dynamic_cast<const ast::NullCondMemberExpr*>(init))) {
            protoFnLocal = true;
            if (v && v->getType()->isPointerTy()) {
                retainFnValue(managedAs(initMv, v));
                // #9543 lane B (§28.9, v0.361): a `Dequeue()` / `Pop()`
                // bind's move-out read is confirmed by the reference just
                // taken.
                //
                // #10584 (§28.9 / §28.11, v0.361): the same for a FUNCTION-
                // typed slot's reader in general: the reader has taken a
                // reference of its own, so the slot's reference goes back by
                // the rule (the read is confirmed through its `_tracked`
                // twin, which records no lend) instead of being withheld
                // while a plain copy is out — a leak, never a release.
                if (!confirmSeqFnTakeOut(v)) confirmFnSlotReadTaken(v);
            } else if (!v)
                builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                     slot);
            protoOwnedFnDecls_.insert(static_cast<const void*>(declNode));
        }
    }
    if (!protoFnLocal && v && v->getType()->isPointerTy() &&
        closureAliasOwned_.count(static_cast<const void*>(declNode))) {
        refs_->emitClosureRetain(v);
        // #9543 lane B (§28.9, v0.361): a `Dequeue()` / `Pop()` bind's
        // move-out read is confirmed by the reference just taken.
        confirmSeqFnTakeOut(v);
    }
    // #10546 (§28.9 / §28.11, v0.361): an `Object`-typed local bound from a
    // READ of a paired collection's element slot (`var o := st.Pop();`,
    // `var o := a[0];`) is a counted slot too: it takes a reference of its own
    // on a function-value occupant and releases it at its scope end (the pin).
    //
    // The reference is taken HERE, right after the bind, exactly as the
    // function-typed alias above takes its own: the read's confirmation
    // (`confirmFnSlotReadTaken`) must see the reader's own reference through
    // the read it confirms, so that the slot's reference goes back by the
    // rule (`bz_seq_objfn_let_go`) instead of as a lent one.
    //
    // #9543 lane C (§28.9, v0.361): `var o: Object := <function value>`.
    // fix #10254 (§28.9, v0.361): `var l := x._o;` over a kept field. A
    // `const` local's read is walked as `Use::Other`, which declines the
    // field, so it keeps the uncounted base answer.
    // LOCALDECL-DEBT: #9543 a `const` local keeps the base behaviour (no pin): never a release, only the pre-existing leak/borrow (§21.1)
    const auto* objViewLd = dynamic_cast<const ast::LocalDecl*>(declNode);
    armObjectCollReadPin(objViewLd, init, v);
    // #422 / #429 / §27.5 / §28.9: if this `var` closure (function-typed) local
    // was proven non-escaping and initialized by a +1 closure producer (a lambda
    // expression, a method reference, or a call to a user-defined closure-
    // returning method — #429 RETURN category), register a scope-end
    // bz_closure_release of its single producer reference. The slot holds
    // exactly that one reference (the cell `v` just stored); no other reference
    // exists (proven by the escape walk), so releasing it at scope end frees the
    // cell + its env block exactly once — no UAF, no double-free, and (per
    // §28.9) no captured value is touched (captures are borrows). Gated on
    // currentFn_ matching the analyzed function (a lambda/thunk body lowered
    // mid-function is not analyzed → its closure locals just leak, never
    // double-freed).
    //
    // fix #4425 (§27.5 / §28.9, v0.301): the prior `v &&` guard REQUIRED a
    // non-null init — `var f: () -> int;` (no init, just a typed annotation)
    // also enters `closureReleaseEligible_` via the no-init typed local path
    // (the candidates walker in `collectClosureReleaseEligible` runs it
    // through the escape walk
    // and, after the override extension this commit installs, arms release for
    // reassigned + never-called + not-returned + non-captured-cell locals),
    // but lowerLocalDecl's `v &&` guard rejected it because `v` was nullptr
    // at this site (no initializer value to store). The cell is allocated
    // LATER — at the `f := lambda(...)` AssignmentStmt lowering — but
    // disposeStack_ entries registered here run at SCOPE END, after every
    // assignment has executed. bz_closure_release is null-safe (verified
    // against the runtime header's `bz_closure_release`), so an armed
    // disposal on a still-null slot is a no-op, and
    // a non-null slot at scope end releases the cell exactly once — matching
    // the `var f := lambda()` shape the existing `v &&` guard already
    // accepted. The "no captured cell" guard inside this if-body stays sound:
    // a captured-cell slot would be in cellVars_ and the envdtor would own
    // the cell's release; the closureRelease disposal would double-free.
    // closureReleaseEligible_ is gated to non-captured-cell locals (via the
    // override's `!w.isCapturedCellSlot_` check), so the new
    // `v`-relaxed condition is exactly the same set of locals the existing
    // `v &&` guard accepted, plus the no-init typed case the prior guard
    // excluded.
    if (protoFnLocal) {
        // the cell frees consumeLastLambdaCapturedCells registers must run
        // AFTER this local's release (LIFO): register them first.
        if (currentFn_ == closureReleaseEligibleFn_ &&
            closureReleaseEligible_.count(static_cast<const void*>(declNode)))
            consumeLastLambdaCapturedCells();
        else
            lastLambdaCapturedCells_.clear();
        Disposal d{slot, nullptr};
        d.closureRelease = true;
        disposeStack_.back().push_back(d);
    } else if (currentFn_ == closureReleaseEligibleFn_ &&
        closureReleaseEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        // #429 / §27.5: register boxedCellFree BEFORE closureRelease so that
        // in reverse-iteration order (emitDisposals LIFO), closureRelease fires
        // FIRST, then boxedCellFree.
        //
        // Ordering is critical: closureRelease → bz_closure_release → envdtor
        // reads captured values through the cell.  Only after that is the cell
        // safe to free.  Registering boxedCellFree first in the forward list
        // means it appears earlier (lower index), so reverse iteration reaches
        // closureRelease (higher index) first, then boxedCellFree — correct.
        //
        // Safety rationale for boxedCellFree:
        //   (a) cellFreeEligible_ (pre-scan) guarantees the captured local is
        //       captured ONLY by non-escaping lambdas — no escaping lambda env
        //       holds a pointer to this cell past scope exit.
        //   (b) closureRelease fires FIRST (see ordering above), running the
        //       envdtor which reads all values through the cell; only then does
        //       boxedCellFree free the cell itself — no UAF.
        //   (c) free(null) is a no-op (POSIX); the guarded boxing path null-
        //       initialises the cell-holder alloca in the function entry block
        //       so a scope-exit free on a never-run guard is safe.
        //
        // OVER-DISPOSAL GUARD / fix for the six failing tests:
        //   Some captured variables have their OWN disposal entry in the same
        //   scope — most commonly a `using var` class-object entry (cls != null,
        //   dynamicDispose, etc.) that reads the OBJECT POINTER through the cell
        //   via boxedStorage(slot).  If we free the cell before that disposal
        //   fires, the disposal performs a UAF on freed memory when it dereferences
        //   the cell.  (Example: `using var r := new R()` followed by a non-
        //   escaping lambda that captures `r` — LIFO order makes closureRelease
        //   fire first (correct), then boxedCellFree would free the cell, then
        //   the using-var disposal tries to load r* through the now-freed cell.)
        //
        //   Fix: skip boxedCellFree for any cell whose cell-holder slot already
        //   appears in a "reads-through-the-cell" disposal in the current scope.
        //   A "reads-through-the-cell" disposal is any entry that is NOT purely
        //   a runtime-managed release (closureRelease, stringRelease, boxRelease,
        //   boxedCellFree) — i.e., any entry that calls boxedStorage(slot) to
        //   load the CONTENTS of the cell (using-var class/collection/dict/linked-
        //   list/dynamic/unwindOnly/subscription/...).  For those variables the
        //   cell must remain valid until THEIR disposal fires.
        //
        //   The cell will continue to leak (its prior contained-leak status is
        //   preserved); this is the correct sound choice per the PRIME DIRECTIVE.
        //
        // #2182: extracted into Emitter::consumeLastLambdaCapturedCells() so the
        // IIFE arm of lowerCall (`(lambda() => …)()` — no LocalDecl drives this
        // consumption) can run the SAME per-cell soundness checks after its
        // lowerLambda call. The helper clears lastLambdaCapturedCells_.
        consumeLastLambdaCapturedCells();
        Disposal d{slot, nullptr};
        d.closureRelease = true;
        // fix #8824 (§28.9 / §31.1, v0.359): see
        // closureReassignedKeptAtUnwind_.
        d.closureReleaseSkipOnUnwind = closureReassignedKeptAtUnwind_.count(
                                           static_cast<const void*>(declNode)) != 0;
        disposeStack_.back().push_back(d);
    } else {
        // #2182 / §28.3: a non-closure-local lowerLocalDecl that does not reach
        // the closureRelease arm above still owns lastLambdaCapturedCells_ if a
        // lambda was lowered as part of its initializer (e.g. `var x :=
        // (lambda() => h.S[0])();` — the IIFE result stored in x). The closure
        // arm consumes the vector; the non-closure arm must clear it too so the
        // next lowerLocalDecl in this scope does not reprocess stale cells.
        lastLambdaCapturedCells_.clear();
        // fix #8480 / fix #8479 (§28.9, v0.357): a closure local whose slot
        // owns its reference and whose value can also leave the frame
        // (`closureEscapingScopeEndRelease_`, see its declaration). The slot
        // owns one reference to whatever it holds — the bind's, then each
        // `lowerClosureLocalReassign` store's — and that reference is
        // released here, at scope end, on the normal and the unwind exit
        // alike. For an assigned-to local it used to be released right
        // after the local's first lexical call (the #4422 call-site
        // release), which freed a function value the slot went on naming;
        // for an alias there was no reference to release. No capture-cell
        // free is registered: the closure may outlive this scope, so its
        // cells stay with its env destructor. `bz_closure_release` is
        // null-safe (a no-init `var f: T;` slot that no path assigned).
        if (slot && currentFn_ == closureReleaseEligibleFn_ &&
            closureEscapingScopeEndRelease_.count(
                static_cast<const void*>(declNode)) &&
            !disposeStack_.empty()) {
            Disposal d{slot, nullptr};
            d.closureRelease = true;
            // fix #8824: see closureReassignedKeptAtUnwind_.
            d.closureReleaseSkipOnUnwind = closureReassignedKeptAtUnwind_.count(
                                               static_cast<const void*>(declNode)) != 0;
            disposeStack_.back().push_back(d);
        }
    }
    // fix #9740 / #9747 (§27.5 / §28.9, v0.360): the closure twin of #9696's
    // pending owner-scope release.
    if (slot && init)
        armClosureLocalPendingRelease(static_cast<const void*>(declNode), slot,
                                      init, declType);
    // fix #2714 (§27.5 / §28.9, v0.286): the producer-side fix for closure-
    // value calls — `var got := pick();` where `pick` is a lambda-typed local
    // is now admitted to `closureReleaseEligible_` (via
    // `isLambdaClosureReturnCall`), and the existing producer arm above has
    // armed its scope-end release. The borrow-side fields
    // (`closureBorrowAll_` / `closureBorrowRetainEligible_`) and helper
    // (`armClosureLocalRefcount`) are kept in place for future
    // borrow-initialized shapes (a closure-typed local whose init is neither
    // a producer nor a recognized return call, e.g. a field-then-call or a
    // complex expression), but are intentionally NOT invoked here: a
    // producer-bound local entering `closureBorrowAll_` would over-retain
    // (the producer's +1 is already in the slot, the +1 retain would leave
    // the cell at RC=2 and the scope-end release at RC=1 — a leak). The
    // producer-side path alone drains the #2714 measured leaks.
    // #422 / #2960 / §8.6 / §28.9: register managed box state for a
    // non-escaping Object/interface local that starts with, or later receives,
    // a known fresh box. The state bit describes the slot's CURRENT contents:
    // true for a box producer, false for a class/string/null reference. Plain
    // `:=` updates it after releasing a displaced box; scope exit consults it
    // before releasing the final value. This is the cardinal box-vs-class
    // discriminator: the pointer representations overlap, but a class source
    // stores false and therefore never reaches bz_box_release. An escaping or
    // unknown-Object-copy local is absent from boxReleaseEligible_ and remains
    // conservatively unmanaged.
    if (currentFn_ == boxReleaseEligibleFn_ &&
        boxReleaseEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        bool reassigned = boxReassignedLocals_.count(
            static_cast<const void*>(declNode)) != 0;
        llvm::AllocaInst* state = nullptr;
        if (reassigned) {
            state = entryAlloca(llvm::Type::getInt1Ty(llvm_));
            // fix #3417: `declNode` straight through — it was cast to
            // `const ast::LocalDecl*` here, which is null for a §21.1
            // LocalConstDecl. (A `const` can never be reassigned, so this
            // branch is unreachable for one; the cast is removed because
            // isPlusOneBoxProducer now decodes both node kinds itself.)
            bool startsBoxed = isPlusOneBoxProducer(declNode);
            builder_.CreateStore(builder_.getInt1(startsBoxed), state);
        }
        Disposal d{slot, nullptr};
        d.boxRelease = true;
        d.boxReleaseState = state;
        disposeStack_.back().push_back(d);
    }
    // #10584 (§28.9 / §28.11, v0.361): a local bound from a READ of a paired
    // collection's `Object`-typed element slot takes a reference of its own
    // (the pin) — the read is a "reference out", so the slot's reference may
    // go back while the reader still holds the value.
    //
    // The pin is armed BEFORE the box-borrow pin below: the read's
    // confirmation (`confirmFnSlotReadTaken`) must see the reader's own
    // retain through the read it confirms, and the box-borrow pin's runtime
    // box/class discriminator emits BRANCHES between the read and the
    // confirmation, which would leave the read unconfirmed (and the slot's
    // reference withheld — a leak, never a release).
    const bool objSlotReadPinned = armObjSlotReadPin(objViewLd, init, v);
    // fix #8444 (§28.9 / §8.6, v0.357): the local's own reference to a box of
    // unknown provenance (a box-storage field read, a call result, a copy).
    armBoxBorrowPin(declNode, declType, init, v);
    // fix-forward #9061 (§28.9, v0.359): the reference a minting call's
    // value carries (`var g := h.Get();`).
    // LOCALDECL-DEBT: #9061 the mint-pin arm reads a LocalDecl only; a `const` local over a minting call is not handled here (§21.1)
    armDynFnvalMintPin(dynamic_cast<const ast::LocalDecl*>(declNode), init, v);
    // #9543 lane C (§28.9, v0.361): `var o: Object := <function value>`.
    // fix #10254 (§28.9, v0.361): `var l := x._o;` over a kept field. A
    // `const` local's read is walked as `Use::Other`, which declines the
    // field, so it keeps the uncounted base answer.
    if (objSlotReadPinned) {
        // The reader's own reference is armed above (#10584); the base
        // `Object`-slot arms below would retain the value a second time.
    } else if (armObjectFieldReadPin(objViewLd, init, v)) {
    } else if (!armObjectFnvalLocalPin(objViewLd, declType, init, v) &&
               init) {
        const ast::Expr* src = fnObjectViewSource(init);
        if (isOwnedFnLocalRead(src) ? !fnLocalReleasedBeforeTheFlip(src)
                                    : fnJoinKeepsItsValue(*src))
            keepFnValueAtObjectSlot(managedAs(initMv, v),
                                    declType ? ctx_.resolvedType(*declType)
                                             : ctx_.exprType(*init),
                                    init);
    }
    // #9543 lane D (§28.9 / §30.5, v0.361): the scope-end release of the
    // reference a sharing `await` read took for this local.
    armSharedObjectAwaitPin(declNode, init);
    // #9543 lane D: and the reference a local bound from a counted field
    // keeps for the `return` that hands it to the `Task<Object>` result.
    armAsyncObjectReturnPin(declNode, declType, init, v);
    // #1003 / stdlib §5 / §28: if this `var` borrowing-`Array<T>` local was bound
    // to a fresh materializer (ToArray/Sorted/Reversed) and the escape walk proved
    // it never escapes its scope, register a scope-end bz_array_free of its single
    // producer reference (the array `v` just stored). The slot holds exactly that
    // one reference — the local is the sole owner of the fresh backing — so the
    // free runs exactly once per scope exit (on BOTH the normal and unwind path;
    // a given exit goes one way only) with no UAF (no escaping alias exists) and
    // no double-free (a `using var`/returned/moved/aliased local is excluded). The
    // backing is freed via the existing `collection` Disposal (bz_array_free); the
    // per-element disposer is null for value/class element borrows (only the
    // backing is reclaimed, §28.11) and the string-release thunk for
    // `Array<string>` (whose ToArray retained a +1/element — released symmetrically
    // here, no leak). Gated on currentFn_ matching the analyzed function (a lambda/
    // thunk body lowered mid-function is not analyzed → its array locals just leak,
    // never double-freed). A `using var` never reaches here — it is in neither
    // eligibility set and its disposal comes from registerUsingDisposal.
    if (v && currentFn_ == borrowingArrayFreeEligibleFn_ &&
        borrowingArrayFreeEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        Disposal d{slot, nullptr};
        d.collection = true;
        // Derive the per-element disposer from the collection's element type —
        // null for a borrowing value/class element (only the backing is freed),
        // the string-release thunk for the `Array<string>` co-owned-+1 case.
        // Mirror the using-var collection path (LlvmBackend_Setup.cpp ~6477).
        // fix #3591 (§21.1 / stdlib §5, v0.286): `declNode` read through the
        // shared `localDeclInitView` (mirrors the #2802/#3402 pattern this file
        // already applies to the candidate scan that populates
        // `borrowingArrayFreeEligible_` itself, LlvmBackend_Setup.cpp ~25355) —
        // that scan already admits a §21.1 `const` local, so this consumer must
        // decode both node kinds too. It was `dynamic_cast<const ast::LocalDecl*>
        // (declNode)`, always null for a `const`, so `rt`/`el` stayed null and
        // `const arr := src.ToArray();` on a `string` element type got NO
        // per-element release thunk — the backing bz_array_free still fired
        // (gated on `borrowingArrayFreeEligible_` alone, not on `ld`), but every
        // retained-+1 string element leaked. The `var` twin was unaffected (its
        // own dynamic_cast always succeeds).
        LocalDeclInitView declView = localDeclInitView(declNode);
        const sema::TypeRef* rt = nullptr;
        if (declView.type) rt = ctx_.resolvedType(*declView.type);
        if (!rt && declView.init) rt = ctx_.exprType(*declView.init);
        const sema::TypeRef* el =
            (rt && !rt->genericArgs.empty()) ? rt->genericArgs[0] : nullptr;
        ElementPolicy ep = elementPolicyFor(el, /*owningFamily=*/false);
        d.collectionElemDisposer = ep.disposerThunk;
        // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): a `string?` element is
        // the same §28.11 *runtime-managed reference* row as a `string` one
        // (§3.6's *Nullable forms* rule reads the element category of `V?` as
        // `V`, nullability stripped), so the array co-owns a +1 per element
        // and releases it here (`null` is the null-safe release no-op). The
        // `!nullable` gate was issue #9064 / #8485.
        if (!d.collectionElemDisposer &&
                ep.cat == ElementPolicy::Category::RuntimeManaged &&
                // fix #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): the
                // release half of the pair (the copy's bulk retain is the
                // take half — `emitArrayRetainStringsIfStringArray`) — the
                // ARRAY family's slot lifecycle is paired, so it reads the
                // SUBSTITUTED element type; the other kinds keep the
                // declaration-site reading (the STACK / QUEUE, issue #8453).
                isStringElementSlotPaired(rt, el)) {
            d.collectionElemDisposer = stringElementReleaseThunk();
        }
        // fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the FUNCTION-typed
        // twin — a function element is the same §28.11 *runtime-managed
        // reference* row (a shared-reference slot), so the materialized array
        // co-owns a +1 per cell and gives it back at the scope-end free. The
        // kind gate is the PAIRED one (`Array`); the element type is read
        // RESOLVED (§3.6 rule 2 / §14.1) so the take and the give-back agree.
        if (!d.collectionElemDisposer &&
            ep.cat == ElementPolicy::Category::RuntimeManaged &&
            rt && isFunctionElementSlotPaired(rt, el)) {
            d.collectionElemDisposer = functionElementReleaseThunk();
        }
        disposeStack_.back().push_back(d);
    }
    // fix #10748 (§28.9 / §28.11 / §15.4, v0.361): the SET and DICTIONARY
    // literal families' scope-end reclaim, on the path the DEGENERATE `??`
    // shape reaches — the general path.
    //
    // A borrowing `Set<T>` / `Dictionary<K,V>` literal local's backing is
    // "reclaimed with the instance" (§28.9 / §28.11), and the reclaim is
    // registered by the DIRECT-literal arm above (its own early-return path).
    // The `??` shape (`var s: Set<int> := null ?? [1, 2, 3];`) reaches this
    // general path instead, so the reclaim was never registered there and the
    // dict-backed backing (the bz_dict_t + its entries) leaked on every
    // iteration — the same defect #2142 / #2143 found for the direct form.
    //
    // `buildCollectionTempDisposal` derives the correct `bz_dict_free` wiring
    // (including the `Set<string>` dictStringKeys +1 release) from the
    // declared type — the SAME helper the direct-literal arm uses, so the two
    // paths cannot drift.
    if (v && !disposeStack_.empty() && declType) {
        LocalDeclInitView declView10748 = localDeclInitView(declNode);
        const sema::TypeRef* collTy10748 =
            declView10748.type ? ctx_.resolvedType(*declView10748.type)
                                : nullptr;
        if (collTy10748) {
            if (currentFn_ == setLiteralFreeEligibleFn_ &&
                setLiteralFreeEligible_.count(
                    static_cast<const void*>(declNode))) {
                disposeStack_.back().push_back(
                    buildCollectionTempDisposal(slot, collTy10748));
            } else if (currentFn_ == dictLiteralFreeEligibleFn_ &&
                       dictLiteralFreeEligible_.count(
                           static_cast<const void*>(declNode))) {
                disposeStack_.back().push_back(
                    buildCollectionTempDisposal(slot, collTy10748));
            }
        }
    }
    // fix #4308 sibling: a plain `var arr := xs.GroupBy(sel).ToArray()` proven
    // non-escaping holds the SOLE reference to the OWNING bz_array_t
    // lowerGroupByMaterialize returns (Calls3.cpp ~2485 — the static type is
    // `Array<IGrouping>` but the runtime bz_groupby_to_array result owns its
    // groupings, exactly like the `using var` OwningArray<IGrouping> path).
    // The borrowingArrayFreeEligible_ sibling block above would route this
    // through elementPolicyFor(el, false) and bz_array_free(arr, null) —
    // post-#4308 that returns ClassBorrow (null disposer), so every grouping
    // leaks. Register a separate owning-family disposal here that uses
    // elementPolicyFor(el, true) — the groupingFreeThunk branch, identical
    // to the `using var` OwningArray<IGrouping> scope-end free. Eligibility
    // comes from the same conservative escape walk the borrowing sibling
    // uses (collectBorrowingArrayFreeEligible). The walk is path-sensitive
    // like the borrowing sibling (the `arr.Add(<First()>)` argument-store
    // the test exercises is excluded by the path-sensitive AssignmentStmt
    // consume branch — exactly the reason the borrowing path also gates on
    // the escape-walk proof). For a non-escaping local the scope-end free
    // runs exactly once (no UAF, no double-free); an escaping local
    // (returned / captured / stored into a field) is excluded, and the
    // returned array then just leaks (safe direction, same as #1930's
    // groupingFreeEligible_ sibling). Mirrors the registration shape of
    // the borrowing block directly above — only the policy family flips
    // from `false` to `true`.
    if (v && currentFn_ == borrowingArrayFreeEligibleFn_ &&
        groupByToArrayFreeEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        Disposal d{slot, nullptr};
        d.collection = true;
        LocalDeclInitView declView = localDeclInitView(declNode);
        const sema::TypeRef* rt = nullptr;
        if (declView.type) rt = ctx_.resolvedType(*declView.type);
        if (!rt && declView.init) rt = ctx_.exprType(*declView.init);
        const sema::TypeRef* el =
            (rt && !rt->genericArgs.empty()) ? rt->genericArgs[0] : nullptr;
        ElementPolicy ep = elementPolicyFor(el, /*owningFamily=*/true);
        d.collectionElemDisposer = ep.disposerThunk;
        disposeStack_.back().push_back(d);
    }
    // #1028: a plain `var d := src.ToDictionary(...)` proven non-escaping holds the
    // sole reference to a fresh `owned Dictionary<K,V>`. Reclaim it at scope end via
    // bz_dict_free — the dict-backed analog of the #1003 array reclaim above. Per
    // stdlib §5 the borrowing chain owns the dict (the table, its key bytes, and the
    // value-box storage), NOT the value objects, so the per-value disposer is null —
    // matching the #1013 ownerless-temp dict reclaim (freeUnboundOwnedBorrowingArray
    // Temp's dict branch). A `using var` is excluded at collection time (its disposal
    // comes from registerUsingDisposal) so this never doubles with it; the escape
    // walk excludes any returned/moved/aliased/captured local so the free is
    // exactly-once (no UAF, no double-free). Gated on currentFn_ matching the
    // analyzed function (a lambda/thunk body inherits no eligibility → just leaks).
    if (v && currentFn_ == dictMaterializerFreeEligibleFn_ &&
        dictMaterializerFreeEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        Disposal d{slot, nullptr};
        d.dict = true;
        // #9543 lane A (§28.9 / §28.11, v0.361; stdlib §5): the one exception
        // to the null value disposer. A function VALUE of a borrowing
        // `Dictionary<K, F>` is a paired slot, and `ToDictionary` takes a
        // reference of the slot's own for each value it stores (the
        // `ToDictionary` lowering in LlvmBackend_Calls3.cpp), so the free
        // gives each back.
        {
            LocalDeclInitView dv = localDeclInitView(declNode);
            const sema::TypeRef* dt = nullptr;
            if (dv.type) dt = ctx_.resolvedType(*dv.type);
            if (!dt && dv.init) dt = ctx_.exprType(*dv.init);
            if (isDictFnValueSlotPaired(dt))
                d.dictValueDisposer =
                    fnSlotReleaseThunk(FnSlotSink::DictionaryValue);
        }
        disposeStack_.back().push_back(d);
    }
    // fix #3880 / §29.1 / §28.9 / §28.11: a plain `const`/`var` bound to
    // `<expr>.TakeCurrent()` on a builtin owning enumerator, at a dict-backed
    // result type (Dictionary<K,V>, or a dict-eligible Set<T>) proven non-
    // escaping — the DICT-BACKED sibling of the #1003 array reclaim above
    // (isFreshTakeCurrentDictBackedLocal / takeCurrentDictFreeEligible_).
    // Unlike dictMaterializerFreeEligible_'s ToDictionary()-result reclaim
    // just above (which assumes a null per-value disposer — the borrowing
    // chain never owns ToDictionary's values, per stdlib §5), the value
    // TakeCurrent() hands over here is whatever the SOURCE collection
    // actually built (e.g. a `Dictionary<int,string>` populated by `.Add`),
    // so the value/element disposer must be derived from the local's own
    // resolved type, not assumed null. `buildCollectionTempDisposal` is the
    // existing (slot, TypeRef) → Disposal helper that already derives the
    // correct bz_dict_free wiring (including the Set<string> dictStringKeys
    // +1 release and any record/string value disposer) from a TypeRef — the
    // SAME helper the CollectionLiteralExpr Set/Dict-literal arms above and
    // the owned-parameter auto-drop path (~L19203) already reuse, so this
    // stays correct for every K/V/element combination without re-deriving
    // the dispatch a fourth time.
    if (v && currentFn_ == takeCurrentDictFreeEligibleFn_ &&
        takeCurrentDictFreeEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        LocalDeclInitView declView = localDeclInitView(declNode);
        const sema::TypeRef* rt = nullptr;
        if (declView.type) rt = ctx_.resolvedType(*declView.type);
        if (!rt && declView.init) rt = ctx_.exprType(*declView.init);
        if (rt)
            disposeStack_.back().push_back(buildCollectionTempDisposal(slot, rt));
    }
    // #1930 / stdlib §5 / §28.9: a plain `var g := <src>.GroupBy(sel).First()/…`
    // (a bare-GroupBy element-returning terminal) proven non-escaping holds the SOLE
    // reference to the returned grouping — the terminal already reclaimed the sibling
    // groups + the outer array (bz_groupby_free_groups_except), keeping only this
    // one. Reclaim it at scope end via bz_grouping_free (the grouping analog of the
    // #1003 array reclaim / #1028 dict reclaim above). The escape walk excludes any
    // returned (statically a borrow → rejected)/captured/added-to-collection/aliased
    // local, so the free is exactly-once (no UAF, no double-free with an owner that
    // took the grouping). bz_grouping_free is null-safe (an *OrNull empty result is
    // null). Gated on currentFn_ matching the analyzed function (a lambda/thunk body
    // inherits no eligibility → the grouping just leaks, never double-freed).
    if (v && currentFn_ == groupingFreeEligibleFn_ &&
        groupingFreeEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        Disposal d{slot, nullptr};
        d.grouping = true;
        disposeStack_.back().push_back(d);
    }
    // fix #3720 / stdlib §5 / §4.8: a plain `var`/`const fe := d.First()/…`
    // over a STRING-keyed Dictionary/SortedDictionary, proven non-escaping,
    // holds the SOLE reference to the rebuilt `bz_string*` Key
    // (LlvmBackend_Calls.cpp's isDict block). Release it at scope end via
    // `dictEntryKeyRelease` (GEP field 0 off `slot` — the local's own 2-field
    // `{K,V}` struct alloca — + `bz_string_release`, LlvmBackend_
    // Disposal.cpp's `emitDisposals`). Gated on currentFn_ matching the
    // analyzed function (a lambda/thunk body inherits no eligibility → the
    // rebuilt Key just leaks, never double-freed), mirroring every other
    // consumer of this eligibility family.
    if (v && currentFn_ == dictEntryKeyReleaseEligibleFn_ &&
        dictEntryKeyReleaseEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        Disposal d{slot, nullptr};
        d.dictEntryKeyRelease = true;
        // fix #8232 (stdlib §5 / §4.8, v0.355): §5's `ElementAtOrNull` forms
        // its `T?` at a dictionary's ELEMENT type, so the local's slot holds
        // the NULLABLE synthetic entry (the tagged `{i8 hasValue; {K, V}}`
        // struct) and the Key sits one level down, in the payload.
        d.dictEntryKeyReleaseNullable = dictEntryLocalIsNullable(init);
        disposeStack_.back().push_back(d);
    }
    // fix #6470 / §28.11 *Collection element ownership*, stdlib §4.8 (v0.338):
    // the STRING-V sibling of the registration just above — a plain `var`/
    // `const e := d.First()/.Last()/.Single()/.ElementAt(i)` over a
    // `Dictionary<K,string>`, proven non-escaping, holds the SOLE reference
    // to the +1 LlvmBackend_Calls.cpp's isDict block now mints on the entry's
    // field 1 (added in the same commit: the terminal retains the decoded
    // value so the returned entry's Value is the CALLER's reference rather
    // than a borrow of the receiver's `e.val`, which in turn lets the table
    // free discharge the value column in full instead of declining it).
    // Release field 1 at scope end via `dictEntryValueRelease` (GEP field 1 +
    // `bz_string_release`, LlvmBackend_Disposal.cpp's `emitDisposals`). Both
    // halves of that contract must land together — the mint alone is a leak,
    // and this discharge alone has nothing to discharge. Gated on
    // currentFn_ matching the analyzed function (a lambda/thunk body lowered
    // mid-function inherits no eligibility → the minted +1 just leaks, never
    // double-freed), mirroring every sibling in this family. An ESCAPING local
    // is likewise never registered (the walk excludes it), so the +1 leaks
    // there too — §28.3's stated safe direction.
    if (v && currentFn_ == dictEntryValueReleaseEligibleFn_ &&
        dictEntryValueReleaseEligible_.count(static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        Disposal d{slot, nullptr};
        d.dictEntryValueRelease = true;
        // fix #8232 (stdlib §5 / §4.8, v0.355): the nullable sibling of the
        // Key flag above -- the Value sits at field 1 of the nullable's
        // `{K, V}` payload.
        d.dictEntryValueReleaseNullable = dictEntryLocalIsNullable(init);
        disposeStack_.back().push_back(d);
    }
    // fix #6288 (§37.8, §9.7, v0.387): a local that holds a record value
    // counts the strings in it, for as long as it lives.
    if (aggregateTy) holdLocalAggregate(declNode, aggregateTy, v);
    // fix #1747 / §28.9 / §9.7 / §28.3: if this plain `var` RECORD local was
    // bound from a record-returning CALL (`var p := Mk()`) and proven
    // NON-escaping by the conservative escape walk
    // (recordCallResultReleaseEligible_), register a scope-end release of
    // each string field (the recordStringFields Disposal). fix #2448 / §9.7
    // (v0.235): no callee-side retain mints this +1 (#2453 removed the
    // never-wired `emitRecordStringFieldRetains` this comment used to
    // credit) — `recordCallResultReleaseEligible_` itself only admits a
    // local whose initializer is PROVABLY a fresh, alias-free construction
    // (isFreshRecordConstructionOfExactType / isProvablyFreshRecordFactoryMethod
    // below), so each string field's value already carries whatever +1 it
    // had at construction and this local is provably its sole owner: this
    // single release balances that construction-time +1 (no double-free, no
    // UAF). Gated on currentFn_ matching the analyzed
    // function (a lambda/thunk body lowered mid-function is not analyzed
    // → its record locals just leak, never double-freed). disposeStack_ is
    // non-empty inside any lowered block body.
    //
    // fix #4266 (§9.7 / §28.9): `v` is the LOWERED INITIALIZER's value
    // (`init ? lowerExpr(*init) : nullptr` above) and is null for a
    // "declare, then assign" candidate (`var outer: P;` has no
    // initializer at all — its value arrives later, via the AssignmentStmt
    // collectRecordCallResultReleaseEligible independently proved fresh).
    // Requiring `v` here was never load-bearing for THIS arm (the body
    // below never reads `v`; it recovers the type from `declType`, which a
    // no-init declaration still carries) — it was simply always true for
    // every pre-#4266 candidate, which is exclusively `var p := <call>;`-
    // shaped. `recordDeclareThenAssignSite_.count(declNode)` is the
    // precise membership test for the new shape, so the `v ||` widening
    // admits ONLY declNodes collectRecordCallResultReleaseEligible itself
    // already vetted — no broader than `recordCallResultReleaseEligible_`
    // itself already gates two lines down.
    if ((v || recordDeclareThenAssignSite_.count(
                   static_cast<const void*>(declNode))) &&
        currentFn_ == recordCallResultReleaseEligibleFn_ &&
        recordCallResultReleaseEligible_.count(
            static_cast<const void*>(declNode)) &&
        // #9203: only an owning face gave the copy references to release.
        (!slotReadCall || owningReturns_->takeBound(slotReadCall)) &&
        !disposeStack_.empty()) {
        // Recover the record TypeSymbol from the declared annotation, or
        // — for an inferred `var p := Mk()` — from the initializer's
        // exprType (the same fallback the eligibility pass uses).
        const sema::TypeSymbol* recTs = nullptr;
        const sema::TypeRef* tr = nullptr;
        if (declType) tr = ctx_.resolvedType(*declType);
        if (!tr && init) tr = ctx_.exprType(*init);
        if (tr && isRecordWithStringFieldsTypeRef(tr))
            recTs = tr->declaration;
        if (recTs) {
            Disposal d{slot, recTs};
            d.recordStringFields = true;
            // fix #3945 (§9.7 / §28.9 / §14.1, v0.294): carry the full
            // per-instantiation TypeRef (`tr`, e.g. `Box<string>`) through
            // to the eventual release — `recTs` (`Box`'s bare TypeSymbol)
            // alone loses the substitution a bare-type-parameter field
            // needs resolved at release time. See the Disposal::clsRef
            // comment (LlvmBackend_impl.hpp).
            d.clsRef = tr;
            disposeStack_.back().push_back(d);
        }
    }
    // fix #8964 (§9.7 / §28.9 / §28.3, v0.359): the CLOSURE twin of the
    // `recordStringFields` registration just above — if this plain `var`
    // RECORD local was bound from a provably-fresh construction whose
    // FUNCTION-TYPED argument is a +1 closure PRODUCER, and the conservative
    // escape walk proved it non-escaping (recordClosureReleaseEligible_),
    // register a scope-end release of every function-typed component (the
    // recordClosureFields Disposal).
    //
    // WHY. The construction-site store (buildRecordValue's positional-field
    // store) is a BARE store, so the component ALIASES the closure producer's
    // cell: the +1 the producer minted is the RECORD's to discharge (§28.9 —
    // every heap object is disposed exactly once). Before this fix nothing
    // discharged it — a record with a function-typed component and no string
    // component never even got a `recordStringFields` Disposal — so every
    // construction leaked the whole 64-byte cell (issue #8964: 200
    // constructions leaked 12800 B / 200 objects under ASan/LSan).
    //
    // WHY IT IS SAFE. The admission proves (a) the argument was a +1 PRODUCER
    // (never a borrow another binding owns), and (b) the local never escapes
    // — so the release frees the cell exactly once (no double-free) and no
    // live binding is left dangling (no UAF).
    //
    // It is a SEPARATE registration (not a widening of the one above) because
    // the two are gated by DIFFERENT ownership proofs: the string walk is
    // admitted by the string arm of the freshness proof, the closure walk by
    // its function-typed arm. A local may satisfy one and not the other, and
    // merging them would let a release fire on a local that never passed the
    // matching proof (an over-release).
    if ((v || recordDeclareThenAssignSite_.count(
                   static_cast<const void*>(declNode))) &&
        currentFn_ == recordClosureReleaseEligibleFn_ &&
        recordClosureReleaseEligible_.count(
            static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        const sema::TypeRef* tr = nullptr;
        if (declType) tr = ctx_.resolvedType(*declType);
        if (!tr && init) tr = ctx_.exprType(*init);
        // #9543 lane G (§28.9 / §9.7, v0.361): a proof that admitted a
        // function-typed local read holds only if the construction's store
        // (lowered just above, as `v`) took a reference for every such read
        // — the same `isOwnedFnLocalRead` question protoRecordAdopt asked.
        // Otherwise the component is a bare alias and the release would give
        // back a reference the record never took: decline (a leak).
        bool fnLocalReadsTaken = true;
        if (auto fr = recordClosureFnLocalReads_.find(
                static_cast<const void*>(declNode));
            fr != recordClosureFnLocalReads_.end()) {
            fnLocalReadsTaken = v != nullptr;
            for (const ast::Expr* e : fr->second)
                if (!isOwnedFnLocalRead(e)) fnLocalReadsTaken = false;
            if (!fnLocalReadsTaken)
                recordClosureReleaseEligible_.erase(
                    static_cast<const void*>(declNode));
        }
        // #10028 (§28.9 / §9.7, v0.361): the same for the BORROWED reads the
        // proof admitted: the release is registered only if the
        // construction's store took a reference for every one
        // (recordTakenFnArgsDone_). A construction lowered on a path that
        // does not ask protoRecordAdopt leaves a bare alias: decline.
        if (auto br = recordClosureBorrowedReads_.find(
                static_cast<const void*>(declNode));
            br != recordClosureBorrowedReads_.end()) {
            if (!v) fnLocalReadsTaken = false;
            for (const ast::Expr* e : br->second)
                if (!recordTakenFnArgsDone_.count(e)) fnLocalReadsTaken = false;
            if (!fnLocalReadsTaken) {
                recordClosureReleaseEligible_.erase(
                    static_cast<const void*>(declNode));
                // and no later lowering of the construction takes a
                // reference this declined local would never give back.
                for (const ast::Expr* e : br->second)
                    recordTakenFnArgs_.erase(e);
            }
        }
        if (fnLocalReadsTaken && tr && isRecordWithClosureFieldsTypeRef(tr)) {
            Disposal d{slot, tr->declaration};
            d.recordClosureFields = true;
            // the per-instantiation TypeRef (e.g. `Box<() -> int>`), the
            // closure twin of the string path's `clsRef` — it carries the
            // substitution a bare-type-parameter component needs resolved at
            // release time.
            d.clsRef = tr;
            disposeStack_.back().push_back(d);
            // #9543 lane G: a store over one of its components owns too.
            recordClosureReleaseRegistered_.insert(
                static_cast<const void*>(declNode));
        }
    }
    // #9543 lane G (§9.7 / §28.9, v0.361): a COPY of a record local whose
    // closure release the escape walk admitted (`var c := b;`, marked in
    // `recordClosureCopyRetain_`). The copy above is a bit-copy (§9.7), so
    // each function-typed component of `c` names the cell `b`'s names. `b`'s
    // components are +1 slots (§28.9; §28.3.11 K8.1): a store over one
    // releases the value it displaces, and `b`'s scope-end release gives the
    // rest back. For the copy to stay valid across either, its components
    // are +1 slots too: take a reference per component here, and register
    // the same scope-end release (and the same store discipline,
    // `recordClosureReleaseRegistered_`). The walk that marked `c` proved it
    // non-escaping with no component read, by the rules it applied to `b`.
    //
    // The references are taken even where the release cannot be registered
    // (no dispose scope): then they leak, which is the direction that never
    // dangles.
    if (v && currentFn_ == recordClosureReleaseEligibleFn_ &&
        recordClosureCopyRetain_.count(static_cast<const void*>(declNode))) {
        if (const sema::TypeRef* tr =
                retainableRecordClosureCopyType(declNode)) {
            emitRecordClosureFieldRetains(slot, tr);
            if (!disposeStack_.empty()) {
                Disposal d{slot, tr->declaration};
                d.recordClosureFields = true;
                d.clsRef = tr;
                disposeStack_.back().push_back(d);
                recordClosureReleaseRegistered_.insert(
                    static_cast<const void*>(declNode));
            }
        }
    }
    // fix #9628 (§35.3 / §28.9 / §28.3, v0.360): the value-like CHOICE twin of
    // the record closure registration just above. A `var` choice local bound
    // from a construction whose FUNCTION-TYPED payload argument is a +1 closure
    // PRODUCER owns that cell (the §35.3 construction store is a bare store,
    // so the payload aliases the producer's rc=1 cell), and the conservative
    // closure-payload escape walk proved it never escapes
    // (valueLikeChoiceClosureReleaseEligible_). Register the scope-end
    // tag-switched release of the active case's function-typed payload
    // cell(s). Gated on currentFn_ matching the analyzed function (a lambda /
    // thunk body lowered mid-function is not analyzed: its locals just leak,
    // never over-release). A SEPARATE registration from the string one
    // (armValueLikeChoiceStrRelease): the two releases are admitted by
    // different ownership proofs, and a local that passed only one must be
    // released only by that one.
    if (v && slot && currentFn_ == valueLikeChoiceClosureReleaseEligibleFn_ &&
        valueLikeChoiceClosureReleaseEligible_.count(
            static_cast<const void*>(declNode)) &&
        !disposeStack_.empty() && !emittingDisposerBody_) {
        if (const sema::TypeRef* crt =
                valueLikeChoiceLocalMintsClosurePayload(declNode);
            crt && crt->declaration) {
            Disposal d{slot, nullptr};
            d.valueLikeChoiceClosureRelease = true;
            d.valueLikeChoiceClosureReleaseRef = crt;
            disposeStack_.back().push_back(d);
        }
    }
    // fix #2428 / §9.8 / §28.9 / §35.4: if this plain `var` VALUE-LIKE CHOICE
    // local was bound from a call to the type's own SYNTHESIZED Deserialize
    // factory (`var v := Msg.Deserialize(d);`) and proven NON-escaping by the
    // conservative escape walk (valueLikeChoiceCallResultReleaseEligible_),
    // register a scope-end release of every string reachable from the active
    // case (choiceStringFields Disposal — #2425's arbitrary-depth walker).
    // #2115 only recognized a DIRECT choice-case-construction initializer
    // (`Msg.Text(...)`); a call that ITSELF constructs and returns the same
    // shape (the synthesized Deserialize's body) was never recognized — this
    // is #1747's own record-call-result precedent, applied to choices.
    // Gated on currentFn_ matching the analyzed function, mirroring every
    // other eligibility-set consumer in this function.
    if (v && currentFn_ == valueLikeChoiceCallResultReleaseEligibleFn_ &&
        valueLikeChoiceCallResultReleaseEligible_.count(
            static_cast<const void*>(declNode)) &&
        !disposeStack_.empty()) {
        const sema::TypeRef* tr = nullptr;
        if (declType) tr = ctx_.resolvedType(*declType);
        if (!tr && init) tr = ctx_.exprType(*init);
        tr = resolveTypeParamRef(tr);
        if (tr && !tr->nullable && tr->kind == sema::TypeRef::Kind::Named &&
            tr->declaration &&
            tr->declaration->kind == ast::TypeDeclKind::Choice &&
            choiceHasStringFields(tr->declaration)) {
            Disposal d{slot, tr->declaration};
            d.choiceStringFields = true;
            disposeStack_.back().push_back(d);
        }
    }
    // #9543 (§37.8, §15.1, v0.375): an inline array of strings releases its
    // slots when its scope ends, whatever initialised it (`holdsStringSlots`);
    // one declared with no initialiser holds defaults until it is assigned.
    // A frame-resident local keeps its references (a leak): a frame's end
    // does not run this release yet. A record or choice element keeps the
    // walk-gated release of #4296 until the aggregate step of #9543.
    {
        const sema::TypeRef* tr = nullptr;
        if (declType) tr = ctx_.resolvedType(*declType);
        if (!tr && init) tr = ctx_.exprType(*init);
        if (holdsStringSlots(tr)) {
            if (!smStateStruct_) registerInlineArrayRelease(slot, tr);
        } else if ((v || inlineArrayStringDeclareThenAssignSite_.count(
                             static_cast<const void*>(declNode))) &&
                   currentFn_ == inlineArrayStringCallResultReleaseEligibleFn_ &&
                   inlineArrayStringCallResultReleaseEligible_.count(
                       static_cast<const void*>(declNode)) &&
                   !disposeStack_.empty() && tr && !tr->nullable &&
                   tr->kind == sema::TypeRef::Kind::InlineArray &&
                   inlineArrayElementCarriesString(tr)) {
            registerInlineArrayRelease(slot, tr);
        }
    }
}


// fix #7960 (§28.8.1 / §28.3 / §28.6, v0.357): a `move X` initializer is an
// OWNERSHIP SOURCE for the iterator-format binding it initialises. §28.8.1: a
// `move` transfers the obligation to the destination, and the SOURCE is left
// moved-from (its own scope-end disposal is skipped), so the destination is the
// single remaining disposer. Without this arm the destination registered no
// disposal and the transferred enumerator frame leaked. The operand may carry a
// postfix `!` (`move h.En!`); the test reads only the outer `move`.
//
// A move source is NOT necessarily an iterator frame. §8.1 lets a user class
// implement `IEnumerator<T>` / `IEnumerable<T>`, and such a value reaches an
// interface-typed slot RAW (class vtable, Dispose at slot 2, §28.2) — the
// decl-site guard `rawUserClassInBuiltinInterfaceSlot` cannot see it, because
// the `move` operand's static type is the interface, not the class. The
// iterator format's blind slot-1 dispatch on such a value jumps into the class's
// `itmap$` global (MEASURED: SEGV in `itmap$M.MyE` for `using var m := move e;`,
// `var m := move e;` and `using var m := move h.En!;` over a `new MyE()`). So a
// move-sourced binding registers the RUNTIME class-or-iterator discriminator
// (`iterEnumOrClassDispose`, §29.2 slot-0 self-reference), as the #7961
// `owned` parameter arm does, unless the decl-site coercion minted a frame.
static bool initIsMoveOfOwned(const ast::Expr* init) {
    auto* ue = dynamic_cast<const ast::UnaryExpr*>(init);
    return ue && ue->op == "move" && ue->operand;
}

// fix #8255 / #11318 (§25 / §36.1 / §29.2 / §29.11, v0.377): does this
// initializer CALL a method?
//
// §25: "Operators are declared as `public static` methods using the `operator`
// keyword." So `using var q := b + 5;` CALLS the operator, exactly as
// `using var q := Bag.P(b, 5);` calls the method — and the obligation rules
// that read the initializer (does it produce a FRESH iterator-format source
// object this binding owns?) must read both.
//
// Before this, the two `ownsSource` sites (the plain-`var` claim in
// `registerIterableSourceDisposal` and the `using var` claim in
// `registerUsingDisposal`) each spelled "the initializer is a CallExpr" — a
// shape an operator use does not have — so a fresh iterator frame produced by
// a user OPERATOR was never claimed and the frame leaked (MEASURED: `using
// var q := b + 5;` over `operator +(a: Bag, b: int): owned IEnumerable<int>`
// leaked 9600 B in 200 allocations — one frame per evaluation — while the
// same body as a static method was clean).
//
// ONE helper, so the plain-`var` claim and the `using var` claim cannot drift
// apart — the #3419 shape.
static bool initCallsAMethod(const sema::SemaContext& ctx,
                             const ast::Expr* init) {
    if (!init) return false;
    if (dynamic_cast<const ast::CallExpr*>(init))
        return !common::lendsOwnedIterable(*init, ctx);
    return sema::userOperatorSymbol(ctx, init) != nullptr;
}

bool Emitter::registerIterableSourceDisposal(const ast::Node* declNode) {
    // fix #3640 (§21.1 / §29.11 / §27.5 / §29.2): widened from
    // `const ast::LocalDecl*` to `const ast::Node*` so a §21.1 runtime `const`
    // (ast::LocalConstDecl) at an IEnumerable<T>/IOwningEnumerable<T> head — a
    // BORROW, which §21.1 explicitly admits — is recognized identically to the
    // plain `var` spelling. The init/type/isUsing triple is read through
    // `Emitter::localDeclInitView` (#3402's shared authority for both kinds) so
    // the §6b drift the family's previous instance (#2802/#3375/#3402/#3416/
    // #3417/#3427/#3614) cannot recur: widening to a second decl kind goes
    // through the ONE predicate that knows both.
    //
    // The dual dynamic_cast at the top — `ldAsDecl` is consumed by the
    // `rawUserClassInBuiltinInterfaceSlot` call near the end of this
    // function; `lcAsConst`'s RESULT is intentionally discarded, but its
    // PRESENCE in this scope satisfies
    // `scripts/check_localdecl_only_walkers.py`'s scope-pairing check
    // (every `LocalDecl` cast in a function must be paired with a sibling
    // `LocalConstDecl` cast in the same scope, or the script counts the
    // bare site against the ratchet) without widening
    // `rawUserClassInBuiltinInterfaceSlot`'s own signature. Without it the
    // trailing `rawUserClassInBuiltinInterfaceSlot` call would push this
    // file's bare-site count from 9 to 10 — a `--force` rise, which this
    // run's standing rule (R10-C, R11-C) forbids.
    const ast::LocalDecl* ldAsDecl =
        dynamic_cast<const ast::LocalDecl*>(declNode);
    (void)dynamic_cast<const ast::LocalConstDecl*>(declNode);
    LocalDeclInitView view = localDeclInitView(declNode);
    // fix #7594 (§17.8 / §29.2, v0.350): the bound spelling of a `!` source.
    // `var e := h.Mk()!;` / `var e := f.E!;` classify exactly as `var e :=
    // h.Mk();` / `var e := f.E;` — "over a named owned binding, `x!` is
    // therefore classified by its position exactly as the bare read `x` is" and
    // "if `x` is owned ... `x!` is owned" — so the producer / property-read
    // shape is the operand of the bang. Every `init` read below (isCall /
    // isNew, the property-read mint keys in `propReadIterWrappedExprs_`, the
    // interface-dispatch predicate) names the same node the bare spelling
    // names, which keeps the claim equal to the mint by construction.
    const ast::Expr* init = peelForInSourceBang(view.init);
    const ast::Type* declType = view.type;
    // §29.11 (#943): only a plain `var` (using-vars are handled by
    // registerUsingDisposal) initialised from an expression. `localDeclInitView`
    // reports `isUsing=false` for a `const` since a `const` is never
    // `using var`, so checking view.isUsing here uniformly covers both decl
    // kinds — the `const` arm can only reach this function for a non-`using`
    // binding.
    if (!init || view.isUsing || disposeStack_.empty())
        return false;
    auto it = locals_.find(declNode);
    if (it == locals_.end()) return false;

    // The local's effective type: the explicit annotation if present, else the
    // initializer's inferred type. A re-iterable, vtable-backed source has a
    // declaration-less Named type whose name is exactly "IEnumerable" or
    // "IOwningEnumerable" — the only declaration-less iteration types the for-in
    // builtin path drives through the iterator vtable (slot-1 Dispose). Richer
    // interfaces (IList/IReadOnlyList/...) keep the array-backed protocol and are
    // not vtable objects, so they are excluded by the exact name match.
    const sema::TypeRef* tr = nullptr;
    if (declType) tr = ctx_.resolvedType(*declType);
    if (!tr) tr = ctx_.exprType(*init);
    if (!tr || tr->kind != sema::TypeRef::Kind::Named)
        return false;
    if (tr->declaration)
        return false;
    std::string_view name;
    if (tr->astNode && tr->astNode->name && !tr->astNode->name->parts.empty())
        name = tr->headName();
    else if (!tr->importedName.empty())
        name = tr->importedName;
    // fix #1268 / §29.3 + §30.7: the ASYNC iterable heads join the list. Since
    // #1268 the `await for` desugaring acquires a per-loop enumerator through
    // vtable slot 4 and no longer disposes a NAMED source at loop end (that was
    // what made a second `await for` over the same bound local a use-after-free),
    // so — exactly as for the synchronous heads — the source object's single
    // disposal is this scope-end one. When the source hands back ITSELF
    // (`Task.WhenEach`, whose enumerable and enumerator are one object) the loop
    // likewise leaves it alone, so this remains the only disposal there too.
    // fix #3419 (§29.2, v0.283): read the shared head classifier.
    // fix #9781 (stdlib §5 `IOrderedEnumerable<T>`; §28.3 / §28.9, v0.360): a
    // named `IOrderedEnumerable<T>` holds the same owning vtable-backed
    // snapshot an `IEnumerable<T>` local holds (the decl-site drain,
    // `drainLazyPipelineToOwnedIEnumerable`), so it owes the same scope-end
    // slot-1 Dispose. The head was missing here, and the #2992 guard reported
    // the hole on every such local: the snapshot array and its wrapper leaked.
    if (!common::isIterFormatEnumerableHead(name) &&
        name != "IOrderedEnumerable")
        return false;

    // Only the local that OWNS the freshly produced source object is disposed
    // here. The owning initializer is a producer expression: a CallExpr (a yield
    // iterator method, `P.Seq()`), a NewExpr (a user class wrapped into the
    // IEnumerable form), or an identifier/member whose value is WRAPPED at this
    // decl site (`var seq: IEnumerable<int> := someArray;` — wrapArrayAs/
    // wrapUserClassAsIEnumerable allocate a fresh wrapper struct that this local
    // owns). A bare identifier/member initializer whose value is ALREADY an
    // IEnumerable (`var b := a;`) is an ALIAS — the aliased local already owns and
    // disposes the object, so registering disposal here too would double-free.
    //
    // fix #3384 (§28.6 / §29.2 / §28.3, v0.283): ask the DECL-SITE wrap-creator
    // what it actually did instead of re-deriving it. `lowerLocalDecl`'s §29.2
    // coercion reports every frame it minted for this decl in
    // `iterFormatWrappedDecls_` (#2975's `v != preIterWrap` self-report), and
    // `lowerStmt` runs that coercion IMMEDIATELY before this registration, so
    // the report is exact and current at this point.
    //
    // The predicate that stood here was a second, independent spelling of the
    // coercion's admissible (declared head × initializer family) grid, and the
    // two had DRIFTED — the same "duplicated classification predicate drifts
    // from the predicate it mirrors" defect class as #3392 and #3355. The
    // coercion admits declared head `IEnumerable` OR `IOwningEnumerable` over
    // Array/OwningArray/OwningBuffer/Stack/OwningStack/Queue/OwningQueue
    // (#1177), Set/OwningSet (#1069), (Owning)LinkedList (#1177), a lazy LINQ
    // pipeline (#1911) and a user class (#552); this claim admitted only the
    // `IEnumerable` head over `Array`, `Set`/`OwningSet` and a
    // declaration-carrying init. Every mint outside that narrow re-spelling was
    // therefore minted and never claimed, and nothing else frees a wrapper
    // frame — the source collection's own binder disposes the BACKING, not the
    // wrap. MEASURED on d05399c, 50 executions of `var e: IEnumerable<Item> :=
    // a;` over a `using var a := new OwningArray<Item>()`: 1600 bytes leaked in
    // 50 allocations under LSan (32 B per `{vtable, arr, idx, esz}` borrowing
    // frame); the `IOwningEnumerable<Item>` twin leaked 1200 bytes in 50
    // allocations (24 B per `{vtable, arr, pending}` draining frame, #3385's
    // `wrapArrayAsIOwningEnumerator`); Stack, Queue and LinkedList sources at
    // the `IEnumerable<int>` head each leaked 1600 bytes in 50 allocations. An
    // `Array<int>` and a `Set<int>` source — the two families the old
    // re-spelling did admit — were clean, which is what identified the drift.
    //
    // CLAIM ⊆ MINT, by construction: the set is written at exactly one site,
    // under the coercion's own `v != preIterWrap` observation, and is cleared
    // there whenever the coercion declines (so a decl lowered once per generic
    // instantiation cannot inherit an earlier WRAPPED verdict). Every frame this
    // claim now covers is a fresh `calloc` the coercion performed for THIS decl,
    // and the slot-1 Dispose it registers is the frame's own: the borrowing
    // wraps (`wrapArrayAsIEnumerable`, `wrapStackAsIEnumerator`,
    // `wrapLinkedListAsIEnumerable`, `wrapNestedArrayAsIEnumerable`) free only
    // `self`, and `wrapArrayAsIOwningEnumerator` frees `self` plus an
    // advanced-but-untaken pending it owns per §29.1 — none of them frees the
    // source backing, so no source binder is double-freed. The OWNING wraps do
    // free a backing, but never a backing another name holds:
    // `wrapOwnedArrayAsIEnumerable` / `wrapOwnedStackAsIEnumerator` /
    // `wrapOwnedLinkedListAsIEnumerable` are minted only for a `new` initializer
    // — bound to no other name by construction — and were already claimed here
    // through `isNew`; `drainLazyPipelineToOwnedIEnumerable` frees the array
    // `bz_lazy_to_array` freshly allocated for it, not the source (its Set arm
    // was already claimed through the old `initIsSet`, and its lazy-pipeline arm
    // through `isCall` whenever the pipeline is spelled inline). The one shape
    // this widening newly hands an owning Dispose is a lazy pipeline reached
    // through an IDENTIFIER (`var lz := xs.Select(f); var e: IEnumerable<int> :=
    // lz;`), and there too the freed array is the drain's own fresh allocation:
    // MEASURED clean under ASan+LSan, with the iterated values intact, for
    // `var lz := a.Select(lambda(x) => x + 1); var e: IEnumerable<int> := lz;`
    // over 20 iterations.
    bool wrappedHere = iterFormatWrappedDecls_.count(declNode) != 0;
    // fix #8255 / #11318 (§25 / §29.2 / §29.11, v0.377): a CALL initializer —
    // a call to a method, or a USE of a user OPERATOR (§25 makes an operator
    // a `public static` method, so both name a method and both produce a
    // fresh frame the same way). The ONE helper, shared with the `using var`
    // claim in `registerUsingDisposal`.
    bool isCall = initCallsAMethod(ctx_, init);
    bool isNew = dynamic_cast<const ast::NewExpr*>(init) != nullptr;
    // fix #10808 (§4.6 / §5.1 / §29.2 / §28.3; stdlib §9.6, v0.363): a
    // `string` initializer at the `IEnumerable<char>` head is coerced into a
    // vtable-backed enumerator frame by the SHARED coercion authority
    // (`boxForTarget` → `wrapStringAsIEnumerable`), and that coercion runs
    // BEFORE `lowerLocalDecl`'s `preIterWrap` self-report — so the report
    // does not see the frame and this claim would not be made. Without it
    // the frame (and the materialized code-point array it owns) leaks once
    // per declaration.
    //
    // The claim is the local's own: the slot holds the WRAPPER (not the bare
    // string), and the wrapper's slot-1 Dispose frees the frame and the
    // materialized array exactly once (§28.2: every heap object is disposed
    // exactly once). The predicate is the SOURCE/TARGET pair, which is what
    // decides the coercion — the wrap is unconditional for that pair, so the
    // claim can never be made over a slot that holds a bare string (whose
    // slot-1 dispatch would be a wild read).
    bool stringEnumSource = isStringToCharEnumerableCoercion(tr, init);
    // fix #7960 (§28.8.1, v0.357): `move X` transfers the obligation here.
    bool ownsSource =
        isCall || isNew || wrappedHere || stringEnumSource ||
        initIsMoveOfOwned(init);
    // fix #9781 (§28.3 / §28.6, v0.360): for the `IOrderedEnumerable<T>` head
    // admitted above, claim ONLY a frame this decl's coercion minted (the
    // owning drain of an ordered query, `iterFormatWrappedDecls_`) or a moved
    // owner. A CALL initializer is not evidence of a fresh frame here: a
    // method may hand back the snapshot its `IOrderedEnumerable<T>` parameter
    // borrows (`PassThrough(seq) => seq`), and claiming that alias freed the
    // caller's snapshot twice (MEASURED: heap-use-after-free in
    // `bz$arrenumown$i32$Dispose` on the #4178 grid). Such a local keeps the
    // pre-#9781 behaviour (no claim).
    if (name == "IOrderedEnumerable")
        ownsSource = wrappedHere || initIsMoveOfOwned(init);
    // fix #2769 / §29.2 / §23.3 / §28.9: a BLOCK-BODIED property read of an
    // iterator-format interface (IEnumerable<T>/IOwningEnumerable<T>/
    // IAsyncEnumerable<T>/IOwningAsyncEnumerable<T>) MINTING a fresh WRAPPER
    // frame inside the getter call — the #2703 representation path
    // (wrapAsIEnumerableForTarget at the body return) wraps an Array/Set/
    // LinkedList/class into a vtable-backed enumerator and returns it. The
    // local bound here owns that frame; without this arm the wrapper leaks
    // (the for-in sees a LocalSymbol and registers no loop-end dispose). An
    // auto-property / field read of an already-existing IEnumerable mints
    // nothing and stays un-owned. // per #2769, #2703
    //
    // fix #6405 (§29.2 / §28.2 / §28.3 / §23.3, v0.338): the shape was a
    // SYNTACTIC presence test — "there IS a block getter" — and that is not
    // the mint. `wrapAsIEnumerableForTarget` DECLINES whenever the returned
    // value already carries the declared head, and a block-bodied
    //
    //     property Seq: IEnumerable<T> get do return _seq; end; end Seq;
    //
    // over an `owned _seq: IEnumerable<T>` field is exactly that: the body
    // hands back the HOLDER'S OWN ENUMERATOR, no frame is built, and the
    // `owned` field keeps its obligation (§28.2 — "Every class instance is
    // reclaimed by compiler-inserted code at its holder's release point and
    // nowhere else"). A claim over that unminted frame registered the §29.2
    // loop's `using var __source := source;` reclamation over a source that
    // is the holder's storage, and the loop's end freed the holder's field
    // before the holder's own teardown read it. MEASURED on f6021ee9:
    //
    //   var e := h.Seq; for var x in e do … end;
    //
    // exits 1 with `heap-use-after-free … READ of size 8`, 32-byte region,
    // freed by `bz$arrenumown$ptr$Dispose` and read back by
    // `bz$M.HolderI$DisposeCore` — the holder's destructor reading its own
    // freed field. §29.2 states both halves of the rule this over-claim
    // broke: the wrapping `using var` assumes the obligation for a FRESH
    // class-typed expression, and for a source that is itself an owned
    // local — a holder-owned field read through its accessor — the
    // desugaring is a BORROW and "the obligation stays with the original
    // owner".
    //
    // The repair is the #3419/#6397 repair, applied here for the third time
    // in this file: ask the WRAP CREATOR what it did rather than re-deriving
    // it from the static shape. `blockGetterOf` still GATES the arm (it
    // picks the block spelling over the expression-bodied `computedGetterOf`
    // sibling below and keeps the two disjoint), but it no longer decides
    // the verdict — `lowerReturn`'s `wrapAsIEnumerableForTarget` call
    // publishes that edge's own `outWrapMade` in `propBlockGetterReturnKinds_`
    // under `kPropGetterReturnMint`, keyed on the property for the
    // structural reason #6397 records (the accessor is a memoised function
    // with no caller read node to key on, and once the memo hits it cannot be
    // re-entered to see one). Ordering holds: `lowerStmt` lowers this
    // decl's initializer — and so emits the accessor — immediately before
    // this registration, which is the same ordering #3384 relies on for
    // `iterFormatWrappedDecls_` two arms above.
    //
    // CLAIM = MINT, by construction: the map has exactly one writer for this
    // bit, it is set-or-CLEARED per return edge (so a getter with several
    // edges and a declining one erases the verdict rather than leaving a
    // stale true), and it is erased on a decline. So the narrowing is not a
    // re-derived predicate that can drift again — it reads the wrap
    // creator's own observation.
    //
    // DIRECTION. This moves the claim from "any block getter" to "a block
    // getter whose wrap fired", so it can only ever REMOVE claims, and every
    // claim it removes is one over a frame the creator demonstrably did not
    // build. The dangerous direction for a narrowing here is the opposite
    // one — dropping a claim on a genuinely minted frame turns this UAF into
    // a leak — and it is closed by construction because the same writer that
    // sets the bit also clears it, so a mint is always published. The #2769
    // minting shapes (a block getter over an `OwningArray<T>` /
    // `Array<T>` / `Set<T>` / `LinkedList<T>` field, whose body return needs
    // the wrap) keep claiming; measured in this commit's test file rows
    // (A)/(B), which are the #2769 leak oracles and stay green.
    if (!ownsSource) {
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(init)) {
            sema::Symbol* blockGetterSym6405 = ctx_.exprSymbol(*ma);
            if (blockGetterOf(blockGetterSym6405)) {
                // Same key the writer uses: `currentAccessorPropSym_` is the
                // `sema::PropertySymbol` `ensurePropertyBlockGetter`
                // published, and the #6397 consumer (`lowerForIn`'s
                // `sourceIsNamedLocal` arm, LlvmBackend_Stmts.cpp) keys on
                // the same symbol. Reaching this arm at all means
                // `blockGetterOf` found a block accessor, which it can only
                // do for a property that HAS an `ast::PropertyDecl` — so the
                // symbol needs no `->decl` recovery to name the key.
                auto* ps6405 = blockGetterSym6405
                    ? dynamic_cast<sema::PropertySymbol*>(blockGetterSym6405)
                    : nullptr;
                // A property whose block getter was never emitted (an
                // imported / cross-module accessor this TU cannot body-lower,
                // so no writer ran) reports no bit. That DECLINE is the safe
                // side: it withholds a claim rather than publishing one, and
                // the §28.2 argument above is what the withheld claim would
                // have violated. A no-key read and a keyed-but-unset read are
                // deliberately the same answer.
                if (ps6405 &&
                    (propBlockGetterReturnKinds_.count(ps6405) &&
                     (propBlockGetterReturnKinds_.at(ps6405) &
                      kPropGetterReturnMint)))
                    ownsSource = true;
            }
            // fix #2815 / §23.2 / §29.2 (v0.240): the EXPRESSION-BODIED
            // sibling of #2769. `public property P: IEnumerable<int> get =>
            // _items;` where `_items: Array<int>` — the wrap happens at the
            // property-read site (wrapPropertyArrayAsIEnumerable), so the
            // local bound here owns a freshly minted wrapper frame. Without
            // this arm the wrapper leaks (the for-in sees a LocalSymbol and
            // registers no loop-end dispose, and the local-decl site is the
            // only place that can claim ownership of the frame). The
            // declaration-less pure-IEnumerable / array-backed-getter-body
            // conjunction matches #2703's RETURN-side wrap target exactly,
            // so the ownsSource verdict agrees by construction.
            else if (const ast::Expr* cg = computedGetterOf(ctx_.exprSymbol(*ma))) {
                (void)cg;  // the guard is "there IS an expression-bodied getter"
                // The local is declared — explicitly OR by inference — as a
                // pure IEnumerable head, and the read minted a frame. `tr` is
                // the explicit annotation OR the initializer's inferred type,
                // computed near the top of this function, so an un-annotated
                // `var it := s.Items;` participates in the claim too.
                //
                // HISTORY (all superseded by the #3419 rewrite below; kept
                // because the MEASUREMENTS are the record of what this arm is
                // for, not because the mechanism survives).
                //   #2815 / #2777 (§29.2 / §23.2, v0.240) built this arm as a
                //   positive list of getter-body families — Array-backed, then
                //   extended to Set/OwningSet/LinkedList — plus
                //   `getterTy->declaration != nullptr` for a user class.
                //   #3392 / #3363 item 2 (§28.6 / §23.2 / §28.3 / §29.2,
                //   v0.282) then had to widen the HEAD half of that list to
                //   match the wrap-creator, because #3355 (5f184fd) had widened
                //   `wrapAsIEnumerableForTarget` and
                //   `wrapPropertyArrayAsIEnumerable` from `headName() ==
                //   "IEnumerable"` to that head OR `IOwningEnumerable` and left
                //   this claim behind. MEASURED on e9bd762: 200 reads of
                //   `property Items: IOwningEnumerable<Item> get => _items;`
                //   through `var e := c.Items;` leaked 6400 bytes in 200
                //   allocations under LSan (32 B/frame); the byte-identical
                //   program at an `IEnumerable<Item>` head was clean.
                //   That was a point repair on the HEAD half of a two-axis
                //   grid; the FAMILY half then drifted the same way (#3467),
                //   which is the whole argument of #3419 and why the list is
                //   deleted rather than widened a third time.
                bool declIsPureIEnum = tr && tr->kind ==
                    sema::TypeRef::Kind::Named && !tr->declaration &&
                    tr->astNode && tr->astNode->name &&
                    !tr->astNode->name->parts.empty() &&
                    common::isSyncIterFormatEnumerableHead(tr->headName());
                // fix #3419 (§29.2 / §23.2 / §28.6 / §28.3, v0.283): ask the
                // property-read WRAP-CREATOR what it did, exactly as #3384
                // taught this function to do for the decl-site coercion. The
                // (declared head x getter family) list that stood here was the
                // last name-list re-derivation of the grid at a CLAIM site, and
                // it was wrong in two directions at once:
                //
                //   * TOO NARROW. It carried `LinkedList` but not
                //     `OwningLinkedList`, so an `owned _s: OwningLinkedList<T>`
                //     read through a §28.6 stored-view property minted a frame
                //     nothing claimed. MEASURED on 0c5ecd1: 500 executions of
                //     `var e := c.Items;` leaked 16000 bytes in 500 allocations
                //     under LSan (32 B/frame); the byte-identical program with
                //     `OwningStack` — a name the list DID carry — was clean.
                //     It also could not see the lazy-pipeline drain
                //     (`ownLazyPipeline=true`) the authority mints for a getter
                //     body such as `=> _a.Select(f)`, which owns its drained
                //     array outright.
                //   * TOO WIDE. `wrapUserClassAsIEnumerable` has five decline
                //     paths on which the raw class instance stays in the slot;
                //     `getterTy->declaration != nullptr` claimed a frame on all
                //     of them, and a slot-1 dispatch on a raw class instance
                //     calls the interface-map GLOBAL as a function (#2975's
                //     measured wild jump). The report cannot make that mistake:
                //     a decline ERASES the verdict.
                //
                // The list was already stale before this commit for a third
                // reason: #3405 DELETED the property face's own array-family
                // arm and routed every family through
                // `wrapAsIEnumerableForTarget`, so the comment above claiming
                // the conjunction "matches the property-read wrap's positive
                // list verbatim" described a list that no longer existed.
                //
                // `declIsPureIEnum` stays: the report says a frame was minted
                // for the READ, and this test says the LOCAL's slot holds that
                // frame rather than a box or a narrower interface view.
                if (declIsPureIEnum && propReadIterWrappedExprs_.count(ma))
                    ownsSource = true;
            }
        }
    }
    // fix #3605 (§29.2 / §29.7 / §29.11, v0.286): the §29.7 abandonment-
    // snapshot's named-local-source exemption only covered the qualification
    // of a property read (`this.Seq` MemberAccessExpr, the #2779 path).
    // Inside the declaring class itself the read is bare `Seq`
    // (IdentifierExpr resolving to the same PropertySymbol), and
    // `wrapPropertyArrayAsIEnumerable` (LlvmBackend_Exprs.cpp) wraps
    // it through the bare-`this` computed-getter arm, recording the FRAME
    // in `propReadIterWrappedExprs_` keyed on the IdentifierExpr. The
    // MemberAccessExpr-only claim path above never saw the entry, so this
    // `var seq: IEnumerable<T> := Seq;` local claimed no slot-1 disposal
    // — measured 12800 B / 400 on c10-l3 HEAD (#3605's exact
    // measurement, in `bz$iter$M.Src$Walk$MoveNext`). `isInterfaceDispatched
    // IteratorRead` does not catch this shape (the receiver is `this`,
    // not an interface), so extend the existence check to BOTH spellings
    // of the read in the same `propReadIterWrappedExprs_` keyed lookup.
    // Mirrors the inner site's own `if (declIsPureIEnum && ...)` shape so
    // the wrap's pure-IEnumerable verdict and the claim's narrow head
    // match — the OWNING families (#552/#1177/#1911) are wrapped by their
    // own call sites and already claimed via `isNew`/`wrappedHere` above.
    //
    // PART 2 (§29.2 / §29.7 / §29.11 / §23.4, v0.286): a third spelling of
    // the same iterator-format property read inside the declaring class —
    // the indexer form `this[0]`, an IndexExpr resolving to the indexer's
    // PropertySymbol. `wrapPropertyArrayAsIEnumerable`
    // (`Emitter::lowerIndexerGet`) is the third call site and records the
    // FRAME in `propReadIterWrappedExprs_` keyed on the IndexExpr, but the
    // IdentifierExpr-only claim arm below never sees that key — `init`
    // `dynamic_cast`s to `nullptr`, the wrap entry is unreachable, and the
    // local claims no slot-1 disposal. MEASURED on c10-l3 HEAD with a
    // parallel probe (`probe_indexer_3605.bzl`, declaring-class
    // `var seq: IEnumerable<Item> := this[0];` over an
    // `property [i: int]: IEnumerable<Item> => _a;`): byte-identical
    // 12800 B / 400 leak in `bz$iter$M.Src$Walk$MoveNext`, the same frame
    // the IdentifierExpr spelling leaked. `computedGetterOf` rejects
    // indexers explicitly (`ps->isIndexer` early-return) so the wider
    // MemberAccessExpr claim above is also unreachable for this shape;
    // the indexer's expression-body getter is the §23.4 sibling of the
    // §23.3 expression-bodied property — same wrap-creator
    // (`wrapPropertyArrayAsIEnumerable`), same `propReadIterWrappedExprs_`
    // record. Inline the indexer-allowing expression-body predicate here
    // so the wrap-creator's verdict is honoured for ALL THREE read spellings
    // of the declaring-class iterator-format property read. The
    // block-bodied indexer getter is handled by `wrapAsIEnumerableForTarget`
    // and recorded identically, but a declaring-class indexer read reaches
    // the wrap-creator through the same expression-body path the
    // IdentifierExpr spelling does (the `wrapPropertyArrayAsIEnumerable`
    // call in `Emitter::lowerIndexerGet` sits on the EXPRESSION-body
    // arm of `lowerPropertyRead`-for-indexer); the expression-body
    // narrowing matches the surface this fix actually touches.
    if (!ownsSource) {
        // Lift the pure-IEnumerable verdict out of the inner MemberAccessExpr
        // arm so the bare-identifier / indexer claims below can reuse it.
        // The set of declarations this admits is identical: a
        // declaration-less Named iterator-format head
        // (`IEnumerable<T>` / `IOwningEnumerable<T>`).
        bool declIsPureIEnum = tr && tr->kind ==
            sema::TypeRef::Kind::Named && !tr->declaration &&
            tr->astNode && tr->astNode->name &&
            !tr->astNode->name->parts.empty() &&
            common::isSyncIterFormatEnumerableHead(tr->headName());
        const ast::IdentifierExpr* idInit =
            dynamic_cast<const ast::IdentifierExpr*>(init);
        if (idInit) {
            sema::Symbol* sym = ctx_.exprSymbol(*idInit);
            // SEAM-DEBT: #3605 — class-3 read on sym->decl via the
            // IdentifierExpr spelling of the iterator-format property read;
            // answers wrong-but-quiet for an imported property symbol.
            // Mitigated by `propReadIterWrappedExprs_.count(init)` — the wrap
            // only runs when the symbol has been locally emitted.
            if (sym && dynamic_cast<sema::PropertySymbol*>(sym)) {
                if (computedGetterOf(sym) && declIsPureIEnum &&
                    propReadIterWrappedExprs_.count(init))
                    ownsSource = true;
            }
        }
        if (!ownsSource) {
            const ast::IndexExpr* ixInit =
                dynamic_cast<const ast::IndexExpr*>(init);
            if (ixInit) {
                sema::Symbol* sym = ctx_.exprSymbol(*ixInit);
                // SEAM-DEBT: #3605 — class-3 read on sym->decl via the
                // IndexExpr spelling of the iterator-format indexer read;
                // answers wrong-but-quiet for an imported indexer symbol.
                // Mitigated by `propReadIterWrappedExprs_.count(init)`.
                auto* ps = sym ?
                    dynamic_cast<sema::PropertySymbol*>(sym) : nullptr;
                if (ps && ps->isIndexer) {
                    auto* pd = ps->decl ?
                        dynamic_cast<const ast::PropertyDecl*>(ps->decl) :
                        nullptr;
                    if (pd && pd->isIndexer &&
                        pd->bodyKind == ast::PropertyBodyKind::Expression &&
                        declIsPureIEnum &&
                        propReadIterWrappedExprs_.count(init))
                        ownsSource = true;
                }
            }
        }
    }
    // fix #2779 / §29.2 / §29.11 / §23.3 / §28.3 K3 / §28.9 (v0.240): the
    // `var e := s.E;` BOUND spelling through an INTERFACE-typed receiver —
    // the shape the issue's repro exercises. The plain-`var` isCall / isNew /
    // wrappedHere trio above is the only ownership claim this function
    // considered before #2779; the interface-dispatched property read has
    // NONE of those shapes (it is a MemberAccessExpr whose initializer's
    // type is an already-IEnumerable), so `ownsSource` was false and the
    // local's scope-end registered no disposal — the freshly minted wrapper
    // frame leaked one per read (the issue's "64 × 32 B" measurement).
    //
    // Widen `ownsSource` to true for the same interface-dispatched
    // iterator-format property read the lowerIEnumerableBuiltinFor /
    // lowerAwaitFor siblings widen at the for-in site: the wrap-creator
    // fires UNCONDITIONALLY for any iterator-format-typed property read
    // (BLOCK-bodied #2703, EXPRESSION-BODIED #2815 / #2777), so the
    // local-decl's wrapper-frame claim is sound for that family. The
    // #2174 borrow-pin for non-iterator-format interface properties is
    // preserved (this predicate is iterator-format-specific, not a
    // general flip of all interface-dispatched reads). // per #2779, #2703,
    // #2815, #2174
    if (!ownsSource &&
        isInterfaceDispatchedIteratorRead(init))
        ownsSource = true;
    // §28.10 / stdlib §4.5 v0.195 (#2146): a plain `var d := recv.Drain();`
    // over a NAMED owning collection does NOT own a fresh source — the drain
    // view IS the receiver at IOwningEnumerable static type ("no separate
    // enumerable object"), and the receiver's owner keeps the one disposal.
    // Registering the slot-1 iterator-format dispose here dispatched through a
    // bz_array as if it were an iterator frame — type confusion (SEGV) on top
    // of the double-dispose. Same aliasing carve as the #1294 GetEnumerator
    // receiver-identity case in registerUsingDisposal. The shared common::
    // recognizer keeps this in lockstep with producerState's Borrowed verdict
    // (the ownership pass registers no auto-drop for it either). A user
    // iterator-method call (fresh frame) is not recognized and still owns.
    // // per §28.10, §28.11, stdlib §4.5 v0.195, #2146
    //
    // fix #4750 / #4772 (stdlib §4.13, v0.307): the carve's premise — "the
    // slot holds the receiver" — is FALSE once `lowerLocalDecl` minted the
    // §4.13 drain-view frame into it (`wrappedHere`, the coercion's own
    // report). The slot then holds a fresh frame that BORROWS the receiver,
    // so this decl owns the frame and nothing else; skipping the claim leaks
    // it (MEASURED 24 B per `using var view := pool.Drain();`).
    if (isCall && !wrappedHere) {
        if (auto* dce =
                dynamic_cast<const ast::CallExpr*>(init))
            if (common::isOwningCollectionDrainAliasCall(*dce, ctx_))
                ownsSource = false;
    }
    if (!ownsSource) return false;

    // fix #2975 (§29.7 / §29.3 / §28.3 / §28.2, v0.240): the plain-`var` twin of
    // the `using var` guard in registerUsingDisposal. `wrappedHere` above reads
    // "a user-class (declaration-carrying) init is wrapped" — a PREDICTION that
    // `wrapUserClassAsIEnumerable` falsifies on each of its five decline paths,
    // leaving the RAW class instance in the slot. MEASURED on 618c0c8, both
    // through this function: `var e: IEnumerable<int> := new MyE();` and
    // `using var r := new MyE(); var e: IEnumerable<int> := r;` each dispatched
    // slot 1 of a CLASS vtable and wild-jumped into `itmap$MyE` (ASan SEGV).
    //
    // DECLINE (return false) rather than register a corrected disposal here:
    // this function's contract is "I claimed the iterator-format source", and
    // returning false is what hands the local back to the ordinary plain-`var`
    // machinery in `lowerStmt` — §28.3's affine auto-drop (`autoDropAtScopeEnd`
    // → registerUsingDisposal, which now routes it to the class disposal) or
    // the exception-unwind-only path for a local that is discharged elsewhere.
    // Registering a normal-exit disposal here instead would fire for a local
    // §28.3 requires the PROGRAM to discharge, double-freeing it.
    //
    // fix #3640: pass `ldAsDecl` (the dual-cast result near the top of this
    // function), which is non-null for the `LocalDecl` arm and null for the
    // `LocalConstDecl` arm. The function itself short-circuits on a null
    // `ld` (its leading `if (!ld || !ld->type || !ld->initializer)`), so the
    // const path never claims a slot-1 dispose on a raw user class —
    // exactly the §21.1 borrow-only verdict the family requires. The
    // LocalDecl path casts through unchanged.
    if (rawUserClassInBuiltinInterfaceSlot(ldAsDecl, nullptr))
        return false;

    // The source value is the IEnumerABLE: dispose it once at scope end (the
    // for-in clones a fresh enumerator per loop and never disposes the source).
    Disposal d{it->second, nullptr};
    // fix #7960 (§28.2 / §28.8.1 / §29.2, v0.357): a `move X` source carries
    // whatever representation X held — see `initIsMoveOfOwned`.
    if (!wrappedHere && initIsMoveOfOwned(init))
        d.iterEnumOrClassDispose = true;
    else
        d.iterEnumDispose = true;
    disposeStack_.back().push_back(d);
    // fix #4794: record the claim so a later `move` of this local hands it to
    // the new owner (see iterableSourceClaimedDecls_). // per §28.8.1, v0.307
    iterableSourceClaimedDecls_.insert(declNode);
    return true;
}

// §30.5 / #1258 / #1868: an OwningTask<T:class> owns its produced result. When
// the task is dropped at scope end without an intervening await taking the
// result (bz_task_take_result zeros it on consume), the produced owned class
// result would leak. Attach the per-T disposer thunk (the caller knows the
// static OwningTask<T> type) so bz_task_free disposes it — whether bz_task_free
// runs synchronously (already-done task) or later via the fire-and-forget
// completion continuation. Shared by BOTH the `using var` task registration and
// the plain-`var` auto-drop task registration (lowerStmt LocalDecl, SB01-C1/D2
// #1786/#1868) so the two paths cannot drift — the drift that leaked a plain
// `var t := Producer()` OwningTask<T:class> auto-dropped across a suspend. The
// `taskName` builtin-identity check (declaration null, or a null-`decl` builtin
// TypeSymbol) means a USER class named `OwningTask` — which has a declaration
// WITH a decl — yields no disposer, exactly as it must. No-op for a
// channel-receive task (the abandon path disposes no produced item) and for a
// value-typed / non-OwningTask result. // per §30.5, §28.3 (v0.190)
void Emitter::attachOwningTaskResultDisposer(Disposal& d,
                                             const sema::TypeRef* taskTy) {
    if (d.channelReceiveTask || !taskTy) return;
    auto taskName = [](const sema::TypeRef* rt) -> std::string_view {
        if (!rt->declaration) {
            if (rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty())
                return rt->headName();
        } else if (!rt->declaration->decl) {
            return rt->declaration->name;
        }
        return {};
    };
    if (taskName(taskTy) == "OwningTask" && !taskTy->genericArgs.empty() &&
        isClassOrInterfaceRef(taskTy->genericArgs[0])) {
        d.taskOwnedResultDisposer =
            elementPolicyFor(taskTy->genericArgs[0], /*owningFamily=*/true)
                .disposerThunk;
    }
}

// #2182 / §28.3: consume lastLambdaCapturedCells_ — extracted from
// lowerLocalDecl's closure-local arm so the IIFE arm of lowerCall (which has
// no LocalDecl to drive the consumption) can run the SAME per-cell soundness
// checks after its lowerLambda call. The body is verbatim the loop that lived
// inline at this site (the comments document the #966/#969/#1017/#782 cases);
// the only change is the unconditional clear at the end (the caller no longer
// clears — the helper owns the vector's lifetime).
void Emitter::consumeLastLambdaCapturedCells(
    std::vector<Disposal>* unwindFreeNow) {
    // fix #4261 (§28.3, v0.298): drain only entries whose push scope depth is at
    // or below the current scope. Entries pushed at a SHALLOWER scope belong to an
    // OUTER lambda and must be PRESERVED for that lambda's later consume call.
    const std::size_t currentScopeDepth = disposeStack_.size();
    // fix #8980 (§27.5 / §28.3 / §28.9, v0.359): the EXCEPTION-edge mode. A
    // capture cell is consumed at the site that OWNS it, and for a lambda
    // passed to a call-bounded formal that site is the CALL SITE — whose
    // consumption runs AFTER the call. So a call that THROWS never consumed
    // the cell and never registered its scope-end `boxedCellFree`: the cell
    // leaked (4 B per call; 8 B for a `string` capture) on every propagating
    // call. In this mode the cell frees are COLLECTED into `*unwindFreeNow`
    // (the caller emits them in the call's unwind cleanup block, AFTER the
    // closure release that runs the envdtor) instead of being registered as
    // scope-end disposals, and the pending entries are NOT erased — the
    // normal-edge consume still needs them. The two edges are mutually
    // exclusive at runtime (a given exit goes one way only), so exactly one of
    // them frees the cell.
    const bool unwindMode = unwindFreeNow != nullptr;
    for (const auto& ce : lastLambdaCapturedCells_) {
        // fix #4261 (§28.3, v0.300): skip entries from outer lambdas
        // (shallower pushScopeDepth). Entries at the CURRENT scope are
        // processed below — the #969 deferred path then decides whether to
        // free at the current scope or defer to the owner's scope.
        //
        // fix #3498 / fix #4210 (narrow forward, §27.5 / §28.9 / §28.14):
        // REMOVED the early outer-local skip that the cluster-revert
        // (ce2354fb) added. The intent was to defer to #969's path, but the
        // early `continue` bypassed BOTH the deferral AND the current-scope
        // free, leaking the cell entirely for in-loop callback /
        // capture-loop shapes whose capture site sits at a depth > the
        // captured local's depth (#3498 T5, #3752 spec_27_5_in_loop, #4210
        // verbatim, #4261 nested reassign). The #969 deferred check below
        // is the SOUND gate — extended in d0d5a173 to handle
        // non-pattern-binding locals by deferring to the OWNER scope.
        if (ce.pushScopeDepth < currentScopeDepth) {
            // Belongs to an outer lambda; skip — it will be handled by that
            // lambda's own consume call.
            continue;
        }
        // This entry is from the current or a nested scope; process it.
        // Check: does this cell's slot have any reads-through-cell disposal?
        // #966: the cell must outlive ANY disposal that reads the captured
        // value THROUGH it — INCLUDING one registered in an ENCLOSING scope
        // (a `using var` declared in an outer block, captured by a lambda in
        // an inner block). Searching only the current scope (disposeStack_
        // .back()) freed the cell at the inner-block exit while the outer
        // local still read + disposed through it → use-after-free (the #966
        // SIGSEGV on `do var g := () => r.V; end; return r.V;`). Search EVERY
        // live scope, not just the innermost one.
        bool hasOwnerDisposal = false;
        std::size_t ownerScopeIdx = 0;
        for (std::size_t si = 0; si < disposeStack_.size(); ++si) {
            for (const auto& existing : disposeStack_[si]) {
                if (existing.slot != ce.newSlot) continue;
                // These flags indicate disposals that do NOT read through the
                // cell (they just release a runtime-managed value stored in
                // the slot, not a value reached by dereferencing the slot as a
                // cell pointer). All other disposals use boxedStorage(slot)
                // which dereferences the cell — unsafe to free beforehand.
                // fix #4509 (§27.5 / §28.9, v0.306): `cellRelease` is a
                // runtime-managed drop of the frame's reference to the cell
                // holder — it never dereferences the slot as a cell pointer —
                // so it belongs with these, not with the readers below.
                if (existing.stringRelease || existing.closureRelease ||
                    existing.boxRelease    || existing.boxedCellFree ||
                    existing.boxedCellFreeDeferred || existing.cellRelease)
                    continue;
                // This existing disposal READS THROUGH the cell; freeing the
                // cell via boxedCellFree would be a UAF.
                hasOwnerDisposal = true;
                ownerScopeIdx = si;
                break;
            }
            if (hasOwnerDisposal) break;
        }
        if (hasOwnerDisposal) {
            // fix #8980 (§27.5 / §28.3 / §28.9, v0.359): the EXCEPTION edge.
            // The owner's reads-through-cell disposal has ALREADY run by the
            // time the call's unwind cleanup block is entered (the pending
            // check emits the scopes' unwind disposals and THEN branches to
            // the cleanup), so the cell has no live reader left and can be
            // freed HERE — after the closure release, which the cleanup block
            // runs first. If the owner's scope is disposed LATER (an enclosing
            // `try` in this frame keeps it live past the cleanup block), the
            // cell must OUTLIVE it: the normal-edge consume registers the
            // deferred free in that scope, and it fires when the scope is
            // disposed. So this mode registers NOTHING and frees only the
            // cells whose owner scope is already behind us.
            if (unwindMode) {
                if (ownerScopeIdx >= unwindScopeDepth_) {
                    Disposal dcu{ce.newSlot, nullptr};
                    dcu.boxedCellFree = true;
                    dcu.skipCellFreeOnUnwind = ce.unwindUnsafe;  // fix #2334
                    unwindFreeNow->push_back(dcu);
                }
                continue;
            }
            // #1017: the plain boxedCellFree is unsafe (the owner disposal in
            // disposeStack_[ownerScopeIdx] reads the object through the cell,
            // and LIFO order would free it first → UAF). Instead register a
            // DEFERRED cell-free in the OWNER's scope — emitDisposals frees it
            // in a second pass, AFTER every main-loop disposal in that scope
            // (so after the owner reads through it and every capturing env is
            // released). Without this the cell leaked (8 bytes). Only for a
            // plain cell (no inline-array elements — that path stays the
            // documented #747/#782 skip). Dedup: a second closure capturing the
            // same local hits this branch too, but its cell is alreadyBoxed so
            // it is never in lastLambdaCapturedCells_; still guard against a
            // duplicate deferred entry on the same slot in the owner scope.
            if (ce.inlineArrayN == 0) {
                bool alreadyDeferred = false;
                for (const auto& existing : disposeStack_[ownerScopeIdx])
                    if (existing.slot == ce.newSlot &&
                        existing.boxedCellFreeDeferred) {
                        alreadyDeferred = true;
                        break;
                    }
                if (!alreadyDeferred) {
                    Disposal dcd{ce.newSlot, nullptr};
                    dcd.boxedCellFreeDeferred = true;
                    dcd.skipCellFreeOnUnwind = ce.unwindUnsafe;  // fix #2334
                    disposeStack_[ownerScopeIdx].push_back(dcd);
                }
            }
            continue;  // leave cell alive for owner disposal (freed deferred)
        }
        // §27.5 / §28.9 (#969): even a VALUE-typed captured local (which has
        // no reads-through-cell disposal, so the guard above misses it) is
        // read through the cell after the inner block exits when it was
        // declared in an ENCLOSING scope (`var x := 55; do var g := () => x;
        // end; return x;`). Freeing the cell at this inner lambda's scope
        // would corrupt that later read. Skip boxedCellFree when the captured
        // local's declaration depth is shallower than the current scope (the
        // cell then leaks until the local's own scope exits — the sound
        // trade-off).
        //
        // fix #3403 (§27.5 / §28.9, v0.283): the same rule, for a captured
        // PARAMETER. Only LOCALS are in declScopeDepth_, and the follow-up this
        // comment used to note as open was a live SIGSEGV: the "disposal guard
        // above" catches only a reads-THROUGH-cell disposal, which a plain
        // `int` parameter does not have, so nothing at all protected the shape
        //
        //     method Run(v: int): int
        //       do var g := lambda(): int => v; ... end;
        //       return v;                       /* reads the freed cell */
        //
        // A parameter is bound in the body's OUTERMOST scope, and "depth 1 IS
        // the function-body root scope" is not an invariant invented here:
        // lowerScopedBlock tests exactly `disposeStack_.size() == 1` to decide
        // whether it is opening "the function-body ROOT scope (the first one
        // pushed)" and register the method's `owned` parameters' unwind
        // disposal there. So "declared shallower than the capture site" is
        // exactly `disposeStack_.size() > 1`, read off a fact the emitter
        // already computes — no depth needs recording at paramSlots_'s many
        // population sites.
        //
        // `do … end` emits no basic block of its own, so the parameter took
        // boxLocalSlot's FRESH path in the shape above and this was reachable on
        // the pre-fix compiler, before the widening above ever ran: measured as
        // "AddressSanitizer: SEGV on unknown address 0x000000000000".
        //
        // COST, STATED. #969's rule is conservative by construction: it also
        // declines the shape where the parameter is NOT read after the inner
        // block and the free WOULD have been correct. Such a shape took the
        // fresh path and was freed before this commit; it now leaks instead —
        // measured at 80 B / 20 allocations over 20 calls (one cell per call),
        // clean on a build with this conjunct deleted. That is the deliberate
        // trade, the same one #969 made for locals, and the correct direction of
        // danger: the alternative reading is the SIGSEGV above.
        //
        // fix #8765 (§27.5 / §28.9, v0.359): the depth above is the depth of
        // the scope the PARAMETER is declared in, and for an INLINED
        // constructor body that is NOT the function-body ROOT scope.
        // `buildRecordValue` lowers a record constructor into the CALLER's frame,
        // where the ctor body opens its OWN scope; the ctor's parameters are
        // declared in THAT scope and are invisible outside it (the caller's
        // frame never names them). So the capture site's depth is >= 2 even
        // when the call site sits at the caller's root, and the hard-coded
        // "1" declined the capture-cell free for EVERY parameter captured by
        // an inlined constructor body: the 4 B cell leaked once per
        // construction (MEASURED: 800 B in 200 allocations over 200
        // constructions of a generic class whose constructor body forms a
        // lambda capturing a constructor parameter; the same body in a
        // COMPILED constructor is clean, and so is the same body capturing a
        // LOCAL).
        //
        // The guard's MEANING is unchanged — skip the free only when the
        // capture site is DEEPER than the scope the parameter is declared in,
        // the #3403 hazard, where the parameter is read after the capture
        // site's scope exits and the cell must outlive it — but the depth it
        // compares against is now the depth of the scope the parameter is
        // actually visible in (`capturedParamDeclScopeDepth_`, set by
        // `inlineCtorBody` for the ctor body's duration and 1 — the
        // function-body ROOT scope — everywhere else). A capture at the ctor
        // body's own top level is at the parameter's own depth, so the free
        // is admitted; a capture in a NESTED block of the ctor body is
        // deeper, so the free is still declined and the #3403 hazard keeps
        // its SIGSEGV-avoiding behaviour. The threshold is read through
        // `capturedParamDeclScopeDepthHere()`, which honours it only in the
        // body the inlined constructor is lowered into: a lambda (or any
        // other body) lowered INSIDE the constructor body restarts its
        // `disposeStack_` at depth 1 and its own parameters are at ITS root.
        //
        // fix #8984 (§27.5 / §28.9, v0.359): the DECLINED capture cell of a
        // PARAMETER captured in a NESTED scope is now DEFERRED to the scope
        // the parameter is DECLARED in, instead of being dropped on the floor.
        //
        // WHY THE DECLINE EXISTED. #3403's hazard is real: after the capture,
        // the parameter's storage IS the cell (paramSlots_ was rebound to the
        // cell holder), so a read of the parameter AFTER the capture site's
        // scope exits dereferences the cell — freeing it there was a measured
        // SIGSEGV. The free therefore cannot fire at the capture site's scope
        // end; it has to fire at a scope the parameter is still visible in.
        //
        // WHY IT LEAKED. The captured LOCAL's spelling has a route to that
        // scope: `declScopeDepth_` records the depth at which the local was
        // DECLARED, and the deferred path below registers the free THERE (the
        // second pass in `emitDisposals`, after every reads-through-cell
        // disposal of that scope has run). A PARAMETER is not in
        // `declScopeDepth_` — it is bound in the body's OUTERMOST scope by
        // construction — so this decline had no deferral route at all and the
        // cell simply leaked: 4 B per call (8 B for a `string` capture), on
        // EVERY exit, for a capture in any nested scope of the method.
        // MEASURED on the base (r43-f45-toolchain @ 0efd9b0ca): 796 B in 199
        // allocations over 200 calls of
        //
        //     method M(p: int): int
        //       if p > 0 then
        //         return Apply(lambda() => p + 1);
        //       end if;
        //       return 0;
        //     end M;
        //
        // while the TOP-LEVEL twin of the same shape (the capture at the
        // parameter's own depth) is CLEAN — the discriminator is the NESTED
        // scope, not the capture.
        //
        // THE FIX. The parameter is visible ONLY in the scope it is declared
        // in, so EVERY read through the cell — the #3403 hazard's read
        // included — has happened by the time that scope ends. The free is
        // therefore registered in THAT scope, as a DEFERRED free (the second
        // pass, after that scope's main-loop disposals), exactly as a
        // captured local's cell is (#969's deferred path): the parameter's own
        // disposal — which, for an owned parameter, reads the value THROUGH
        // the cell — then still runs before the cell is freed, so no
        // use-after-free is possible.
        //
        // THE INLINED-CONSTRUCTOR BODY. `capturedParamDeclScopeDepthHere()`
        // is the depth of the scope the parameter is DECLARED in — 1 (the
        // function-body ROOT scope) for an ordinary method, and the ctor
        // body's own scope for an INLINED constructor body (#8765), where the
        // constructor's parameters are declared in the scope that body opens
        // and are invisible outside it. The deferred free is registered in
        // THAT scope, so it fires when the constructor body's scope ends —
        // the first moment at which nothing can read the parameter any more.
        //
        // THE EDGES. The EXCEPTION edge registers nothing (the #8980
        // unwind mode): the cell's free on that edge belongs to the cleanup
        // block's own bookkeeping, and a bounded leak there is the safe
        // direction — the same trade #8980 made for the captured LOCAL.
        // The INLINE-ARRAY case keeps #747/#782's documented skip (only a
        // plain cell is deferred), and `skipCellFreeOnUnwind` carries #2334's
        // TaskScope.Spawn carve-over onto the new entry.
        if (ce.isParam &&
            disposeStack_.size() > capturedParamDeclScopeDepthHere()) {
            const std::size_t paramScopeIdx =
                capturedParamDeclScopeDepthHere() - 1;
            if (!unwindMode && paramScopeIdx < disposeStack_.size() &&
                ce.inlineArrayN == 0) {
                // Exactly once: a scope that already frees this slot — either
                // plainly (the capture site's own scope-end free) or deferred
                // (an earlier capture of the same parameter) — owns the cell's
                // free, and a second one would be a double free.
                bool alreadyFreed = false;
                for (const auto& existing : disposeStack_[paramScopeIdx]) {
                    if (existing.slot != ce.newSlot) continue;
                    if (existing.boxedCellFree ||
                        existing.boxedCellFreeDeferred) {
                        alreadyFreed = true;
                        break;
                    }
                }
                if (!alreadyFreed) {
                    Disposal dcd{ce.newSlot, nullptr};
                    dcd.boxedCellFreeDeferred = true;
                    dcd.skipCellFreeOnUnwind = ce.unwindUnsafe;  // fix #2334
                    disposeStack_[paramScopeIdx].push_back(dcd);
                }
            }
            continue;
        }
        auto dd = declScopeDepth_.find(ce.key);
        if (dd != declScopeDepth_.end() && dd->second < disposeStack_.size()) {
            // fix #4261: before deferring, check whether an OUTER scope has
            // already registered boxedCellFree for this slot...
            bool hasOuterBoxedCellFree = false;
            for (std::size_t si = 0; si < disposeStack_.size() - 1; ++si) {
                for (const auto& existing : disposeStack_[si]) {
                    if (existing.slot == ce.newSlot && existing.boxedCellFree) {
                        hasOuterBoxedCellFree = true;
                        break;
                    }
                }
                if (hasOuterBoxedCellFree) break;
            }
            if (hasOuterBoxedCellFree) continue;
            // fix #8980 (§27.5 / §28.3 / §28.9, v0.359): the EXCEPTION edge.
            // The captured local is declared in an ENCLOSING scope, so the cell
            // must outlive that scope — the local is still read through the
            // cell after this scope exits. On the unwind edge the declaring
            // scope has already been disposed (the pending check emitted the
            // scopes' unwind disposals before branching to the cleanup block)
            // exactly when its index is at or above `unwindScopeDepth_`; then
            // the cell has no live reader left and can be freed HERE. If the
            // declaring scope is disposed LATER (an enclosing `try` in this
            // frame), the cell must outlive it: the normal-edge consume
            // registers the deferred free in that scope, and it fires when the
            // scope is disposed. This mode registers NOTHING.
            if (unwindMode) {
                std::size_t declOwnerIdx = 0;
                if (declScopeDisposeIndex(ce.key, declOwnerIdx) &&
                    declOwnerIdx >= unwindScopeDepth_) {
                    Disposal dcu{ce.newSlot, nullptr};
                    dcu.boxedCellFree = true;
                    dcu.skipCellFreeOnUnwind = ce.unwindUnsafe;  // fix #2334
                    unwindFreeNow->push_back(dcu);
                }
                continue;
            }
            auto* keyNode = static_cast<const ast::Node*>(ce.key);
            bool patternBinding =
                dynamic_cast<const ast::BindingPattern*>(keyNode) != nullptr;
            // fix #4210 (narrow forward, §27.5 / §28.9 / §28.14, v0.298,
            // restored from cluster-revert ce2354fb): EXTEND the #969
            // deferred-cell-free path to ALL outer-scope captures, not
            // just case-arm BindingPattern scrutinees. The cell is held
            // only by non-escaping lambdas — `cellFreeEligible_` is the
            // gate that admitted the entry to `lastLambdaCapturedCells_`
            // (LlvmBackend_Exprs2.cpp / #694 / #3426), so every closure's
            // env that points at this cell is released by the owner scope
            // exit (the envdtor's release happens before the deferred cell
            // free fires via the SECOND PASS in LlvmBackend_Disposal.cpp).
            // The cell can be safely freed in the owner scope, not the
            // inner lambda scope.
            //
            // The cluster-revert (ce2354fb) restored the patternBinding
            // gate to fix #4422/#4174/#4227/#4226 — but the gate also
            // re-broke #4210 (verbatim 4 B leak), #3498 (in-loop
            // callback), #3752 (spec_27_5_in_loop_capture), and #4261
            // (nested reassign). The cluster fix's gains come from the
            // OTHER three changes (1/4/5: lowerClosureLocalReassign
            // conditional retain, ClosureEscapeWalker inLoop removal,
            // collectClosureReleaseEligible no-init typed scan), not from
            // this patternBinding gate; restoring d0d5a173's gate removal
            // is a sound narrowing that keeps the cluster's gains.
            //
            // Soundness: the deferred free in the owner scope runs in
            // `emitDisposals`'s SECOND PASS, after every main-loop disposal
            // (the #1017 ordering). Any disposal that reads through the
            // cell — including the captured local's own disposal — has
            // already completed before the deferred cell free fires, so no
            // UAF is possible.
            (void)patternBinding;
            // fix #4526 (§27.5 / §28.3 / §28.9, v0.306): the enclosing `if`'s
            // `dd->second < disposeStack_.size()` is #969's declared-SHALLOWER
            // COMPARISON, documented safe across bodies at
            // `declScopeDepthFn_`'s declaration, and stays exactly as it is.
            // The INDEX is a different question: a depth recorded while
            // lowering the DECLARING body names a scope of THAT body's
            // `disposeStack_`, and this one has been cleared and refilled
            // since (`lowerLambda`, every async resume / iterator moveNext).
            // Take it through the single accessor, which hands back an index
            // only for a depth THIS body recorded.
            //
            // When it declines, register nothing and still `continue`: the
            // point of this branch is that the cell must OUTLIVE the inner
            // scope, which the `continue` already secures, and the owner frame
            // keeps whatever reclaim it registered for itself. Fail-closed —
            // a bounded leak, never a free into the wrong frame's scope.
            std::size_t ownerScopeIdx = 0;
            if (declScopeDisposeIndex(ce.key, ownerScopeIdx)) {
                bool alreadyDeferred = false;
                for (const auto& existing : disposeStack_[ownerScopeIdx])
                    if (existing.slot == ce.newSlot &&
                        existing.boxedCellFreeDeferred) {
                        alreadyDeferred = true;
                        break;
                    }
                if (!alreadyDeferred) {
                    Disposal dcd{ce.newSlot, nullptr};
                    dcd.boxedCellFreeDeferred = true;
                    dcd.skipCellFreeOnUnwind = ce.unwindUnsafe;
                    // fix #9252 (§28.11 / §28.9, v0.359): carry #4165's
                    // DictionaryEntry-Key release flag onto THIS deferred
                    // cell free.
                    //
                    // WHY IT IS MISSING HERE. A captured string-keyed
                    // `DictionaryEntry<string,V>` local's rebuilt Key is a
                    // fresh runtime-managed string (§28.11's element slot
                    // policy: the copy-out holds the Key, whose lifetime the
                    // runtime manages, §28.9) whose single producer +1 is
                    // discharged by a `bz_string_release` at the cell's free.
                    // #4165 put that flag on the cell free — but the cell
                    // free can be registered in FOUR places, and only the
                    // `lowerLambda` arm (#3508's owner-scope deferral) and
                    // this function's main arm carried it. THIS arm is the
                    // one that registers the deferred free whenever the
                    // #3508 arm DECLINED — and it declines when a loop is in
                    // scope (a loop allocates a cell per iteration, so
                    // deferring to the owner scope would free only the last
                    // iteration's cell). So for a capture behind an `if`
                    // INSIDE A LOOP the Key's +1 was never discharged: the
                    // cell was freed and the Key leaked (35 B per iteration,
                    // MEASURED on r30-c1 @ d66898662 — 7000 B in 400
                    // allocations over 200 iterations).
                    //
                    // THE SAFETY CASE is #4165's, unchanged: the deferred
                    // free is registered only for a cell of a `cellFreeEligible_`
                    // local (a non-escaping capture), so `singleCaptureLocals_`
                    // holds — exactly one holder and exactly one +1 to
                    // balance — and the local's own scope-end Key release is
                    // still declined (StringEscapeWalker treats any capture
                    // as an escape), so this release is the only one.
                    if (ce.dictEntryKeyReleaseDeferred)
                        dcd.dictEntryKeyReleaseDeferred = true;
                    disposeStack_[ownerScopeIdx].push_back(dcd);
                    if (ce.inlineArrayN > 0) {
                        Disposal da{ce.newSlot, nullptr};
                        da.inlineOwnedArrayCell = true;
                        da.inlineSlotCount = ce.inlineArrayN;
                        disposeStack_[ownerScopeIdx].push_back(da);
                    }
                }
            }
            continue;
        }
        // fix #4434 (§27.5 / §28.9, v0.298): for a CAPTURED-CELL local that
        // is also REASSIGNED, the envdtor's release is the sole owner of the
        // cell's lifetime. Registering `boxedCellFree` here would fire at the
        // OWNING scope's end (the function body exit) while the env that
        // captured the cell is destroyed mid-body (when the capturing lambda
        // call returns) — the envdtor's release decrements the cell's refcount
        // and the scope-end `boxedCellFree` frees the same cell again, a
        // double-free. Canonical crash: `codegen_closure_captured_cell_
        // returned_uaf_4198.single_capture_mutated_not_returned_stays_crash_
        // free_spec_28_9` — `f := lambda() => 42;` inside `mutate`'s body,
        // then `return f();` after `mutate()` returns. The envdtor fires
        // first (during `mutate()`'s cleanup) and the scope-end `boxedCellFree`
        // fires second (at One's scope end). Skip the scope-end registration
        // for this exact pair — the envdtor is enough. Other captured-cell
        // locals (non-reassigned) still need this registration: the env is
        // their ONLY OTHER owner of the cell, and without it the cell leaks
        // (the env's own release still happens, but the cell stays alive past
        // the cell's own scope-end registration point — the safe leak
        // direction).
        //
        // Gated on `closureLocalCapturedCellReassigned_` (the walker
        // confirmed target was reassigned AND captured) with `ce.key` matching
        // the decl node — params are absent from this set (their captures live
        // in `lastLambdaCapturedCells_` via `LastCellEntry::isParam`, a
        // separate path). The key is a `const void*` LocalDecl pointer or
        // ParameterSymbol pointer; set membership uses the same key shape.
        //
        // REFINE for #4227 / §27.5: the skip is ONLY correct when the local is
        // NOT ALSO RETURNED by name. `closure_local_reassign_captured_cell_4227`
        // shares the same captured-cell + reassigned shape but adds `return f;`,
        // which transfers the cell content to the caller — the caller now owns
        // a fresh +1 reference (the `return` is the producer of that +1, per
        // the same transfer semantic as a non-captured local), and the envdtor
        // is still the cell content's reclaim path because the env's reference
        // is what was transferred (the CELL's identity is what the caller now
        // holds, not the content's identity). For that shape, the scope-end
        // `boxedCellFree` MUST fire — otherwise the cell leaks per MakeClosure
        // invocation (pre-fix this was the only free of the cell, since the
        // envdtor freed the CONTENT closure, not the cell holding it). The
        // walker does not classify return-vs-not, so we consult
        // `returnedCaptureVars_` (populated by collectBoxCaptureLocals at
        // function entry — the same walker that flags `capturedLocalReturnedByName`
        // for the envdtor's release-path selection).
        //
        // fix #4261-FORWARD (§28.3 / §27.5 / §28.9, v0.300): the envdtor fires
        // a CELL-FREE for `key` only on TWO paths — the sole-escaping-holder
        // arm of #694 (line ~2333 in lowerLambda, gated on `singleCaptureLocals_
        // .count(key) && definitelyEscapingLambdas_` of the sole capturer), and
        // the shared-cell arm of #3426 (line ~2388 in lowerLambda, gated on
        // `isSharedCellEnvdtorFreeOwner(key, &lam)`). EITHER gate arm being
        // satisfied is sufficient: it is the O(1) ORACLE for "this entry's
        // envdtor will free the cell". For the SPECIFIC case the original SKIP
        // was meant to guard (escaping-holder envdtor owns the cell) BOTH arms
        // are populated; for our new shape (multiple NON-escaping co-capturers,
        // `f := lambda() => 42;` inside a non-escaping nested lambda — see
        // `lambda_nested_local_decl_capture_cell_leak_4261_test.cpp` rows A and
        // B) NEITHER arm is populated: no envdtor fires the cell-free, so
        // `boxedCellFree` is the cell's ONLY reclaim path and the pre-fix SKIP
        // leaked the cell past the captured local's scope end. The narrowly-
        // widened gate below admits only the original-shape SKIP and falls
        // through to register `boxedCellFree` for ours.
        //
        // fix #8978 (§27.5 / §28.9, v0.359): the `singleCaptureLocals_` arm
        // dropped the `definitelyEscapingLambdas_` conjunct that #694's arm
        // actually requires, so it was NOT an oracle for "the envdtor frees
        // this cell" — it was a much weaker fact ("exactly one env captures
        // it"). The envdtor's cell-free is `ce.freeCellInEnvdtor`, and BOTH
        // of the arms that set it require a DEFINITELY-ESCAPING capturer:
        // #694's (LlvmBackend_Exprs2.cpp) is gated on
        // `definitelyEscapingLambdas_.count(&lam) &&
        // singleCaptureLocals_.count(decl)`, and #3426's on
        // `definitelyEscapingLambdas_.count(&lam) &&
        // isSharedCellEnvdtorFreeOwner(decl, &lam)`. A `LastCellEntry` — the
        // entry this loop consumes — is pushed only for a key that is in
        // `cellFreeEligible_`, and that set holds exactly the entities NO
        // escaping lambda captures (`collectCellFreeEligible`: a key enters
        // it only when `!capturedByEscaping.count(key)`), so the capturer of
        // such an entry's cell is never a definitely-escaping one and the
        // #694 arm could not fire for it at all. #4509's own arming code
        // spells the SAME test correctly
        // (`!sharedCellEnvdtorFreeOwner_.count(dkey) &&
        // !(singleCaptureLocals_.count(dkey) &&
        // definitelyEscapingLambdas_.count(&lam))`), so the two spellings
        // disagreed.
        //
        // The consequence was a LEAK, not a double free: with the scope-end
        // `boxedCellFree` skipped and no envdtor free, and with the #4509
        // refcount route declined for a FUNCTION-typed capture
        // (`contentsAlsoManaged` — Exprs2.cpp), NOTHING freed the cell. The
        // issue's own repro — a captured function-typed local REASSIGNED from
        // inside the capturing closure's own body — measured
        // "SUMMARY: AddressSanitizer: 1600 byte(s) leaked in 200
        // allocation(s)" (8 B per call, the boxed capture cell allocated by
        // `calloc` in `bz$M.C$Run`), while the no-reassignment twin (the same
        // program with a READ of the captured local) measured clean. #4434's
        // shape — the same one with a `mutate()` call and a later read of the
        // captured local — measured the SAME 1600 B / 200 allocations and no
        // crash, so the double free the #4434 comment feared is not what the
        // skip was buying.
        //
        // The fix drops the `singleCaptureLocals_` disjunct and keeps the
        // `sharedCellEnvdtorFreeOwner_` one: that map names the ONE
        // definitely-escaping owner whose envdtor provably frees the cell
        // (#3426), so it is the one arm of the old gate that can mean "the
        // envdtor owns the cell" (an ancestor frame's entry, merged into this
        // body by #3804, is how a key reaches it). With the disjunct gone, a
        // captured-cell local whose reassignment leaves the envdtor without
        // the cell registers its scope-end `boxedCellFree` again — the
        // reclaim the no-reassignment twin already had.
        if (ce.key && closureLocalCapturedCellReassigned_.count(ce.key) &&
            !returnedCaptureVars_.count(ce.key) &&
            sharedCellEnvdtorFreeOwner_.count(ce.key)) {
            continue;
        }
        Disposal dc{ce.newSlot, nullptr};
        dc.boxedCellFree = true;
        dc.skipCellFreeOnUnwind = ce.unwindUnsafe;  // fix #2334
        // fix #4165 (§27.5/§28.9, stdlib §4.8, v0.295): propagate the captured
        // local's string-keyed `DictionaryEntry<string,V>` flag from the
        // LastCellEntry (computed at registration in lowerLambda) onto the
        // boxedCellFree Disposal. The FIRST PASS arm in emitDisposals emits
        // the GEP field 0 + bz_string_release before the cell free under this
        // flag — `cellVars_[d.slot]` provides the cell's struct type so the
        // GEP field 0 load resolves to a `ptr` (the rebuilt string Key). The
        // safety case is the boxedCellFree requirement itself: every capturing
        // closure is non-escaping (cellFreeEligible_ gate), singleCaptureLocals_
        // means exactly one holder, and the local's rebuilt Key's single
        // producer +1 is discharged exactly once. The escaping case (#4127)
        // is handled separately in the envdtor body via freeCellInEnvdtor.
        if (ce.dictEntryKeyReleaseDeferred)
            dc.dictEntryKeyReleaseDeferred = true;
        // fix #8980 (§27.5 / §28.3 / §28.9, v0.359): the EXCEPTION edge takes
        // the free into the call's unwind cleanup block instead of registering
        // it as a scope-end disposal — the scope's unwind disposal pass runs
        // BEFORE the closure-argument cleanup block, so a scope-end free would
        // free the cell before the closure release that runs the envdtor (which
        // reads the captured content THROUGH the cell). The #4165
        // DictionaryEntry-Key release is NOT propagated into the unwind edge:
        // that release's GEP reads the cell, and the cell is freed here — so
        // the Key's +1 is left to the normal-edge registration (which does not
        // fire on this edge). A bounded leak in that exotic shape, the safe
        // direction.
        if (unwindMode) {
            unwindFreeNow->push_back(dc);
        } else {
            disposeStack_.back().push_back(dc);
        }
        // #782: a captured move-only OWNING inline-array's elements live in the
        // boxed cell. Dispose each non-null element THROUGH the cell, then null
        // the slot — pushed AFTER boxedCellFree so it fires BEFORE it (reverse
        // iteration): dispose elements, then free the cell. The original
        // [N x ptr] alloca disposal is skipped (the array is marked
        // "transferred" by the capture), so each element is disposed exactly
        // once. Non-escaping-gated via lastLambdaCapturedCells_ (only cells of
        // cellFreeEligible_ locals are recorded), so the escaped-closure UAF
        // case never reaches here.
        if (ce.inlineArrayN > 0) {
            Disposal da{ce.newSlot, nullptr};
            da.inlineOwnedArrayCell = true;
            da.inlineSlotCount = ce.inlineArrayN;
            if (unwindMode)
                unwindFreeNow->push_back(da);
            else
                disposeStack_.back().push_back(da);
        }
    }
    // Erase entries that were processed in this call: nested lambdas (deeper scope)
    // and entries from the current lambda (same scope — processed above, now erased).
    // Entries from outer lambdas or outer locals are SKIPPED before this point, so
    // they survive to be handled by the appropriate outer scope's consume call.
    //
    // fix #4261 (§28.3, v0.300): `>=` erases entries at the current scope depth.
    // The outer-lambda case (pushScopeDepth == currentScopeDepth but entry belongs
    // to an outer lambda) is handled by the skip block above using declScopeDepth_
    // (the #969 guard); that entry is NOT erased here — the outer lambda's consume
    // fires at the same depth and erases it then.
    //
    // fix #8980 (§27.5 / §28.3 / §28.9, v0.359): the EXCEPTION-edge mode does
    // NOT erase. Its frees live in the call's unwind cleanup block, and the
    // NORMAL-edge consume (which runs after the call) still needs the entries:
    // it registers the scope-end `boxedCellFree` for the same cells. The two
    // edges are mutually exclusive at runtime, so exactly one of them frees
    // the cell — and a cell freed by the unwind edge has its holder nulled, so
    // the scope-end free that may still be registered for it is a no-op.
    if (unwindMode) return;
    lastLambdaCapturedCells_.erase(
        std::remove_if(lastLambdaCapturedCells_.begin(), lastLambdaCapturedCells_.end(),
                       [currentScopeDepth](const LastCellEntry& ce) {
                           return ce.pushScopeDepth >= currentScopeDepth;
                       }),
        lastLambdaCapturedCells_.end());
}

// fix #2975 (§29.7 / §29.3 / §28.3 / §28.2 / §8.1, v0.240): ANSWER, for a local
// whose declared type is a BUILT-IN (declaration-less) interface head, whether
// its slot actually holds a RAW USER-CLASS INSTANCE — i.e. an object carrying
// the standard CLASS vtable ([0]=td$, [1]=itmap$, [2]=Dispose, [3]=ToString),
// not the iterator format ([0]=td, [1]=Dispose, [2]=MoveNext, [3]=Current).
//
// WHY THE QUESTION EXISTS. §8.1 makes `class MyE: IEnumerable<int>` legal, and
// §29.2's local-decl coercion normally converts such an initializer into an
// iterator-format wrapper so the for-in vtable protocol is satisfied. But
// `wrapUserClassAsIEnumerable` DECLINES on five paths (no `GetEnumerator`, an
// unresolvable return type, no concrete enumerator class discoverable, no
// `MoveNext`, `MoveNext` not yet in `methodFns_`), and on a decline it returns
// the source UNCHANGED. `iterFormatWrappedDecls_` is the coercion's own report
// of which it did; this predicate reads that report rather than re-deriving the
// outcome from the static types, which is exactly the derivation that was
// WRONG (it read "the init is a user class" as "therefore it was wrapped").
//
// The declared type being declaration-less is what makes this a problem at all:
// a USER interface head (`using var x: IFoo := new Foo();`) resolves to a real
// TypeSymbol and `classOfLocal` already dispatches it correctly.
//
// `*outSrcIsNamedOwner` reports that the value belongs to a NAMED owner
// (local/parameter/field/auto-property) that disposes it at its own scope end,
// so this local is an ALIAS and must register NO disposal of its own — the same
// split `lowerLocalDecl`'s coercion already makes for `ownsSrc`, and the same
// one `lowerIEnumerableBuiltinFor`'s `sourceIsNamedOwner` makes.
const sema::TypeSymbol* Emitter::rawUserClassInBuiltinInterfaceSlot(
        const ast::LocalDecl* ld, bool* outSrcIsNamedOwner) {
    if (outSrcIsNamedOwner) *outSrcIsNamedOwner = false;
    if (!ld || !ld->type || !ld->initializer) return nullptr;
    // The declared type must be a declaration-less Named type: a reserved
    // built-in name (an interface head such as IEnumerable<T>/IList<T>/
    // IDisposable), which carries NO user declaration for classOfLocal to
    // dispatch through. A generic type PARAMETER is also declaration-less, but
    // it is excluded below by the initializer test (a `new T()` initializer is
    // declaration-less too, and is resolved through subst_.semaTypes() by
    // classOfLocal, which this predicate leaves alone).
    const sema::TypeRef* declTR = ctx_.resolvedType(*ld->type);
    if (!declTR || declTR->kind != sema::TypeRef::Kind::Named ||
        declTR->declaration)
        return nullptr;
    // The initializer's static type must be a USER CLASS — the one shape whose
    // runtime value is guaranteed to carry the standard class vtable, so
    // `emitDisposeAndReclaim` (vtable slot 2 + reclaim) is exactly right for it.
    // A record/enum/interface declaration is not admitted.
    //
    // "USER class" is `sema::isUserDeclaredTypeSym` — the ONE discriminator
    // (src/sema/Symbol.hpp): a real `ast::TypeDecl` in-module, OR a populated
    // `moduleName` when IMPORTED. A RESERVED BUILT-IN also carries a
    // `declaration` — a `builtinClassSym` TypeSymbol, whose `kind` is likewise
    // `TypeDeclKind::Class` — and differs only in having NO `ast::TypeDecl`
    // behind it AND no declaring module; that empty/non-empty split is what
    // `builtinTypeName` (#2997) and `attachOwningTaskResultDisposer` read to
    // tell the two apart, and it is the same one read here.
    //
    // fix #10791 (§2.8.3 rule 4 / §28.2 / §26.5, v0.363): the IMPORTED user
    // class is the SAME shape as the in-module one — §2.8.3 rule 3 gives it
    // one program-wide identity, so its runtime value carries the same class
    // vtable and §26.5's discharge points ("which dispatch to the runtime
    // type's `Dispose()`", stdlib §4.1) must reach the same destructor. The
    // `decl`-only test DECLINED it, because an imported class has no
    // `ast::TypeDecl` (the loader keeps that gap deliberately load-bearing,
    // src/sema/Symbol.hpp:505) — so the slot fell through to the
    // builtin-collection arm and the scope-end release called
    // `bz_array_free_dynamic` on a CLASS instance: MEASURED, `free():
    // invalid pointer` (exit 134) for an `IList<int>` head, a SEGV (exit 139)
    // for an `IEnumerable<int>` head, and a silent leak (the destructor never
    // ran) for an `ICollection<int>` head.
    //
    // The two TypeRef spellings are not symmetric: a built-in named in
    // an ANNOTATION resolves declaration-less, while the same built-in as a
    // CALL's result type resolves to the builtinClassSym — so a declaration-less
    // declared type paired with a declaration-carrying initializer does NOT
    // imply a user class. MEASURED: without this test, `using var r: RawBytes
    // := RawBytes.From([10, 20, 30, 40]);` matched here, took the class
    // disposal, and never reached the `ffiBuffer` arm that actually frees a
    // RawBytes — dispatching a vtable through a `{ptr, len}` struct that has
    // none (#999's `rawbytes_from_loop_no_corruption_15_4` went from green to a
    // crash).
    const sema::TypeRef* initTR = ctx_.exprType(*ld->initializer);
    if (!initTR || initTR->kind != sema::TypeRef::Kind::Named ||
        !initTR->declaration ||
        initTR->declaration->kind != ast::TypeDeclKind::Class)
        return nullptr;
    if (!sema::isUserDeclaredTypeSym(initTR->declaration)) return nullptr;
    // If the §29.2 coercion built an iterator-format wrapper for THIS decl, the
    // slot does not hold the raw instance and the existing slot-1 dispatch is
    // correct — say nothing.
    if (iterFormatWrappedDecls_.count(ld)) return nullptr;
    if (outSrcIsNamedOwner) {
        if (sema::Symbol* sym = ctx_.exprSymbol(*ld->initializer)) {
            if (dynamic_cast<sema::LocalSymbol*>(sym) != nullptr ||
                dynamic_cast<sema::ParameterSymbol*>(sym) != nullptr ||
                dynamic_cast<sema::FieldSymbol*>(sym) != nullptr) {
                *outSrcIsNamedOwner = true;
            } else if (auto* ps = dynamic_cast<sema::PropertySymbol*>(sym)) {
                *outSrcIsNamedOwner =
                    sema::isAutoPropertyStorageSymbol(ps, ctx_);
            }
        }
    }
    return initTR->declaration;
}

// fix #2991 (spec §11.3 / §28.3 / §28.9, v0.240): see the header for the
// measured grid and why `builtinTypeName` is the one test that decides this.
std::string_view Emitter::newExprBuiltinHead(const ast::NewExpr* ne) {
    if (!ne || !ne->type || !ne->type->name || ne->type->name->parts.empty())
        return {};
    const sema::TypeRef* rt = ctx_.resolvedType(*ne->type);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return {};
    // DECLARATION-LESS, not merely "no `ast::TypeDecl`". `builtinTypeName` also
    // accepts the `builtinClassSym` shape — a `declaration` with a null `decl` —
    // and an IMPORTED user class is indistinguishable from it: the module loader
    // reconstructs the dependency's types as TypeSymbols with no `ast::TypeDecl`
    // (there is no AST for another module's source), so `builtinTypeName` hands
    // back the imported class's own name. MEASURED on the first spelling of this
    // fix: with the colliding user class moved into module A and imported by B,
    // ALL TWENTY names were still live — including `Random` and `Atomic`, which
    // #2973's guard does not reach either for the same reason.
    //
    // A `new` site's type node never resolves to the `builtinClassSym` shape for
    // a genuine built-in (that shape is how a CALL's RESULT type arrives, e.g.
    // `Stopwatch.StartNew()` — which reaches the arms through the separate
    // exprType probe, not this one). So requiring a declaration-less TypeRef
    // costs nothing here and is what excludes the imported user class.
    if (rt->declaration) return {};
    // fix #3482 (§28.12 / §28.9, v0.345): a MONOMORPHIZED type-parameter
    // head. `new T()` resolves to the type parameter `T`, whose SPELLING is
    // not a built-in head — but the instantiation's CONCRETE type is, and
    // that is the type the slot's representation is. Without this the head
    // stayed unnameable at a monomorphized head, and BOTH spellings were
    // wrong there: the `await using` twin read word 0 of the value as a
    // class vtable (ASan: SEGV @0x10) and the plain `using var` twin
    // registered no disposal at all (32 B leaked / 1 allocation).
    //
    // The resolution is the ONE the anchor's representation key uses
    // (`common::representationOf`), so the head name and the representation
    // cannot disagree — the #3419 shape this file has been bitten by twice.
    // fix #3482
    {
        const sema::TypeRef* concrete =
            common::representationOf(rt, &subst_.semaTypes());
        if (concrete && concrete != rt) {
            std::string_view head = builtinTypeName(concrete);
            if (!head.empty()) return head;
        }
    }
    if (builtinTypeName(rt).empty()) return {};
    return ne->type->name->parts[0];
}

// fix #3449 (§28.3 / §28.9 / §28.12, v0.283): see the header for the contract.
// The head resolution #2992's end-of-chain guard performed inline, lifted so
// that the guard and the `await using` fall-through that must reach it read the
// SAME answer. Order matters and is #2992's: the declared type wins, then the
// `new` spelling (via `newExprBuiltinHead`, which is what keeps a user `class
// EventSource` out of the built-in arms, #2991), then the initializer's type.
// per §28.3 / §28.9, fix #2992, fix #3449
std::string_view Emitter::usingVarBuiltinHeadName(
    const ast::LocalDecl* ld, const sema::TypeRef** headTyOut) {
    std::string_view headName;
    const sema::TypeRef* headTy = nullptr;
    if (ld->type) {
        headTy = ctx_.resolvedType(*ld->type);
        // fix #3482 (§28.12 / §28.9, v0.345): the head is the slot's
        // REPRESENTATION, so it is resolved MONOMORPHIZATION-AWARE: a
        // declared `T` names the instantiation's concrete type, not the
        // parameter. The same key the anchor's representation uses
        // (`common::representationOf`), so the head name and the
        // representation cannot disagree.
        headName = builtinTypeName(
            common::representationOf(headTy, &subst_.semaTypes()));
        if (!headName.empty())
            headTy = common::representationOf(headTy, &subst_.semaTypes());
    }
    if (headName.empty() && ld->initializer) {
        if (auto* ne = dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
            headName = newExprBuiltinHead(ne);
        if (headName.empty()) {
            headTy = ctx_.exprType(*ld->initializer);
            headName = builtinTypeName(
                common::representationOf(headTy, &subst_.semaTypes()));
            if (!headName.empty())
                headTy = common::representationOf(headTy, &subst_.semaTypes());
        }
    }
    if (headTyOut) *headTyOut = headTy;
    return headName;
}

bool Emitter::usingVarPinsBorrow(const ast::LocalDecl* ld) {
    bool pinned = ld->usingVarSourceIsBorrow;
    // fix #7387 / §28.10 (v0.345): the BARE-IDENTIFIER PARAMETER borrow — the
    // one borrow shape the ownership pass does NOT flag. §28.10's "using var
    // initialized from a borrow" lists it: "an unmarked read of a borrow-state
    // named binding (a plain parameter, a borrowing alias or loop variable, a
    // captured owned binding inside a closure)" — "the `using var` does **not**
    // assume a disposal obligation (derives: K2 — no obligation can be assumed
    // from a borrow): at scope end, no `Dispose()` is called, because the value
    // is not owned by this scope".
    //
    // The ownership pass's `usingVarSourceIsBorrow` flag does NOT cover it:
    // its bare-id arm recognizes a tracked local (#1285/#2071) and an `owned`
    // parameter (#3253) — a PLAIN parameter is neither, so the flag stayed
    // clear and every disposal arm below registered a scope-end disposal for a
    // BORROW. MEASURED on this tree (bezelc --sanitize=address, ASan):
    //
    //   public static method Take(src: IAsyncDisposable)
    //     using var x := src;              <- the callee DISPOSES the borrow
    //   ...
    //   Take(src); src.Dispose();          <- the caller reads freed memory
    //
    //   ==1600653==ERROR: AddressSanitizer: heap-use-after-free, READ of size 8
    //     freed by thread T0 here: #1 bz$Probe.Program$Take   <- the CALLEE
    //     previously allocated by:          #1 bz$async$Probe.Program$Main$Resume
    //
    // The DECLARED-type spelling disposes it too (`using var x: Res := src;`),
    // because `classOfLocal` reads the class off the DECLARED type and never
    // reaches its own bare-identifier parameter test — the ASYMMETRY the issue
    // reports ("the class-typed one is clean, the interface-typed one is not")
    // is an artifact of the INFERRED spelling, not of the type: with a declared
    // type BOTH shapes dispose the borrow.
    //
    // WHY THIS IS A CLASSIFICATION FIX AND NOT "DO NOT DISPOSE ANYTHING". The
    // test is the OWNERSHIP CLASSIFICATION of the SOURCE (§28.3's K1): an
    // `owned` parameter is an OWNED transfer and its `using var` twin still
    // disposes (the ownership pass's own #3253 pin keeps that shape exactly as
    // it was — this test declines it, so the flag alone decides it, and the
    // flag says BORROW for that shape too, so the parameter's own §28.3 K3.14
    // auto-drop remains the single disposer). A `ref` or `out` parameter is a
    // borrow. Only the plain (non-`owned`) parameter is the borrow shape this
    // adds, and the CALLER keeps the disposal obligation (§28.3).
    // A value or string parameter lends nothing: an `Object` local that starts
    // with its box owns the instance a later store leaves in it (fix #7075,
    // §36.3 *Adoption*, v0.390).
    if (!pinned && usingVarRhsIsPlainParameterBorrow(ld) &&
        !(ld->autoDropAtScopeEnd && ownedClassLocalSlotIsObjectTyped(ld) &&
          adoptedObjectSafeStoreSource(ld->initializer.get())))
        pinned = true;
    // fix #6194 / §30.11 / §28.10 (v0.345): a `using var` (or `await using
    // var`) over a STORED-TASK SOURCE's `Task` property is a §28.10
    // BORROW-PIN. §30.11: "The **source owns the task object** its `Task`
    // property exposes. A read of the property is a **borrow** of the task ...
    // there is no first-read ownership transfer ... the source's disposal is
    // the task's single disposal." The binding therefore assumes NO
    // obligation: at scope end nothing is disposed of the task — the SOURCE
    // disposes it, exactly once, when it is itself disposed.
    //
    // MEASURED on this tree's base (c5e8992d), AOT, ASan:
    //
    //   using var tcs := new TaskCompletionSource<int>();
    //   using var t  := tcs.Task;      -> rc=124 (HANG, 20 s limit)
    //   using var tcs := new TaskCompletionSource<int>();
    //   var      t  := tcs.Task;      -> rc=77  (correct)
    //
    // The mechanism, measured with a debugger: the `using var` over the
    // property read registered a `d.task` scope-end disposal (the plain-`var`
    // twin does not — `taskLocalInitializerIsBorrowSource` reads a member
    // access as a storage READ, so the plain twin owns no frame). That
    // disposal fire-and-forgot the TCS's INNER task at scope end, freeing it;
    // the TCS's own scope-end release then read the SAME inner task again
    // (`bz_tcs_task` → `bz_task_is_error`) — a use-after-free, which under
    // ASan is a SEGV when the task is still pending and a HANG (a lock on a
    // destroyed mutex) when the task was already complete. The `await using`
    // spelling hangs the same way.
    //
    // §30.11 names the canonical spelling `return await tcs.Task;`, which
    // works today; this is the BOUND spelling of the same borrow.
    if (!pinned && usingVarRhsIsStoredTaskPropertyBorrow(ld)) pinned = true;
    // §36.4, §38.4 (v0.387): a join whose arms take a field or mint owns its value,
    // and an atom classifies as its body does (§17.15). The ownership pass holds
    // as a borrow a join of a built-in exception type or with a cast in an arm, and
    // an atom whose body takes such a field or is a cast.
    //
    // Not where the local's type is a reference and an arm gives a value. Sema types
    // `(case c of 0 => E, _ => null)` as `Object?` also where `E` is a choice: the
    // slot then holds the choice itself, and no disposal goes by that type.
    const auto isPointer = [this](const sema::TypeRef* t) {
        llvm::Type* const lowered = t ? lowerTypeRef(resolveTypeParamRef(t)) : nullptr;
        return lowered && lowered->isPointerTy();
    };
    const auto referenceOverValue = [&] {
        if (!isPointer(ld->type ? ctx_.resolvedType(*ld->type)
                                : ctx_.exprType(*ld->initializer)))
            return false;
        return !common::everyValueLeaf(
            ld->initializer.get(), ctx_, [&](const ast::Expr& leaf) {
                return isPointer(ctx_.exprType(leaf));
            });
    };
    if (pinned &&
        (dynamic_cast<const ast::ConditionalExpr*>(ld->initializer.get()) ||
         dynamic_cast<const ast::CaseExpr*>(ld->initializer.get()) ||
         dynamic_cast<const ast::BinaryExpr*>(ld->initializer.get()) ||
         dynamic_cast<const ast::BindExpr*>(ld->initializer.get())) &&
        common::producesFreshOwnedValue(*ld->initializer, ctx_) &&
        !movesLocalUnderWrapper(ld->initializer.get(), ctx_) && !referenceOverValue())
        pinned = false;
    return pinned;
}

bool Emitter::localDisposesItsValue(const ast::LocalDecl* ld) {
    return ld->initializer && (ld->isUsing || ld->autoDropAtScopeEnd) &&
           !usingVarPinsBorrow(ld) &&
           !(ld->isUsing && movesLocalUnderWrapper(ld->initializer.get(), ctx_));
}

void Emitter::registerUsingDisposal(const ast::LocalDecl* ld) {
    if (disposeStack_.empty()) return;
    auto it = locals_.find(ld);
    if (it == locals_.end()) return;

    // §14.1: in the body of an instantiation, a local whose initializer hands a
    // `T` over is disposed as a local of the argument's type. The arms below ask
    // the initializer for a built-in head, so it has the argument's type while
    // they run. An initializer that lends its value (§36.5) keeps the erased one.
    struct AtArgumentType {
        sema::SemaContext& ctx;
        const ast::Expr* init;
        sema::TypeRef* erased;
        ~AtArgumentType() {
            if (erased) ctx.setExprType(init, erased);
        }
    } atArgument{ctx_, ld->initializer.get(), nullptr};
    if (sema::TypeRef* own =
            ld->initializer && common::producesFreshOwnedValue(*ld->initializer, ctx_)
                ? ctx_.exprType(*ld->initializer)
                : nullptr) {
        const sema::TypeRef* argument =
            common::representationOf(own, &subst_.semaTypes());
        if (argument != own && argument->kind == sema::TypeRef::Kind::Named &&
            !argument->declaration) {
            atArgument.erased = own;
            ctx_.setExprType(ld->initializer.get(),
                             const_cast<sema::TypeRef*>(argument));
        }
    }

    // fix #3483 / #7328 / #5653 / #3516 / #3515 / #7338 / #3482 (§28.12,
    // v0.345): THE ANCHOR's two CODEGEN pieces, extracted as local lambdas so
    // the two call sites that need them — the BUILT-IN-INTERFACE arm below and
    // the `await using` block further down — cannot drift apart (#3419's
    // "duplicated classification predicates" shape).
    //
    // (1) The slot's REPRESENTATION: the right-hand side's OWN type. §28.12:
    // "`await using` selects the logical-disposal path by the class of the
    // object the binding HOLDS ... never by the binding's static type". For a
    // `new C()` right-hand side it is the CONSTRUCTED type — the RUNTIME
    // class. It is read from the `new` node's own type, because a COERCING
    // binding (`await using var d: IAsyncDisposable := new Solo();`) types
    // the initializer with the DECLARED type, and the declared type says only
    // what the holder PROMISES. Resolved MONOMORPHIZATION-AWARE through the
    // live instantiation's substitution, so a `new T()` at `T = Stopwatch` can
    // be named at all (#3482).
    auto awaitUsingRepresentation =
        [&](const ast::LocalDecl* d) -> const sema::TypeRef* {
        const sema::TypeRef* repTy = nullptr;
        if (d->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(d->initializer.get())) {
                if (ne->type) repTy = ctx_.resolvedType(*ne->type);
            }
            if (!repTy) repTy = ctx_.exprType(*d->initializer);
        }
        return common::representationOf(repTy, &subst_.semaTypes());
    };
    // (2) The `await using` slot's CLASS disposal: the awaited
    // `DisposeAsync` and §28.12 step 2's reclamation, both keyed on the
    // REPRESENTATION's class.
    auto registerAwaitUsingClassDisposal = [&](const ast::LocalDecl* d,
                                               const sema::TypeRef* repTy,
                                               llvm::AllocaInst* slot) {
        Disposal dd{slot, nullptr};
        dd.asyncDispose = true;
        const sema::TypeSymbol* cls = nullptr;
        if (!d->usingVarSourceIsBorrow && repTy &&
            repTy->kind == sema::TypeRef::Kind::Named)
            cls = repTy->declaration;
        if (!cls) cls = classOfLocal(d);
        if (cls && cls->kind == ast::TypeDeclKind::Class) {
            // fix #7531 (§28.12 / §14.2 rule 1, v0.350): the awaited member
            // is the ONE predicate's answer — the interface's `DisposeAsync`
            // on a class that nominally implements `IAsyncDisposable` — the
            // same answer the reclaim population and the run-time entry
            // (declareVtables Pass D) key on. The name-only
            // `findMethodByName(cls, "DisposeAsync")` this replaces awaited
            // `DisposeAsync(): int` (SEGV at 0x17) and a wrong-arity overload
            // of a conforming class, and awaited a well-formed `DisposeAsync`
            // on a class that does not implement the interface, which §28.12
            // says "takes the synchronous disposal". Null here ⇒ the slot is
            // marked for the run-time dispatch below, whose entry such a
            // class also lacks ⇒ synchronous.
            sema::MethodSymbol* dams = asyncDisposableDisposeAsyncOf(cls);
            if (dams) {
                auto fnIt = methodFns_.find(dams);
                if (fnIt != methodFns_.end()) {
                    dd.disposeAsyncFn = fnIt->second;
                    // fix #3470 / §28.12 step 2: carry the class this single
                    // resolution answered, so the emit site's physical
                    // reclamation (disposerReclaimFns_) is keyed on the SAME
                    // answer as the DisposeAsync call and cannot drift from
                    // it.
                    //
                    // fix #3515 (§28.12 step 2, v0.345): the step 2
                    // RECLAMATION is keyed on the class whose reclamation the
                    // awaited `DisposeAsync` belongs to. The pre-fix key was
                    // the DECLARED class, which stranded a derived level's
                    // `owned` fields behind a base-typed head. The key is the
                    // REPRESENTATION's class — the runtime class — EXCEPT
                    // where the declared class has a reclamation of its own:
                    // that exception is the per-level rule §28.12 step 2
                    // states ("at each level of the reclamation chain the
                    // destructor body is skipped if that level declares or
                    // overrides a non-`abstract` `DisposeAsync`"), which the
                    // base chain (`Emitter::emitBaseDisposeChain`, in a file
                    // this lane does not own) does not implement — it chains
                    // to each base's CORE, so a base level's destructor body
                    // runs even when that level declares a non-abstract
                    // `DisposeAsync`. Re-keying the reclamation onto the
                    // runtime class would therefore RUN a destructor body
                    // §28.12 step 2 says to skip, so the pre-fix key is kept
                    // until the chain implements the rule. #3515's remaining
                    // half is that chain.
                    {
                        const sema::TypeSymbol* declCls = classOfLocal(d);
                        if (declCls &&
                            disposerReclaimFns_.count(declCls))
                            dd.asyncDisposeCls = declCls;
                        else
                            dd.asyncDisposeCls = cls;
                    }
                    // fix #7887 / #7941 (§28.12 step 1/2, v0.355): carry the
                    // head's PER-INSTANTIATION type reference. §28.12 step 2's
                    // reclamation of a GENERIC head is per-INSTANTIATION: the
                    // owned-field classification and the field offsets are the
                    // instantiation's (§28.5 / §14.1), so the reclaim
                    // function must be built from the instantiation's type
                    // ARGUMENTS — which the bare `Der<T>` TypeSymbol
                    // `asyncDisposeCls` carries cannot. `repTy` is the
                    // representation type (`Der<int>`), already resolved at
                    // this site. Null for every non-generic head.
                    dd.asyncDisposeRef = repTy;
                    // fix #3493 / §28.12 step 1 (v0.283): the SAME `dams`
                    // this resolution already answered, asked of the
                    // authority that already decides "does this method
                    // dispatch through the vtable" — `vtableSlot_`, populated
                    // by `buildVtable` in `declareVtables()`, which runs
                    // before any body is lowered. No second classification:
                    // `isVirtual` decides membership, and this reads its
                    // result.
                    //
                    // Absent ⇒ non-virtual ⇒ §12.2's no-hiding rule means no
                    // subclass can declare a `DisposeAsync` at all, so
                    // `disposeAsyncFn` is already the only implementation any
                    // runtime type in this slot can have, and the direct call
                    // stays exact.
                    auto vsIt = vtableSlot_.find(dams);
                    if (vsIt != vtableSlot_.end())
                        dd.disposeAsyncVSlot =
                            static_cast<int>(vsIt->second);
                }
            }
        }
        // fix #3483 / #7417 (§28.12, v0.350; the #3493 ruling, option 2): no
        // awaitable `DisposeAsync` could be NAMED from the slot — the head is
        // an interface (`IAsyncDisposable`, `IDisposable`, a user interface)
        // or a class that does not implement it, and the right-hand side does
        // not settle the run-time class (a call, a field, a conditional). That
        // is not "the object has no `DisposeAsync`": §28.12 "the
        // `DisposeAsync` awaited is the run-time object's ... never by the
        // binding's static type", through "a base-class static type that does
        // not implement `IAsyncDisposable`" and "through any interface". So
        // the OBJECT decides at scope exit, through its `IAsyncDisposable`
        // dispatch entry (declareVtables Pass D); only an object whose class
        // has no entry takes the synchronous disposal — "Only an object whose
        // class does not implement `IAsyncDisposable` takes the synchronous
        // disposal above". Every slot reaching here already has its word 0
        // read as a CLASS vtable by that synchronous fallback
        // (`emitDisposeAndReclaim`'s slot-2 dispatch), so the lookup's read
        // of slot 1 (the itmap) assumes nothing the fallback did not.
        // A statically-named VALUE-kind class (a record) has no vtable word
        // and is left as it was.
        if (!dd.disposeAsyncFn &&
            (!cls || cls->kind == ast::TypeDeclKind::Class ||
             cls->kind == ast::TypeDeclKind::Interface))
            dd.disposeAsyncVSlot = kDisposeAsyncRunTimeDispatch;
        // disposeAsyncFn == null otherwise → sync fallback (emitDisposals
        // handles it).
        disposeStack_.back().push_back(dd);
    };

    // §28.10 / §28.3 (v0.184, #1661): a `using var` the ownership pass flagged a
    // BORROW-PIN registers NO disposal — its real owner disposes it. This holds
    // for a borrow-local alias, a borrowing-loop element, and (v0.184) a
    // borrowed-meet if/case expression (`using var x: Res := b1 if c else b2;`).
    // A TYPED borrow-pin otherwise reaches classOfLocal below, which returns the
    // declared class regardless of ownership — a double-free of the borrow at
    // scope end. Honor the flag uniformly here so no disposal path can dispose a
    // pin. (The untyped bare-identifier pin was already handled inside
    // classOfLocal; this generalizes it to the typed and if/case forms.)
    //
    // fix #2769 / §29.11 / §23.3 / §28.9: the OWNERSHIP-pass borrow-pin
    // (propertyGetterIsRecognizedBorrow's signature-level §28.6 verdict) is
    // too coarse for a BLOCK-BODIED property whose declared return type is
    // an iterator-format interface — the #2703 representation path mints a
    // fresh wrapper frame inside the getter call, the caller OWNS that frame
    // (slot-1 Dispose frees it), and the `using var` must register the
    // scope-end disposal. Override the pin narrowly: only when the init is a
    // MemberAccessExpr whose property symbol has a block-bodied getter AND
    // the local's effective type is one of the four iterator-format
    // interfaces. The same predicate gates `ownsSource` below (the
    // registerIterableSourceDisposal twin already has its own equivalent
    // arm, which the `using var` path does NOT have to gate against here
    // — both paths reach the same `isSyncIterEnum` arm that registers the
    // iterEnumDispose, and only ONE of them fires per LocalDecl).
    // // per #2769, #2703
    if (ld->usingVarSourceIsBorrow && ld->initializer) {
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                ld->initializer.get())) {
            if (blockGetterOf(ctx_.exprSymbol(*ma))) {
                // The override is FURTHER gated on the local's effective type
                // being one of the four iterator-format interface heads —
                // §28.6's signature-level borrow-pin remains correct for the
                // class-typed-block-bodied case (#2137's family: a
                // `Widget`-typed getter whose body returns `_w`, where the
                // Widget dtor fires exactly once on the holder and the
                // using-var's slot must NOT dispose). The §29.2 wrap-mint
                // (and the corresponding #2703 reclaim) is specific to the
                // declaration-less iterator-format interfaces — those are
                // the only declared types that the §29.2 representation
                // path produces a fresh wrapper frame for.
                const sema::TypeRef* lt =
                    ld->type ? ctx_.resolvedType(*ld->type)
                             : ctx_.exprType(*ld->initializer);
                // fix #3419 (§29.2, v0.283): read the shared head classifier.
                bool isIterFmt =
                    lt && lt->kind == sema::TypeRef::Kind::Named &&
                    !lt->declaration && lt->astNode && lt->astNode->name &&
                    !lt->astNode->name->parts.empty() &&
                    common::isIterFormatEnumerableHead(lt->headName());
                if (isIterFmt) {
                    // Re-set so the downstream arms see the correct value.
                    // Don't write back to the AST — the OWNERSHIP pass's
                    // verdict is the authority for everything but this one
                    // carve-out.
                    const_cast<ast::LocalDecl*>(ld)->usingVarSourceIsBorrow =
                        false;
                }
            }
        }
    }
    // fix #2779 / §29.2 / §29.11 / §23.3 / §28.3 K3 / §28.9 (v0.240): the
    // `using var e := s.E;` BOUND-SPELLING twin of the
    // registerIterableSourceDisposal widening above. The OWNERSHIP pass's
    // §28.10 borrow-pin (signature-level §28.6 verdict for an interface-
    // dispatched property read) sets `usingVarSourceIsBorrow = true`, and
    // the early-return above skips the disposal registration. The wrap-
    // creator fires UNCONDITIONALLY for the iterator-format-typed read, so
    // the local OWNS the wrapper frame and the using-var must register the
    // scope-end iterEnumDispose (the same `isSyncIterEnum` arm below). The
    // override mirrors the block-bodied carve-out immediately above and is
    // FURTHER gated on the iterator-format local-effective-type, the same
    // §28.6 / #2137 family defence preserved by that carve-out. // per
    // #2779, #2703, #2174
    if (ld->usingVarSourceIsBorrow && ld->initializer) {
        if (isInterfaceDispatchedIteratorRead(ld->initializer.get())) {
            const sema::TypeRef* lt =
                ld->type ? ctx_.resolvedType(*ld->type)
                         : ctx_.exprType(*ld->initializer);
            // fix #3419 (§29.2, v0.283): read the shared head classifier.
            bool isIterFmt =
                lt && lt->kind == sema::TypeRef::Kind::Named &&
                !lt->declaration && lt->astNode && lt->astNode->name &&
                !lt->astNode->name->parts.empty() &&
                common::isIterFormatEnumerableHead(lt->headName());
            if (isIterFmt)
                const_cast<ast::LocalDecl*>(ld)->usingVarSourceIsBorrow = false;
        }
    }
    // fix #3418 (§28.6 / §29.2 / §28.3 / §28.10, v0.283): the THIRD carve-out
    // of the §28.10 borrow-pin, and the first one that does not need its own
    // predicate. #2769 and #2779 each lifted the pin for one syntactic shape of
    // an iterator-format initializer; the fact both were reaching for is
    // simply *did the §29.2 decl-site coercion mint a wrapper frame for this
    // declaration* — and `lowerLocalDecl` answers that itself, in
    // `iterFormatWrappedDecls_` (#2975's `v != preIterWrap` self-report, which
    // `lowerStmt` populates IMMEDIATELY before this registration runs).
    //
    // The pin is about the SOURCE object: §28.10 says a borrow-pinned
    // `using var` registers no disposal — "at scope end, no `Dispose()` is
    // called, because the value is not owned by this scope" (the phrase "its
    // real owner disposes it", which an earlier revision of this comment
    // attributed to §28.10, appears nowhere in the spec; it came from the code
    // comment above).
    // That is true of the source and FALSE of the wrapper frame — a fresh
    // `calloc` this declaration alone holds, which nothing else ever frees (the
    // source collection's own binder disposes the BACKING, not the wrap). So
    // when the coercion minted a frame the pin must not suppress the frame's
    // scope-end slot-1 Dispose. MEASURED on 3443cf5 (i.e. WITH #3384), 50
    // executions: `using var e: IEnumerable<Item> := a;` over a named
    // `OwningArray<Item>` leaked 1600 B / 50 allocs, the `IOwningEnumerable`
    // twin 1200 B / 50, and a `Stack<int>` source at the `IEnumerable<int>`
    // head 1600 B / 50 — byte-identical to the plain-`var` leak #3384 closed,
    // with only the `using var` keyword differing.
    //
    // The lift cannot reach any OTHER disposal arm. The coercion's own gate
    // requires an explicit declared type whose head is `IEnumerable` or
    // `IOwningEnumerable` (declaration-less Named), so membership in the report
    // IMPLIES `isSyncIterEnum` below is true and `wrappedHere` is true there,
    // hence `ownsSource` is true and that arm registers the iterEnumDispose and
    // returns. No class/collection/dynamic arm is reachable for a lifted decl,
    // which is what the #2769 / #2779 carve-outs had to add an explicit
    // iterator-format head test to guarantee.
    // fix #3437: that implication was FALSE for the `await using` spelling when
    // this was written — the `isSyncIterEnum` arm was gated `!ld->isAwaitUsing`,
    // so a lifted `await using var e: IEnumerable<T> := …` skipped it and landed
    // in the collection / generic-async arms over a wrapper frame (an ASan SEGV
    // in `bz_array_free`, and a MoveNext-as-Dispose read, respectively). The
    // gate is gone, so the sentence above now holds for both spellings, which is
    // the property this lift depends on.
    // narrow #3418: the lift is PER-LOWERING, so it must NOT be written back
    // into the AST. `iterFormatWrappedDecls_` is deliberately per-lowering —
    // that is the whole point of #3384's `else erase` above, whose comment
    // records that a verdict retained across generic instantiations is "a claim
    // over a frame that was never minted … a double-free, strictly worse than
    // the leak". A `const_cast` write-back latched `usingVarSourceIsBorrow` OFF
    // permanently, which reintroduces exactly that hazard by another route: a
    // generic body lowered twice, where the coercion MINTS in lowering 1 and
    // takes one of `wrapUserClassAsIEnumerable`'s five decline paths in
    // lowering 2, would enter lowering 2 with the pin already gone AND no
    // report entry — falling through to `rawUserClassInBuiltinInterfaceSlot`'s
    // dynamicDispose arm, or for a CallExpr init back to `ownsSource = isCall`,
    // and DISPOSING A BORROW. #2769 / #2779 are immune because their gates are
    // syntactic and lowering-invariant; this one is not. Keep it local.
    bool pinned = usingVarPinsBorrow(ld);
    // The ORDER matters: the #3418 lift below must still see this pin, because
    // that lift is what keeps a §29.2-minted ITERATOR-FORMAT wrapper frame
    // disposable — the frame is a FRESH allocation this declaration alone
    // holds, and the borrow pin is about the SOURCE, not about the frame.
    if (pinned && iterFormatWrappedDecls_.count(ld)) pinned = false;
    if (pinned) return;

    // fix #2975 (§29.7 / §29.3 / §28.3 / §28.2 / §8.1, v0.240): a slot declared
    // at a BUILT-IN INTERFACE HEAD that actually holds a RAW USER-CLASS
    // INSTANCE. §8.1 makes every such declaration legal (`class MyE:
    // IEnumerable<int>`, `class MyE: IList<int>`), and the value in the slot is
    // then an ordinary class object with the CLASS vtable — Dispose at slot 2.
    //
    // Two measured failures this replaces, on 618c0c8:
    //   * `using var e: IEnumerable<int> := new MyE();` took the isSyncIterEnum
    //     arm below and dispatched vtable slot 1, which for a class object is
    //     the `itmap$` interface-map GLOBAL — AddressSanitizer reported
    //     "SEGV ... Maybe a wild jump? #0 itmap$MyE".
    //   * `using var e: IList<int> := new MyE();` matched NO arm at all
    //     (`classOfLocal` returns null the moment the declared type carries no
    //     user declaration), so the instance was never disposed — LSan: "Direct
    //     leak of 16 byte(s) in 1 object(s)".
    // Both are answered by the SAME fact, so they are answered in one place:
    // dispose the object the way the value's own representation requires. This
    // is exactly the dispatch the explicit `e.Dispose()` spelling already takes
    // through such a slot (measured clean on the same build) — `dynamicDispose`
    // → `emitDisposeAndReclaim`: the object's own vtable slot 2 (most-derived
    // Dispose + base chain, §28.2 idempotent) then reclaim, null-guarded, with
    // the slot nulled after so any further disposal through it is a no-op.
    //
    // A NAMED-owner source registers NOTHING: `using var r := new MyE(); var e:
    // IEnumerable<int> := r;` is an alias, `r` disposes it once, and a second
    // registration here would double-free. (On 618c0c8 that shape ALSO wild-
    // jumped, via the same wrong arm.)
    //
    // Checked BEFORE the isSyncIterEnum arm because that arm's whole premise —
    // "the value in this slot is in iterator format" — is what fails here.
    {
        bool srcIsNamedOwner = false;
        if (rawUserClassInBuiltinInterfaceSlot(ld, &srcIsNamedOwner)) {
            if (srcIsNamedOwner) return;
            // fix #3483 / #7328 (§28.12, v0.345): an `await using` binding at
            // a BUILT-IN INTERFACE head must NOT take this SYNCHRONOUS
            // vtable-slot-2 disposal. §28.12: "the `DisposeAsync` awaited is
            // the run-time object's ... through any interface —
            // `IAsyncDisposable` or one deriving from it ... or another such
            // as `IDisposable`, which every class implements. Only an object
            // whose class does not implement `IAsyncDisposable` takes the
            // synchronous disposal". Registering the sync disposal here ran
            // the DESTRUCTOR and never awaited the `DisposeAsync` (#3483,
            // #7328). The `await using` block below decides the slot's
            // obligation; this arm remains its twin for the `using var`
            // spelling.
            if (ld->isAwaitUsing) {
                registerAwaitUsingClassDisposal(
                    ld, awaitUsingRepresentation(ld), it->second);
                return;
            }
            Disposal d{it->second, nullptr};
            d.dynamicDispose = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }

    // §29.11 (#943): a sync `using var source := P.Seq();` whose value is a
    // vtable-backed re-iterable IEnumerable<T>/IOwningEnumerable<T> (yield-iterator
    // result, or an array/user-class wrapped into one) is disposed via the
    // iterator-format slot-1 Dispose (iterEnumDispose) — the for-in clones a fresh
    // enumerator per loop and never disposes the named source. Without this the
    // source frame leaks (the generic dispose paths below do not recognise the
    // declaration-less iterator type). Mirrors the IAsyncEnumerator using-var
    // handling in the await-using branch below. Only fires for the owning
    // initializer kinds (a CallExpr/NewExpr producer, or an init wrapped at the
    // decl site) — a bare alias (`using var b := a;`) is excluded so the aliased
    // owner remains the sole disposer.
    //
    // fix #1525 (piece 2 discovery) / §29.7/§29.11/§30.7 (v0.228): the SAME leak
    // affects the async ENUMERABLE names (`IAsyncEnumerable<T>` /
    // `IOwningAsyncEnumerable<T>` — an async iterator method's OWN declared
    // return type, e.g. `using var src := Gen();`). Disposal here is always
    // SYNCHRONOUS (the iterator-format vtable's slot-1 Dispose, exactly as for
    // the sync names) — `IAsyncEnumerable<T>` does not itself extend
    // `IAsyncDisposable` (only the ENUMERATOR interfaces
    // `IAsyncEnumerator<T>`/`IOwningAsyncEnumerator<T>` do, handled separately
    // below in the `ld->isAwaitUsing` branch for the `await using var en :=
    // src.GetAsyncEnumerator(...)` manual-protocol spelling, #759/#1268), so a
    // plain (non-`await`) `using var` is the only legal spelling and was falling
    // through every branch below to no disposal registration at all — a 64-byte
    // frame leak confirmed under LSan with a single `await for` loop, no
    // abandonment or re-iteration required to trigger it.
    //
    // fix #3437 (§28.12 / §29.1 / §29.7 / §29.11, v0.283): this arm no longer
    // excludes `await using`. The `!ld->isAwaitUsing` gate that stood here made
    // the SPELLING decide the disposal, but the six names below name a
    // REPRESENTATION — the iterator-format frame, vtable [0]=td, [1]=Dispose,
    // [2]=MoveNext, [3]=Current — and the representation is the same whichever
    // keyword bound it.
    //
    // WHY, stated correctly. An earlier revision of this comment justified the
    // change with "none of the six is `IAsyncDisposable`". That is FALSE, and
    // the false half is IN this list: stdlib §4.13 (v0.283) declares
    // `public interface IOwningAsyncEnumerable<T>: IAsyncDisposable where T:
    // class` (stdlib §4.13). THREE iteration interfaces carry
    // `IAsyncDisposable` — `IAsyncEnumerator`, `IOwningAsyncEnumerator` and
    // `IOwningAsyncEnumerable` — not two. The over-broad reading came from the
    // #1525 paragraph above, which is correct about `IAsyncEnumerable`
    // specifically and was wrongly generalised to all six names.
    //
    // The justification that holds is §28.12's own synchronous-fallback clause.
    // Asynchronous cleanup "runs only where the program wrote `await using`
    // (whose implicit `finally` awaits `DisposeAsync` on both the normal and
    // exception edges of an async body, with §29.7's synchronous fallback on
    // early iterator abandonment)" — §28.12 verbatim, v0.283. §29.7 is the
    // matching half: "When a consumer stops iterating early — `break`,
    // exception, or `using var` ending before exhaustion — the iterator is
    // disposed", running the pending cleanups "including, via §28.12's
    // synchronous-fallback path, `await using var` disposals" — §29.7 verbatim,
    // v0.283. A synchronous disposal of an iterator frame is therefore the
    // spec's DEFINED degraded behaviour, not a liberty taken here.
    //
    // And it is the path that runs either way. The value at any of these heads
    // is an iterator-format frame, so no `DisposeAsync` function pointer is
    // reachable through it: `classOfLocal` cannot answer for a declaration-less
    // builtin interface head, `disposeAsyncFn` stays null, and
    // `emitAsyncDisposeAwaitAndFree` degrades to the synchronous
    // `emitDisposeAndReclaim` by its own documented contract. So this change
    // does NOT trade an awaited `DisposeAsync` for a synchronous one — no await
    // was ever emitted at these heads, before or after. It changes only WHICH
    // synchronous disposal runs: the frame's own slot-1 Dispose, instead of
    // reading word 0 as a class vtable and calling slot 2.
    //
    // That is the disposition #2739 recorded for the builtin collections — "an
    // `await using var` over a builtin collection has no user-async-disposable
    // shape (no DisposeAsync to await) so the `await` is a no-op — apply the
    // same synchronous collection disposal" — reached here by §28.12/§29.7
    // rather than by an `IAsyncDisposable` claim that does not hold. (Driving
    // `DisposeAsync` through an iterator frame at all would need the async
    // unwind driver §30.7 records as "deferred future work, not foreclosed";
    // that is not what stood here before, and not what this is.)
    //
    // What the gate cost, MEASURED on 1e3861a (`bezelc --sanitize=address`):
    //   * `await using var e: IEnumerable<int> := a;` over a named `Array<int>`
    //     and the `:= new Array<int>(2, 7)` twin both reached the `isAwaitUsing`
    //     branch's COLLECTION arm — `collectionTypeOfLocal` answers from the
    //     INITIALIZER's type (`Array<int>`) while the slot holds the §29.2
    //     wrapper frame the decl-site coercion minted — and ran `bz_array_free`
    //     over that frame, freeing its word-1 field as `data`: ASan
    //     "SEGV on unknown address 0x589a50 ... in bz_array_free". Both crash;
    //     the `using var` twin returns 14 cleanly.
    //   * `await using var en := Gen();` at an `IEnumerator<int>` yield-iterator,
    //     abandoned after one `MoveNext`, reached the generic `asyncDispose`
    //     fallback with a null `disposeAsyncFn` → `emitDisposeAndReclaim` →
    //     `emitDynamicDispose` read the frame's word 0 as a CLASS vtable and
    //     called slot 2, which in the iterator format is MoveNext, not Dispose:
    //     the frame was RESUMED and then freed without its pending `using var`
    //     disposals ever running — 540000 B / 1000 allocs over 500 executions.
    //     The `using var` twin is clean and returns 249. The RESUMPTION is the
    //     headline, not the free: dispatching slot 2 DRIVES THE STATE MACHINE,
    //     so the scope-end "disposal" silently executes user statements from the
    //     iterator body that the program never asked to run. Measured with a
    //     generator incrementing a borrowed counter cell between yields, driven
    //     by exactly ONE explicit `MoveNext`: the cell reads 2 under
    //     `await using` and 1 under the `using var` twin (probe returns 210 vs
    //     110; both 110 with this fix).
    //   * the two heads with no wrapper and no matching collection predicate
    //     leaked outright: `IOwningEnumerator<Item>` 328800 B / 900 allocs over
    //     300 abandoned executions, and `IOwningAsyncEnumerable<Item>`
    //     384300 B / 1500 over 300 — the latter being exactly the
    //     `IAsyncDisposable`-bearing head the retired justification above was
    //     wrong about.
    // Routing all six here gives every one of them the slot-1 Dispose the plain
    // spelling already gets. // per §28.12, §29.1, §29.7, #3437, #2739
    if (ld->initializer) {
        const sema::TypeRef* lt = ld->type ? ctx_.resolvedType(*ld->type)
                                           : ctx_.exprType(*ld->initializer);
        // issue #1002 / §29.11: also match a `using var e := arr.GetEnumerator()`
        // whose value is the builtin IEnumerator<T>/IOwningEnumerator<T> sentinel
        // (an iterator-vtable enumerator, slot-1 Dispose). Without this the
        // enumerator struct leaks at scope end (the generic dispose paths below
        // do not recognise the declaration-less iterator type). Its slot-1
        // Dispose frees only the wrapper struct (it borrows the array), so this
        // is exactly-once and never double-frees the separately owned array.
        bool isSyncIterEnum =
            lt && lt->kind == sema::TypeRef::Kind::Named && !lt->declaration &&
            lt->astNode && lt->astNode->name &&
            !lt->astNode->name->parts.empty() &&
            // fix #3419: the five prior spellings of the enumerable-wrap grid
            // were each repaired independently and then drifted again on the
            // next family member. This sixth spelling (the #3418 site, at the
            // `using var` admission) now reads the shared authority
            // (`common::isIteratorFormatDispatchHead`, declared in
            // src/common/BuiltinRegistry.hpp) instead of carrying its own
            // six-name copy. // per §29.2 / §29.11 / §28.6, #3419
            (common::isIteratorFormatDispatchHead(lt->headName()) ||
             // fix #9781 (stdlib §5; §28.3 / §28.9, v0.360): a named
             // `IOrderedEnumerable<T>` holds the same owning vtable-backed
             // snapshot an `IEnumerable<T>` does, so a `using var` of it is
             // released by the same slot-1 Dispose (the #2992 guard below
             // reported the missing arm, and the snapshot leaked).
             lt->headName() == "IOrderedEnumerable");
        if (isSyncIterEnum) {
            // fix #3418 (§28.6 / §29.2 / §28.3, v0.283): the `using var` twin
            // of #3384. What stood here was a THIRD, independent spelling of
            // the wrap creator's admissible (declared head x initializer
            // family) grid — narrower even than the one #3384 replaced on the
            // plain-`var` side: it admitted only a head-`Array` initializer or
            // a declaration-carrying one, not even the `Set`/`OwningSet` arm.
            // Every frame the coercion minted outside that re-spelling was
            // therefore minted and never claimed, and nothing else frees a
            // wrapper frame.
            //
            // Same repair as #3384, for the same reason: ask the WRAP CREATOR
            // what it did rather than re-deriving it. `lowerLocalDecl`'s §29.2
            // coercion reports every frame it minted for this decl in
            // `iterFormatWrappedDecls_` (#2975's `v != preIterWrap`
            // self-report), `lowerStmt` runs that coercion immediately before
            // this registration, and the report is CLEARED when the coercion
            // declines — so the claim is EQUAL to the mint by construction, not
            // merely a subset of it, and cannot drift again. This is the fifth
            // duplicated-classification-predicate defect in this area (#3355,
            // #3392, #3384, #3376), tracked structurally as #3419.
            //
            // CLAIM SUBSET-OF MINT (the dangerous direction — claiming an
            // unminted frame is a double-free, strictly worse than the leak):
            // the set has exactly ONE writer, under the coercion's own
            // observation, and is never widened by a second predicate here. The
            // rewrite differs from the old positive list only in the SAFE
            // direction (it is NOT a strict superset, as an earlier revision of
            // this comment claimed: the old predicate said true for any
            // `initTR->declaration != nullptr`, where the new one says false
            // when `wrapUserClassAsIEnumerable` declines — and that old TRUE was
            // #2975's wild-jump, intercepted first at the count() guard), so no
            // existing claim is lost. Every helper the coercion can call frees
            // only the frame it minted — the borrowing wraps free `self`, and
            // `wrapArrayAsIOwningEnumerator` frees `self` plus an
            // advanced-but-untaken pending it owns per §29.1 — never the source
            // backing, so no source binder is double-freed.
            bool wrappedHere = iterFormatWrappedDecls_.count(ld) != 0;
            // fix #7594 (§17.8, v0.350): `using var e := h.Mk()!;` is the bare
            // `using var e := h.Mk();` — the producer is the operand of `!`.
            // fix #7960 (§28.8.1, v0.357): `move X` transfers the obligation
            // to this binding (the source is left moved-from), so the move is
            // an ownership source exactly as a producer call is.
            bool ownsSource =
                // fix #8255 / #11318 (§25 / §29.2 / §29.11, v0.377): a CALL
                // initializer — a call to a method, or a USE of a user
                // OPERATOR (§25 makes an operator a `public static` method, so
                // both name a method and both produce a fresh frame the same
                // way). The ONE helper, shared with the plain-`var` claim in
                // `registerIterableSourceDisposal`.
                initCallsAMethod(ctx_,
                                 peelForInSourceBang(ld->initializer.get())) ||
                dynamic_cast<const ast::NewExpr*>(
                    peelForInSourceBang(ld->initializer.get())) ||
                initIsMoveOfOwned(ld->initializer.get()) ||
                // fix #10808 (§4.6 / §5.1 / §29.2 / §28.10; stdlib §9.6,
                // v0.363): the `using var` twin of the plain-`var` claim in
                // `registerIterableSourceDisposal`. A `string` initializer at
                // the `IEnumerable<char>` head is coerced into a
                // vtable-backed enumerator frame by the shared coercion
                // authority (`boxForTarget` → `wrapStringAsIEnumerable`),
                // which runs BEFORE `lowerLocalDecl`'s `preIterWrap`
                // self-report — so `wrappedHere` does not see it and the
                // `using var` would register no disposal for the frame it
                // owns. §28.10: a `using var` is scope-bound, and its scope
                // end is where the frame's slot-1 Dispose belongs. The
                // predicate is the coercion's own (source, target) pair, so
                // the claim can never be made over a slot that holds a bare
                // string.
                isStringToCharEnumerableCoercion(lt, ld->initializer.get()) ||
                wrappedHere;
            // fix #9781 (§28.3 / §28.6, v0.360): the `using var` twin of the
            // narrowing in registerIterableSourceDisposal — an
            // `IOrderedEnumerable<T>` local claims only a frame its own decl
            // minted or a moved owner, never a call's result (which may alias
            // a borrowed parameter's snapshot).
            if (lt->headName() == "IOrderedEnumerable")
                ownsSource = wrappedHere ||
                             initIsMoveOfOwned(ld->initializer.get());
            // fix #2769 / §29.11 / §23.3 / §28.9: the `using var` twin of
            // registerIterableSourceDisposal's MemberAccessExpr+blockGetterOf
            // arm. A block-bodied property read of an iterator-format
            // interface mints a fresh wrapper frame inside the getter call
            // (the #2703 representation path) and the local bound here owns
            // that frame. Auto-property / field reads of an already-existing
            // IEnumerable mints nothing and stay un-owned; the narrower
            // MemberAccessExpr+blockGetterOf shape matches the fact
            // precisely. // per #2769, #2703
            //
            // ⚠ NOT YET NARROWED — #6405 fixed the `plain-var` twin of this
            // arm (registerIterableSourceDisposal, the same claim in the same
            // file) by reading the wrap creator's published mint verdict, and
            // deliberately did NOT reach here: the `using var` path also
            // carries the `usingVarSourceIsBorrow` OVERRIDE above, which lifts
            // a §28.10 borrow-pin on the same syntactic predicate, so
            // narrowing it is a two-site change with its own blast radius.
            // MEASURED on this file's parent with the #6405 fix applied, the
            // `using var e := h.Seq;` spelling over the DECLINE shape (a
            // block-bodied `property Seq: IEnumerable<int> get do return
            // _seq; end; end Seq;` over an `owned _seq: IEnumerable<int>`)
            // still exits 1 with `heap-use-after-free … READ of size 8` in
            // `bz$M.HolderI$DisposeCore` — the identical signature #6405
            // fixed on the plain-`var` side, and the same §29.2 obligation
            // ("the obligation stays with the original owner") this arm
            // over-claims. Left as a separate change. // per §29.2 / §28.2,
            // v0.338, #6405
            if (!ownsSource) {
                if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                        ld->initializer.get())) {
                    if (blockGetterOf(ctx_.exprSymbol(*ma)))
                        ownsSource = true;
                    // fix #2779 / §29.2 / §29.11 / §23.3 / §28.3 K3 / §28.9
                    // (v0.240): the `using var` BOUND-SPELLING twin of the
                    // registerIterableSourceDisposal widening above. An
                    // INTERFACE-dispatched iterator-format property read has
                    // no `blockGetterOf` (the interface's PropertySymbol has
                    // no accessor body — `bodyKind == Auto`), so the
                    // narrower #2769 arm declines; the wrap-creator still
                    // fires UNCONDITIONALLY for the iterator-format-typed
                    // read, so the local OWNS the wrapper frame and must
                    // register the scope-end iterEnumDispose. The same
                    // `isInterfaceDispatchedIteratorRead` predicate the
                    // lowerIEnumerableBuiltinFor / lowerAwaitFor siblings
                    // widen at the for-in site; the `using var` path
                    // reaches this arm after the
                    // `usingVarSourceIsBorrow` override above lifts the
                    // §28.10 borrow-pin. The #2174 borrow-pin for
                    // non-iterator-format interface properties is preserved
                    // (the predicate is iterator-format-specific).
                    // // per #2779, #2703, #2174
                    else if (isInterfaceDispatchedIteratorRead(ma))
                        ownsSource = true;
                }
            }
            // fix #2376 / §29.11: `using var e := src.GetEnumerator()` on a
            // NAMED (IdentifierExpr) vtable-backed-IEnumerable `src` used to
            // ALIAS `src` — GetEnumerator returned the receiver's identity
            // (the old #1102C behavior, LlvmBackend_Calls2.cpp) — so this
            // function used to carve it out as a bare alias (#1294) to avoid
            // double-freeing `src`. #2376 makes that call site dispatch vtable
            // slot 4 (clone) UNCONDITIONALLY instead, mirroring the #1268/#2356
            // async GetAsyncEnumerator fix: `e` is now a genuinely independent
            // frame in every case (named or temporary receiver alike), and
            // `src` is disposed separately — at its own using-var/scope-end
            // cascade for a named receiver, or inline at the call site itself
            // for a temporary (LlvmBackend_Calls2.cpp). So `e` must ALWAYS get
            // its own iterEnumDispose registration now; the #1294 GetEnumerator
            // alias carve is removed (keeping ownsSource at its default `true`
            // for this shape). The unrelated #2146 Drain() carve below is a
            // genuine identity return (Drain() is untouched by #2376) and still
            // applies.
            if (ownsSource) {
                if (auto* ce = dynamic_cast<const ast::CallExpr*>(
                        ld->initializer.get())) {
                    // §28.10 / stdlib §4.5 v0.195 (#2146): `using var d :=
                    // recv.Drain();` over a NAMED owning collection — the
                    // drain view IS the receiver ("no separate enumerable
                    // object"); the named receiver's owner is the sole
                    // disposer. Normally unreachable — the ownership pass
                    // flags the decl usingVarSourceIsBorrow and this function
                    // early-returns — but kept here so a body the ownership
                    // pass does not annotate can never register the slot-1
                    // iterator dispose against a bz_array (type confusion →
                    // SEGV). // per §28.10, stdlib §4.5, #2146
                    // fix #4750 / #4772 (stdlib §4.13, v0.307): not when the
                    // slot holds the minted drain-view frame (`wrappedHere`)
                    // — see the plain-`var` twin in
                    // registerIterableSourceDisposal.
                    if (!wrappedHere &&
                        common::isOwningCollectionDrainAliasCall(*ce, ctx_))
                        ownsSource = false;
                }
            }
            if (ownsSource) {
                Disposal d{it->second, nullptr};
                // fix #7960 (§28.2 / §28.8.1 / §29.2, v0.357): a `move X`
                // source carries whatever representation X held — see
                // `initIsMoveOfOwned`.
                if (!wrappedHere && initIsMoveOfOwned(ld->initializer.get()))
                    d.iterEnumOrClassDispose = true;
                else
                    d.iterEnumDispose = true;
                disposeStack_.back().push_back(d);
                return;
            }
            // A bare-alias using-var of an iterator source: do not register a
            // second disposal (the aliased owner disposes it once). Fall through.
            // fix #9781: an unclaimed `IOrderedEnumerable<T>` local (a call's
            // result, see the narrowing above) continues down the chain exactly
            // as it did before this head was admitted, so the #2992 guard at
            // its end still reports it rather than the leak going silent.
            if (lt->headName() != "IOrderedEnumerable")
                return;
        }
    }

    // fix #4093 / §29.1 / §30.7 / §28.3 (v0.295): the IAsyncEnumerator<T> /
    // IOwningAsyncEnumerator<T> ASYNC-ITERATOR-FRAME twin of the sync
    // iterator-format `isSyncIterEnum` arm above — moved OUT of the
    // `await using` branch where it previously lived, because it was gated on
    // `isAwaitUsing` and so missed the plain `using var e := Gen();` spelling
    // where `Gen` is an async iterator method returning one of those heads
    // DIRECTLY (the §30.7 enumerator-direct-return form, the owning sibling
    // of `IAsyncEnumerator<T>`-direct fixed under #759). Pre-#4093 the
    // enumerator OBJECT (a 64-byte state-machine frame allocated by the
    // construction entry, `bz$M.Gen$Produce` in the trace) was never
    // registered for scope-end disposal; the iterator-format Dispose vtable
    // slot 1 (the same slot-1-Dispose path the sync `isSyncIterEnum` arm
    // takes for IOwningEnumerable/IOwningEnumerator/IEnumerator/IEnumerable)
    // was never wired up, and the frame survived every iteration's scope end
    // — measured: 3200 B / 50 allocs for a 50-iteration `using var e :=
    // Gen();` loop, the enumerator-object remainder after #4092's
    // yielded-value portion is subtracted.
    //
    // The arm handles both spellings now because the iterator-format slot-1
    // Dispose is synchronous regardless of whether the binding was
    // `using var` or `await using var` (the iterator-format frame's vtable
    // layout `[0]=td,[1]=Dispose,[2]=MoveNextAsync,[3]=Current` puts the
    // sync Dispose at slot 1 — `await using` would await an IAsyncDisposable
    // `DisposeAsync`, but the iterator-format frame does not carry one; §30.7
    // verbatim says the sync fallback (§29.7) runs for an iterator-format
    // `await using`, the same fallback #3437 already wired for
    // IOwningAsyncEnumerable). // per §29.1, §30.7, §28.3, #4093, #759, #3437
    if (ld->initializer) {
        if (const sema::TypeRef* lt = ctx_.exprType(*ld->initializer)) {
            bool isAsyncIterEnum =
                lt->kind == sema::TypeRef::Kind::Named && !lt->declaration &&
                lt->astNode && lt->astNode->name &&
                !lt->astNode->name->parts.empty() &&
                (lt->headName() == "IAsyncEnumerator" ||
                 lt->headName() == "IOwningAsyncEnumerator");
            if (isAsyncIterEnum) {
                // fix #2356 / §29.3 §29.8 §29.11 (v0.234): a hand-written
                // `using var en := src.GetAsyncEnumerator();` (or its
                // `await using` twin) where `src` is a NAMED local/param/field
                // of an owned-param async-iterator type. For such an iterator,
                // vtable slot 4 (GetAsyncEnumerator, LlvmBackend_Async.cpp's
                // `hasOwnedParamCapture` branch) returns `self` unchanged:
                // §29.8's affine owned parameter cannot be duplicated across
                // two frames, so the enumerABLE and the enumerATOR are
                // literally the SAME heap object. `en` therefore ALIASES
                // `src` at runtime — statically indistinguishable from the
                // ordinary case, since a user `IAsyncEnumerable<T>`
                // implementation (or the no-owned-param clone path, #1268)
                // returns a genuinely INDEPENDENT object, and only a
                // runtime identity check can tell the two apart. Without
                // this guard, `en`'s own scope-end disposal (below) AND
                // `src`'s separately-registered named-local scope-end
                // disposal both fire on the SAME object — a double free /
                // use-after-free.
                //
                // `await for`'s own desugaring (lowerAwaitFor,
                // LlvmBackend_Stmts.cpp, `afor.enown`) has carried the
                // identical runtime select since #1268; this mirrors it for
                // the hand-written manual-protocol spelling. Gated on the
                // receiver being a NAMED symbol (Local/Parameter/Field/
                // auto-property, matching lowerAwaitFor's own
                // `sourceIsNamedLocal` test) — an UNBOUND temporary
                // receiver (`Gen().GetAsyncEnumerator()`) has no competing
                // disposal to alias against, and is already handled at the
                // call site (LlvmBackend_Calls2.cpp's GetAsyncEnumerator
                // lowering, the `!ctx_.exprSymbol` branch) by disposing the
                // temporary inline instead.
                llvm::AllocaInst* ownSlot = it->second;
                if (auto* ce = dynamic_cast<const ast::CallExpr*>(
                        ld->initializer.get())) {
                    if (auto* gma = dynamic_cast<const ast::MemberAccessExpr*>(
                            ce->callee.get())) {
                        if (gma->member == "GetAsyncEnumerator" &&
                                gma->target) {
                            // fix #2485 (§9.2/§22.8/§29.8, v0.235):
                            // isAutoPropertyStorageSymbol — the manual-protocol
                            // `.GetAsyncEnumerator()` twin of the sibling
                            // fixes above; an imported auto-property
                            // receiver was misclassified as unnamed, so
                            // the self-alias guard never armed and the
                            // enumerator's own scope-end disposal
                            // collided with the source's separate
                            // disposal (double free / use-after-free).
                            bool srcIsNamed = false;
                            if (sema::Symbol* sym =
                                    ctx_.exprSymbol(*gma->target)) {
                                if (dynamic_cast<sema::LocalSymbol*>(sym) ||
                                    dynamic_cast<sema::ParameterSymbol*>(
                                        sym) ||
                                    dynamic_cast<sema::FieldSymbol*>(sym)) {
                                    srcIsNamed = true;
                                } else if (auto* ps = dynamic_cast<
                                               sema::PropertySymbol*>(sym)) {
                                    srcIsNamed =
                                        sema::isAutoPropertyStorageSymbol(
                                            ps, ctx_);
                                }
                            }
                            if (srcIsNamed) {
                                llvm::Value* srcPtr =
                                    lowerExpr(*gma->target);
                                if (srcPtr) {
                                    llvm::Value* enPtr = builder_.CreateLoad(
                                        ptrTy(), it->second,
                                        "en.aliascheck");
                                    llvm::Value* enumIsSrc =
                                        builder_.CreateICmpEQ(
                                            enPtr, srcPtr, "en.selfen");
                                    auto* guarded = entryAlloca(ptrTy());
                                    builder_.CreateStore(
                                        builder_.CreateSelect(
                                            enumIsSrc,
                                            llvm::ConstantPointerNull::get(
                                                ptrTy()),
                                            enPtr, "en.disposeguard"),
                                        guarded);
                                    // Frame-back it (#792): this decl's own
                                    // scope may end after further `await`s,
                                    // and a plain stack alloca would not
                                    // survive a cross-suspend resume.
                                    if (smStateStruct_ && smSelf_)
                                        keepSlotInFrame(
                                            guarded);
                                    ownSlot = guarded;
                                }
                            }
                        }
                    }
                }
                Disposal d{ownSlot, nullptr};
                d.iterEnumDispose = true;
                disposeStack_.back().push_back(d);
                return;
            }
        }
    }

    // stdlib §6.10 (v0.175, #808): an `await using var` (or, defensively, a
    // `using var` that slipped past the ownership §6.10 reject) bound to a
    // TaskScope. Recognised BEFORE the generic isAwaitUsing branch below —
    // TaskScope has no user TypeSymbol/DisposeAsync MethodSymbol, so the
    // generic branch's sync fallback would vtable-dispose a bz_task_scope_t
    // (garbage). Disposal is emitted by the dedicated d.taskScope arm:
    // normal exit → bz_task_scope_dispose_async + await (cancel, drain,
    // swallow; IOE when Join was never awaited); unwind → the non-blocking
    // bz_task_scope_dispose_unwind zombie drain.
    {
        auto isTaskScopeName = [](const sema::TypeRef* rt) {
            if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
            if (rt->declaration)
                return !rt->declaration->decl &&
                       rt->declaration->name == "TaskScope";
            if (rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty())
                return rt->headName() == "TaskScope";
            return rt->importedName == "TaskScope";
        };
        bool isTS = false;
        if (ld->type) isTS = isTaskScopeName(ctx_.resolvedType(*ld->type));
        if (!isTS && ld->initializer) {
            isTS = isTaskScopeName(ctx_.exprType(*ld->initializer));
            if (!isTS) {
                if (auto* ne = dynamic_cast<const ast::NewExpr*>(
                        ld->initializer.get()))
                    isTS = newExprBuiltinHead(ne) == "TaskScope";
            }
        }
        if (isTS) {
            Disposal d{it->second, nullptr};
            d.taskScope = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }

    // §28.12 / §30: `await using var` — the resource implements IAsyncDisposable.
    // On the normal-exit path: call DisposeAsync() directly, await the returned
    // Task (a proper suspend point), then free the block (physical reclamation).
    // On the unwind path: synchronous Dispose fallback (the class should have a
    // destructor for the synchronous fallback per §28.12; awaiting across an
    // active unwind is a deferred increment).
    //
    // Resolve the DisposeAsync LLVM Function* from the concrete class (via
    // findMethodByName + methodFns_). If the static class is not known
    // (interface-typed local / call returning owned IAsyncDisposable) or the
    // method is not in methodFns_ yet, leave disposeAsyncFn null — emitDisposals
    // will use the sync fallback.
    if (ld->isAwaitUsing) {
        // fix #7322 (§28.9 / §28.12, v0.344): CAN THIS BINDING'S SLOT HOLD A
        // CLASS OBJECT AT ALL? The generic async-disposal arm below assumes it
        // can: `d.asyncDispose = true` makes `emitDisposals` call
        // `emitAsyncDisposeAwaitAndFree`, whose null-`disposeAsyncFn` fallback
        // is `emitDisposeAndReclaim` -> `emitDynamicDispose` -> *load word 0,
        // call vtable slot 2*. That fallback is only sound when word 0 IS a
        // class vtable. For a VALUE-typed or RUNTIME-MANAGED right-hand side
        // it is not, and the read is an out-of-bounds access:
        //
        //   await using var t := o.ToString();   word 0 of a bz.string is its
        //                                          DATA pointer, so slot 2 is
        //                                          read at data+16 — 14 bytes
        //                                          past the end of the 2-byte
        //                                          payload (ASan:
        //                                          heap-buffer-overflow, READ
        //                                          of size 8).
        //   await using var x := 5;               the slot holds an i64; the
        //                                          load reads past it (ASan:
        //                                          stack-buffer-overflow).
        //   await using var x := "hi";            slot 2 is a null pointer
        //                                          (ASan: SEGV at 0x0).
        //
        // §28.12 (spec:7488) settles the shape: "`await using var` takes
        // §28.10's admission unchanged — ... the value-type, runtime-managed
        // and move-only right-hand sides ... Over an owned right-hand side
        // with no `DisposeAsync` to await — a value-type, runtime-managed or
        // move-only right-hand side, or an object whose class does not
        // implement `IAsyncDisposable` — scope exit takes the synchronous
        // disposal (or the no-op) and likewise awaits nothing." A value type
        // and a runtime-managed value have NO CLASS, so their scope exit is
        // the no-op; §28.12 (spec:7490) then reads "The `DisposeAsync` awaited
        // is the run-time object's. `await using` selects the logical-disposal
        // path by the class of the object the binding holds ... never by the
        // binding's static type" — with no class there is no path to select.
        //
        // So the spelling must take §28.10's ARMS unchanged, which is what
        // falling through to the plain chain below does (the #3449 precedent
        // for the vtable-less builtin heads: "the SPELLING was deciding the
        // disposal while the REPRESENTATION did not").
        //
        // WHY AN INTERFACE- OR `Object`-TYPED RIGHT-HAND SIDE IS NEVER
        // MISCLASSIFIED AS VALUE-LIKE. Such a slot MAY hold a class instance
        // (the static type only says what the holder promises), so it must
        // keep the async path — and it does: the predicate below answers
        // "may hold a class" for every class, interface, `Object`, type-
        // parameter and declaration-less head, and "may NOT" only for the
        // kinds §28.9 exhausts as carrying no obligation (the value types and
        // the runtime-managed values). The predicate reads the slot's OWN
        // REPRESENTATION (the effective type: the declared type when there is
        // one, else the initializer's), which is what the disposal would read
        // — not the runtime class of some object, which the compiler cannot
        // know and §28.12 forbids it from using anyway.
        //
        // fix #7337 / #7327 (§28.12, §28.9, §28.10, v0.344): THE DECLARED
        // TYPE ALONE IS NOT THE SLOT'S REPRESENTATION. #7322's predicate read
        // the DECLARED type when the binding had one, so a binding whose
        // declared type is `Object` (or any interface) answered "may hold a
        // class" for EVERY right-hand side — including a right-hand side that
        // is a RUNTIME-MANAGED value, whose word 0 is a DATA pointer and not
        // a vtable:
        //
        //   await using var x: Object := o.ToString();  -> the string's
        //       payload pointer is read as a vtable, so slot 2 is read at
        //       payload+16 — 14 bytes past the end of the 2-byte payload
        //       (ASan: heap-buffer-overflow, READ of size 8).
        //   await using var x: Object := "hi";           -> the literal's
        //       slot 2 is a null pointer (ASan: SEGV at 0x0).
        //
        // and a FUNCTION-TYPED right-hand side was never named by the
        // predicate's switch at all (`sema::TypeRef::Kind::Function`), so it
        // fell through to the conservative "may hold a class" answer and the
        // closure's word 0 was read as a vtable (ASan: SEGV):
        //
        //   await using var f := lambda() => 1;          -> SEGV.
        //
        // §28.12 decides the shape: "`await using` selects the
        // logical-disposal path by the class of the object the binding HOLDS
        // ... never by the binding's static type", and it names the
        // `Object`-typed and interface-typed bindings as the ones that
        // dispatch on the RUNTIME class ("through `Object`, and through any
        // interface"). So the static type is not the answer — the object the
        // binding holds is. What the COMPILER can know about that object is
        // the RIGHT-HAND SIDE's own type, so the predicate now reads it too
        // and takes the NARROWER answer for the RUNTIME-MANAGED values
        // (§28.9 — a `string`, a function value): they have NO class, so
        // §28.12's "scope exit takes the synchronous disposal (or the
        // no-op) and likewise awaits nothing" is the whole of it.
        //
        // THE MIRROR, MEASURED: a CLASS right-hand side keeps the async path.
        // `await using var u: Object := new Solo();` still awaits Solo's
        // DisposeAsync (the initializer's type is the class Solo), so the
        // narrowing does not cost a class its asynchronous disposal — §28.12's
        // "through `Object`" case is exactly this one.
        //
        // The narrowed shapes take the PLAIN chain's arms — the same arms the
        // plain `using var` spelling reaches, which is what §28.12 means by
        // "takes §28.10's admission unchanged" (§28.10 — "the disposal at
        // scope end is a no-op ... and the only effect is the reassignability
        // restriction") — so the two twins agree again.
        // per §28.12, §28.9, §28.10, fix #7337, fix #7327
        // fix #3483 / #7328 / #5653 / #3516 / #3515 / #7338 / #3482
        // (§28.12, v0.345): THE ANCHOR's CODEGEN call site.
        //
        // The slot's REPRESENTATION is the right-hand side's OWN type (§28.12:
        // "`await using` selects the logical-disposal path by the class of the
        // object the binding HOLDS ... never by the binding's static type"),
        // resolved MONOMORPHIZATION-AWARE through the live instantiation's
        // substitution (`common::representationOf`), so a `new T()` at
        // `T = Stopwatch` can be named at all (#3482).
        //
        // The classification is `common::classifyDisposal` — the ONE authority
        // the sema side reads too (`MethodOwnership::rhsIsDisposableClassType`
        // reads its `carriesObligation`). It REPLACES the local
        // `typeMayHoldClass` / `awaitUsingSlotMayHoldClass` lambdas, which
        // answered ONE BIT from the DECLARED type and had no runtime-managed
        // arm that could name the `Type` token (#7338).
        //
        // TWO QUESTIONS, TWO ANSWERS, and the order matters:
        //   * the SLOT's storage — may it hold a class instance at all? That
        //     is the DECLARED type's question. A value-typed right-hand side
        //     stored into an `Object` slot is BOXED (§8.6) into a runtime box
        //     whose word 0 IS a vtable, so the class path stays sound for it.
        //   * the VALUE's kind — is it runtime-managed (§28.9: a `string`, the
        //     `Type` token, a function value)? Those have NO class: word 0 of
        //     one is a data pointer, not a vtable, so the class disposal over
        //     it is the out-of-bounds read this arm removes (#7327, #7338).
        const sema::TypeRef* repTy = awaitUsingRepresentation(ld);
        // The SLOT's storage: the declared type when there is one, else the
        // representation's (as #7322 read it).
        const sema::TypeRef* declTy =
            ld->type ? ctx_.resolvedType(*ld->type) : nullptr;
        if (!declTy) declTy = repTy;
        const common::DisposalVerdict slotVerdict =
            common::classifyDisposal(declTy, ctx_);
        // A runtime-managed right-hand side has no class, whatever the
        // declaration says.
        const bool slotMayHoldClass =
            slotVerdict.mayHoldClass && !common::isRuntimeManagedValue(repTy);
        // fix #2739 (§30.5/§30.6, v0.240): an `await using var` bound to a
        // borrowing BUILTIN collection literal (`await using var xs: Array<int> :=
        // [k, k, k]`) MUST NOT route through the generic asyncDispose path below
        // — there is no user DisposeAsync to resolve (classOfLocal returns null
        // for the declaration-less builtin heads), so the slot's `disposeAsyncFn`
        // stays null and emitDisposals falls back to emitDisposeAndReclaim →
        // emitDynamicDispose → reads word 0 of the bz_array_t* / bz_dict_t* /
        // bz_llist_t* as a class vtable pointer, then calls vtable slot 2 — a
        // null function pointer in practice (`pc 0x0`, ASan: SEGV on unknown
        // address). The plain `using var` path is clean because it routes
        // through the linkedList/listInterface/collection/dict disposal branches
        // below (bz_array_free / bz_llist_free / bz_dict_free); an `await using
        // var` over a builtin collection has no user-async-disposable shape
        // (no DisposeAsync to await) so the `await` is a no-op — apply the same
        // synchronous collection disposal. Detected by the same name checks
        // collectionTypeOfLocal / dictTypeOfLocal / linkedListTypeOfLocal /
        // listInterfaceTypeOfLocal use, plus the iterator-format and TaskScope
        // carve-outs above stay where they are (their disposals are async-
        // format specific). Falls through if the local type does not match a
        // builtin collection / dict / linked-list / list-interface / iterator-
        // enumerator / TaskScope shape — i.e. the genuine user-class case the
        // generic asyncDispose arm below is built for.
        // // per #2739, #2695
        if (ld->initializer) {
            // §6.10 / #808: TaskScope — handled in the dedicated branch above
            // (search "TaskScope"). Falls into the generic path below and would
            // vtable-dispose a bz_task_scope_t (garbage). The d.taskScope arm
            // already covers plain and await using both, so the early return
            // there is what reaches this point.
            // §29.11 / #759 / #1268: IAsyncEnumerator / IOwningAsyncEnumerator —
            // also handled in the branch immediately below this comment. Both
            // short-circuit before reaching the generic path.
            //
            // Borrowing collection shapes (mirrors the four sync branches later
            // in this function: linkedListTypeOfLocal / listInterfaceTypeOfLocal
            // / collectionTypeOfLocal / dictTypeOfLocal).
            bool isAwaitCollection = false;
            // Dictionary / OwningDictionary / SortedDictionary — bz_dict_t*.
            // Mirrors the sync sibling branch's full disposal build: Set<string>
            // releases string KEYS, owning/borrowing Dictionary<K,V> releases
            // string or class VALUES, and the #2660 literal-tree node path
            // covers aggregate roots like ["primes": [...]].
            if (const sema::TypeRef* dt = dictTypeOfLocal(ld)) {
                Disposal d{it->second, nullptr};
                d.dict = true;
                // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
                // (astNode-less, head in `importedName`) must match the same arm.
                bool dictIsOwning =
                    dt->headName() == "OwningDictionary";
                // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
                // (astNode-less, head in `importedName`) must match the same arm.
                bool isSetNameD =
                    dt->headName() == "Set";
                if (isSetNameD && isStringElementSlotPaired(dt, dt->genericArgs[0])) {
                    d.dictStringKeys = true;
                } else {
                    // #602 / §28.11 v0.135: owning dict value disposer from policy.
                    {
                        const sema::TypeRef* dictVal =
                            (dt->genericArgs.size() > 1) ? dt->genericArgs[1]
                                                        : nullptr;
                        d.dictValueDisposer =
                            elementPolicyFor(dictVal, dictIsOwning).disposerThunk;
                    }
                    if (!d.dictValueDisposer)
                        d.dictValueDisposer = dictValueBoxFreer(dt);
                    // #429 / §28.9: a borrowing Dictionary<K, string> co-owns a
                    // +1 per stored value — release each at scope-end free.
                    if (!d.dictValueDisposer && !dictIsOwning) {
                        const sema::TypeRef* dictVal =
                            (dt->genericArgs.size() > 1) ? dt->genericArgs[1]
                                                        : nullptr;
                        if (dictVal) {
                            ElementPolicy dvp = elementPolicyFor(dictVal, false);
                            if (dvp.cat == ElementPolicy::Category::RuntimeManaged &&
                                dictVal->kind == sema::TypeRef::Kind::Primitive &&
                                dictVal->primitive == sema::PrimitiveType::String)
                                d.dictValueDisposer = stringElementReleaseThunk();
                        }
                    }
                    // #9543 lane A (§28.9 / §28.11, v0.361): the paired
                    // function VALUE slot, as in the synchronous `using` arm below.
                    if (!d.dictValueDisposer && !dictIsOwning &&
                        isDictFnValueSlotPaired(dt))
                        d.dictValueDisposer =
                            fnSlotReleaseThunk(FnSlotSink::DictionaryValue);
                }
                // fix #2660 / §15.4: a literal-tree root — ["primes": [...]] etc.
                // fix #5106 follow-up (§15.4/§28.9/§28.11, v0.313): the
                // `!d.dictValueDisposer` gate is dropped — see the sibling
                // edit's comment (LlvmBackend_Setup.cpp, plain-`var`
                // dict-literal site above) for why the proven-aggregate
                // recursive disposer must win over #5106's flat
                // `dictValueBoxFreer` shortcut.
                if (!d.dictStringKeys)
                    if (llvm::Function* nodeFree =
                            literalTreeNodeDisposerFor(ld, dt))
                        d.dictValueDisposer = nodeFree;
                // fix #5106: the proven-safe flat value free — see
                // `dictFlatValueFreeSafe_`'s comment.
                if (!d.dictValueDisposer)
                    d.dictValueDisposer = literalRootFlatValueFreer(ld, dt);
                disposeStack_.back().push_back(d);
                isAwaitCollection = true;
            }
            // LinkedList / OwningLinkedList — bz_llist_t*. Same predicate as
            // the sync sibling.
            else if (const sema::TypeRef* llTy = linkedListTypeOfLocal(ld)) {
                Disposal d{it->second, nullptr};
                d.linkedList = true;
                // fix-forward #9100 / §3.6 rule 2 / §28.11 (v0.359): the
                // SUBSTITUTED element type, as the list's inserts read it
                // (`slotStringTestElementType`; a no-op outside a
                // monomorphized generic body).
                const sema::TypeRef* llEl = slotStringTestElementType(llTy,
                    (!llTy->genericArgs.empty()) ? llTy->genericArgs[0] : nullptr);
                // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
                // (astNode-less, head in `importedName`) must match the same arm.
                bool llIsOwning =
                    common::isOwningPrefixedName(llTy->headName());
                d.collectionElemDisposer =
                    elementPolicyFor(llEl, llIsOwning).disposerThunk;
                // #2686: borrowing LinkedList<string> releases the +1 each
                // element took on insert (mirrors the sync sibling arm).
                // fix #9107 / §3.6 / §28.9 / §28.11 (v0.359): the
                // `!nullable` gate is GONE — a `string?` element is the same
                // §28.11 *runtime-managed reference* row as a `string` one, so
                // the list co-owns it exactly like `LinkedList<string>` does.
                if (!d.collectionElemDisposer && !llIsOwning && llEl &&
                    llEl->kind == sema::TypeRef::Kind::Primitive &&
                    llEl->primitive == sema::PrimitiveType::String &&
                    elementPolicyFor(llEl, /*owning=*/false).cat ==
                        ElementPolicy::Category::RuntimeManaged)
                    d.collectionElemDisposer = stringElementReleaseThunk();
                disposeStack_.back().push_back(d);
                isAwaitCollection = true;
            }
            // IReadOnlyList / IList / IOwningList — interface-typed backing;
            // free via the array-shaped disposal with the disposer determined
            // by element policy (#2630). Mirrors listInterfaceTypeOfLocal.
            else if (const sema::TypeRef* liTy = listInterfaceTypeOfLocal(ld)) {
                bool ifaceIsOwning = builtinTypeName(liTy) == "IOwningList";
                const sema::TypeRef* liEl =
                    (!liTy->genericArgs.empty()) ? liTy->genericArgs[0] : nullptr;
                ElementPolicy cp = elementPolicyFor(liEl, ifaceIsOwning);
                Disposal d{it->second, nullptr};
                d.collection = true;
                d.collectionElemDisposer = cp.disposerThunk;
                if (!d.collectionElemDisposer && !ifaceIsOwning && liEl &&
                    !liEl->nullable &&
                    liEl->kind == sema::TypeRef::Kind::Primitive &&
                    liEl->primitive == sema::PrimitiveType::String &&
                    cp.cat == ElementPolicy::Category::RuntimeManaged)
                    d.collectionElemDisposer = stringElementReleaseThunk();
                // fix #9616 / §28.11 / §28.9 (v0.360): the FUNCTION-typed twin,
                // keyed on the RUNTIME slot (the same predicate the take and the
                // temporary reclaim read), see the sync sibling below.
                if (!d.collectionElemDisposer && !ifaceIsOwning &&
                    isFunctionElementSlotPaired(liTy, liEl))
                    d.collectionElemDisposer = functionElementReleaseThunk();
                d.collArrayDynamicFree = !d.collectionElemDisposer && !ifaceIsOwning;
                disposeStack_.back().push_back(d);
                isAwaitCollection = true;
            }
            // Array / OwningArray / Set / OwningSet / SortedSet / OwningBuffer /
            // Stack / OwningStack / Queue / OwningQueue / FrozenArray —
            // bz_array_t*-backed (Set/SortedSet route through bz_dict_free via
            // the setDictBacked path the sync sibling mirrors). Mirrors
            // collectionTypeOfLocal's predicate and disposal-build.
            else if (const sema::TypeRef* collTy = collectionTypeOfLocal(ld)) {
                if (isCollectionTypeName(collTy)) {
                    // #602: derive element category from elementPolicyFor.
                    // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
                    // (astNode-less, head in `importedName`) must match the same arm.
                    bool collIsOwning =
                        common::isOwningPrefixedName(collTy->headName());
                    // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
                    // (astNode-less, head in `importedName`) must match the same arm.
                    bool isSetName =
                        (collTy->headName() == "Set" ||
                         collTy->headName() == "OwningSet" ||
                         collTy->headName() == "SortedSet");
                    bool setDictBacked = isSetName &&
                        genericBackingType(collTy, 0, /*isSet=*/true, nullptr) != nullptr;
                    if (setDictBacked) {
                        Disposal d{it->second, nullptr};
                        d.dict = true;
                        if (isStringElementSlotPaired(collTy, collTy->genericArgs[0]))
                            d.dictStringKeys = true;
                        // fix #4091 / §28.11 / §28.9: OwningSet<T> with T a
                        // BORROWING built-in collection — set dictKeyDisposer
                        // (mirror of the sync sibling above; see the sync arm's
                        // own comment for the full rationale). The Set-family
                        // async path is otherwise identical to the sync one
                        // (same disposeStack_, same d.dict emission), so the
                        // same key-side cascade applies.
                        if (collIsOwning && collTy && collTy->genericArgs.size() == 1) {
                            const sema::TypeRef* collEl = collTy->genericArgs[0];
                            ElementPolicy kp = elementPolicyFor(collEl, /*owningFamily=*/true);
                            if (kp.disposerThunk &&
                                kp.cat == ElementPolicy::Category::ClassOwned) {
                                d.dictKeyDisposer = kp.disposerThunk;
                            }
                        }
                        disposeStack_.back().push_back(d);
                    } else {
                        Disposal d{it->second, nullptr};
                        d.collection = true;
                        const sema::TypeRef* collEl =
                            (!collTy->genericArgs.empty()) ? collTy->genericArgs[0] : nullptr;
                        ElementPolicy cp = elementPolicyFor(collEl, collIsOwning);
                        d.collectionElemDisposer = cp.disposerThunk;
                        // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): a
                        // `string?` element is the same §28.11 *runtime-managed
                        // reference* row as a `string` one (§3.6's *Nullable
                        // forms* rule reads the element category of `V?` as `V`,
                        // nullability stripped), so the collection co-owns a +1
                        // per element and releases it here (`null` is the
                        // null-safe release no-op). The `!nullable` gate was
                        // issue #9064 / #8485.
                        if (!d.collectionElemDisposer && !collIsOwning &&
                            cp.cat == ElementPolicy::Category::RuntimeManaged &&
                            // fix #9100 / §3.6 rule 2 / §14.1 / §28.11
                            // (v0.359): the ASYNC twin of the scope-end free
                            // (LlvmBackend_Setup.cpp ~24983) — it must read the
                            // SAME element type the insert read: the SUBSTITUTED
                            // one for the ARRAY family (whose slot lifecycle is
                            // paired — its free / Remove / Clear), the
                            // declaration-site one for the kinds whose removal
                            // path does not release (the STACK / QUEUE, issue
                            // #8453).
                            isStringElementSlotPaired(collTy, collEl))
                            d.collectionElemDisposer = stringElementReleaseThunk();
                        disposeStack_.back().push_back(d);
                    }
                    isAwaitCollection = true;
                }
            }
            if (isAwaitCollection) return;
        }
        // fix #3437 (§28.12 / §29.1 / §28.9, v0.283): REPRESENTATION GUARD on
        // the generic fallback below. That fallback's premise is that the slot
        // holds an object carrying the standard CLASS vtable ([0]=td$,
        // [1]=itmap$, [2]=Dispose, [3]=ToString) — `emitDisposals` calls
        // `emitAsyncDisposeAwaitAndFree`, which on a null `disposeAsyncFn`
        // (every interface-typed local, since `classOfLocal` cannot answer
        // through a declaration-less head) degrades to `emitDisposeAndReclaim`
        // → `emitDynamicDispose` → *load word 0, call slot 2*. For a §29.2
        // wrapper frame word 0 IS a vtable, but the ITERATOR-format one, whose
        // slot 2 is MoveNext — so the "disposal" RESUMES the frame and then
        // frees it with its own Dispose (and every pending `using var` inside
        // it) never run. That is #2975's wild-jump shape one step short of a
        // garbage function pointer, and #759 records the same read for the
        // async enumerator names.
        //
        // A null `classOfLocal` is NOT the discriminator and must not be used as
        // one: `await using var d: IAsyncDisposable := Make();` also has none,
        // and there the slot genuinely holds a class object for which
        // `emitDisposeAndReclaim` is exactly right (the comment on the fallback
        // says so). The fact the compiler actually has is POSITIVE and belongs
        // to the wrap creator: `iterFormatWrappedDecls_` is `lowerLocalDecl`'s
        // own report (#2975's `v != preIterWrap`) that the §29.2 coercion minted
        // an iterator-format frame for THIS declaration, which is precisely
        // "word 0 is not a class vtable". No new classification predicate — the
        // same authority #3384 and #3418 already read.
        //
        // Unreachable as of the hunk above, and provably so: the coercion only
        // records a decl whose DECLARED type head is `IEnumerable` or
        // `IOwningEnumerable` (declaration-less Named — see the gate in
        // `lowerLocalDecl`, and `lowerStmt` passes `ld->type` as that
        // `declType`), and the `isSyncIterEnum` arm reads `ld->type` FIRST, so
        // membership in the report implies that arm matched and returned. The
        // guard exists so the next edit that re-opens the hole says so instead
        // of miscompiling; this area has produced #2975, #3384, #3418 and this
        // issue, tracked structurally as #3419.
        //
        // A LOUD `internal:` note, not a hard error, and no registration: the
        // frame then leaks, which is the recoverable direction — the same trade
        // #2992's end-of-chain guard and #3157's vtable-less arm record ("a
        // bounded leak is recoverable; aborting the compile is not").
        // // per §28.12, §29.1, §28.9, #3437, #2975, #2992, #3157
        if (iterFormatWrappedDecls_.count(ld)) {
            ctx_.diagnostics().report(
                Severity::Warning, ld->span.begin,
                "internal: `await using var` whose slot holds a §29.2 "
                "iterator-format wrapper frame reached the generic async "
                "disposal fallback, which would read the frame's word 0 as a "
                "class vtable; the frame is left un-reclaimed (a bounded leak) "
                "— this is a compiler bug — #3437");
            return;
        }
        // fix #3449 (§28.12 / §28.9 / §28.3, v0.283): FALL THROUGH at a
        // vtable-less BUILT-IN head instead of returning into the generic
        // fallback below.
        //
        // Structurally this is the same defect #3437 closed one family over,
        // and the third time the same point fix has been paid (#2739, #3437,
        // this): the SPELLING was deciding the disposal while the
        // REPRESENTATION did not. This branch always RETURNED, through its
        // collection arms, its `IAsyncEnumerator` arm, or the fallback below —
        // so for `await using var` every residual built-in arm after it
        // (`Subscription`, the serializers, `Stopwatch`, `FileStream`,
        // `CancellationTokenSource`, `Mutex`, `Lock`, `Semaphore`, `Channel`,
        // `Shared`/`Weak`, `Buffer`, `TaskCompletionSource`, the event sources,
        // `Task`, `StringBuilder`, the #2921/#2973 vtable-less arm, …) was
        // unreachable, AND SO WAS #2992's END-OF-CHAIN GUARD. That is what made
        // this class silent rather than loud: the guard exists precisely to
        // shout when a built-in head reaches the end of the chain unclaimed,
        // and for this spelling it could not fire, so the next forgotten head
        // would have been silent too.
        //
        // What the return cost, MEASURED on 0c5ecd1 (`--probe --asan`, each
        // against its plain-`using var` twin, which differs by the keyword
        // alone and returns 247 cleanly):
        //   * `await using var s := new Stopwatch();`
        //     ASan "SEGV on unknown address 0x0000000d4c8c ... in
        //     bz$async$Run$Resume" — word 0 of a `bz_stopwatch_t` read as a
        //     class vtable and slot 2 called.
        //   * `await using var cts := new CancellationTokenSource();`
        //     ASan "SEGV on unknown address 0x0" at `pc 0x0` — the same read,
        //     landing on a null function pointer.
        // Both are #2975's wild-jump shape.
        //
        // The gate is `common::isVtableLessBuiltinClassName`, the DERIVED
        // predicate (`isReservedBuiltinTypeName` minus the interface heads)
        // #3157 already used to split `emitOwnedParamCaptureDispose` for the
        // identical reason. It answers exactly the fallback's own premise:
        // `emitDisposals` → `emitAsyncDisposeAwaitAndFree` on a null
        // `disposeAsyncFn` degrades to `emitDisposeAndReclaim` →
        // `emitDynamicDispose`, i.e. *load word 0, call slot 2*, and a
        // vtable-less built-in is by definition a plain C struct whose word 0
        // is not a vtable. `classOfLocal` is deliberately NOT the discriminator
        // — `await using var d: IAsyncDisposable := Make();` has none either
        // and its slot really does hold a class object, which is why the
        // built-in INTERFACE heads are subtracted from the predicate and keep
        // the fallback. The subtraction fails SAFE in this direction too: a new
        // built-in CLASS joins the set automatically and gets the
        // representation chain, never the word-0 read.
        //
        // No spec amendment is implied and none is possible from codegen:
        // §28.12 (v0.283) states `await using` "is the async counterpart of
        // `using var`" and gives it exactly ONE restriction — "`await using` is
        // valid only inside an async method or async lambda". A built-in head
        // has no user `DisposeAsync` to await, so the `await` is a no-op and the
        // synchronous representation-specific release is the whole obligation:
        // #2739's recorded ruling ("an `await using var` over a builtin
        // collection has no user-async-disposable shape … apply the same
        // synchronous collection disposal"), which #3437 then applied to the
        // iterator-format family and this applies to the residual built-ins.
        // Falling through hands them the SAME arms the plain spelling reaches,
        // which is what makes the two twins agree — for every head the
        // resolution below can NAME. Where it cannot (a monomorphized generic
        // head), neither spelling is claimed and the twins still disagree; see
        // the ⚠ on the fall-through test itself.
        // // per §28.12, §28.9, §28.3, #3449, #2739, #3437, #2992, #3157, #2975
        {
            std::string_view builtinHead = usingVarBuiltinHeadName(ld);
            if (!builtinHead.empty() &&
                common::isVtableLessBuiltinClassName(builtinHead)) {
                // Fall through to the representation chain below — and, if no
                // arm there claims it, to #2992's end-of-chain guard, which
                // this spelling can now reach for every declaration whose head
                // `usingVarBuiltinHeadName` CAN NAME: that resolution is the
                // one the guard itself uses, so the set that falls through here
                // and the set the guard judges are the same set.
                //
                // ⚠ NOT every declaration — the scope is head-RESOLVABLE ones.
                // A monomorphized generic head has no name either call can
                // produce: `await using var s := new T();` at `T = Stopwatch`
                // is invisible to both the resolution and the guard, so it
                // still reaches the word-0 read. MEASURED on 0c5ecd1 and on
                // this fix, identically — SEGV @0x10 for `await using`, and
                // 6400 B / 200 allocs leaked for the plain `using var` twin,
                // which the sync chain does not claim either. Unchanged by this
                // fix in both directions (not a regression, not widened), and
                // the twins therefore still DISAGREE at that head: a leak on
                // one side, a wild jump on the other. Filed separately by the
                // #3449 review as its own shape; do not read the sentence above
                // as covering it.
            } else if (slotMayHoldClass) {
                // THE ANCHOR's class arm: the awaited `DisposeAsync` and
                // §28.12 step 2's reclamation, both keyed on the slot's
                // REPRESENTATION's class — the runtime class for a `new C()`
                // right-hand side, and NEVER the binding's static type.
                // §28.12: "`await using` selects the logical-disposal path by
                // the class of the object the binding HOLDS ... never by the
                // binding's static type", and: "through a base-class static
                // type that does not implement `IAsyncDisposable` (`await
                // using var b: Base := new Der();` with `class Der: Base,
                // IAsyncDisposable` awaits `Der.DisposeAsync`, skips `Der`'s
                // destructor and runs `Base`'s)".
                //
                // The pre-fix code resolved the DECLARED class
                // (`classOfLocal`), and that is what made these shapes wrong:
                // an INTERFACE head names no class at all (#3483, #7328 — the
                // awaited `DisposeAsync` was never resolved and the destructor
                // ran instead), a BASE head names the BASE (#5653 — `Base`
                // has no `DisposeAsync`, so the async cleanup was skipped), an
                // ABSTRACT head names a declaration with no body to await
                // (#3516), and the §28.12 step 2 reclamation was keyed on the
                // base, stranding the derived level's `owned` fields (#3515).
                registerAwaitUsingClassDisposal(ld, repTy, it->second);
                return;
            } else {
                // fix #7322 (§28.9 / §28.12, v0.344): the right-hand side is
                // VALUE-typed or RUNTIME-MANAGED — it has no class, so the
                // scope exit is the NO-OP (§28.12: "scope exit takes the
                // synchronous disposal (or the no-op) and likewise awaits
                // nothing"). Registering the async/class disposal here is
                // what produced the out-of-bounds read (see
                // `awaitUsingSlotMayHoldClass` above), so register NOTHING and
                // FALL THROUGH to the plain chain below — the same arms the
                // plain `using var` spelling reaches, which is what §28.12
                // means by "takes §28.10's admission unchanged" (§28.10:
                // "the disposal at scope end is a no-op ... and the only effect
                // is the reassignability restriction").
                //
                // The runtime-managed value's OWN reference is not affected by
                // this: it is discharged by the string/closure machinery, which
                // arms the scope-end release for the `using var` spelling and
                // (with #7322) for this one too — §28.10's "the only effect
                // is the reassignability restriction" means the two spellings
                // have the SAME runtime lifetime.
                //
                // fix #7337 / #7327 (v0.344): this arm is now also reached by
                // a DECLARED-type binding whose right-hand side is
                // runtime-managed or function-typed (`await using var x:
                // Object := o.ToString();`, `await using var f := lambda() =>
                // 1;`) — the declared type alone did not decide the
                // representation, and the class disposal read the value's
                // word 0 as a vtable. See `awaitUsingSlotMayHoldClass` above.
            }
        }
    }

    // per §2.11: a `using var` of type `Subscription` auto-disposes at scope
    // end by removing its registration (bz_subscription_dispose), not via a
    // class vtable. A Subscription has no user TypeSymbol, so it never appears
    // in `disposerFns_`; recognize it by its declared type, else (for an
    // inferred local bound to a literal `.Subscribe(...)`, whose result sema
    // does not type) structurally by its initializer.
    bool isSub = false;
    if (ld->type)
        isSub = isSubscriptionType(ctx_.resolvedType(*ld->type));
    if (!isSub && ld->initializer)
        isSub = isSubscriptionExpr(*ld->initializer);
    if (isSub) {
        // fix #3945 (§9.7/§28.9/§14.1, v0.294): the Disposal struct gained a
        // `clsRef` field between `cls` and `subscription` — this positional
        // aggregate-init needs an explicit `nullptr` for it so `true` still
        // lands on `subscription`, not on the newly-inserted field.
        disposeStack_.back().push_back(
            {it->second, nullptr, /*clsRef=*/nullptr, /*subscription=*/true});
        return;
    }
    // §2.15 / issue #550: a `using var` bound to BinarySerializer or
    // BinaryDeserializer — opaque runtime handles with no user TypeSymbol and
    // no vtable.  At scope end they are freed via bz_binser_free /
    // bz_binder_free.  Recognised by declared type name or NewExpr type name.
    {
        auto isBinName = [](const sema::TypeRef* rt, std::string_view nm) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == nm;
        };
        bool isBinSer = false, isBinDer = false;
        if (ld->type) {
            auto* rt = ctx_.resolvedType(*ld->type);
            isBinSer = isBinName(rt, "BinarySerializer");
            isBinDer = isBinName(rt, "BinaryDeserializer");
        }
        if (!isBinSer && !isBinDer && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
                isBinSer = newExprBuiltinHead(ne) == "BinarySerializer";
                isBinDer = newExprBuiltinHead(ne) == "BinaryDeserializer";
            }
        }
        if (isBinSer) {
            Disposal d{it->second, nullptr};
            d.binarySerializer = true;
            disposeStack_.back().push_back(d);
            return;
        }
        if (isBinDer) {
            Disposal d{it->second, nullptr};
            d.binaryDeserializer = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §2.15 / issue #550: a `using var` bound to JsonSerializer or
    // JsonDeserializer — opaque runtime handles freed via bz_binser_free /
    // bz_binder_free (same free functions as Binary variants).
    {
        auto isJsonName = [](const sema::TypeRef* rt, std::string_view nm) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == nm;
        };
        bool isJsonSer = false, isJsonDer = false;
        if (ld->type) {
            auto* rt = ctx_.resolvedType(*ld->type);
            isJsonSer = isJsonName(rt, "JsonSerializer");
            isJsonDer = isJsonName(rt, "JsonDeserializer");
        }
        if (!isJsonSer && !isJsonDer && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
                isJsonSer = newExprBuiltinHead(ne) == "JsonSerializer";
                isJsonDer = newExprBuiltinHead(ne) == "JsonDeserializer";
            }
        }
        if (isJsonSer) {
            Disposal d{it->second, nullptr};
            d.jsonSerializer = true;
            disposeStack_.back().push_back(d);
            return;
        }
        if (isJsonDer) {
            Disposal d{it->second, nullptr};
            d.jsonDeserializer = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §8.1 / issue #646: a `using var` bound to a Stopwatch — a builtin
    // heap-allocated class (bz_stopwatch_t*) with no user TypeSymbol, freed
    // via bz_stopwatch_free. Recognised by two patterns:
    //   1. NewExpr type name is "Stopwatch" (`new Stopwatch()`).
    //   2. Initializer exprType is the builtin "Stopwatch" class
    //      (Stopwatch.StartNew() whose return-type sema sets to a Named TypeRef
    //      with builtinClassSym("Stopwatch")).
    {
        bool isSW = false;
        if (!isSW && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isSW = newExprBuiltinHead(ne) == "Stopwatch";
        }
        if (!isSW && ld->initializer) {
            if (auto* rt = ctx_.exprType(*ld->initializer))
                isSW = builtinTypeName(rt) == "Stopwatch";
        }
        if (isSW) {
            Disposal d{it->second, nullptr};
            d.stopwatch = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // fix #2921 (spec §28.9 / §28.3, stdlib §2.7 / stdlib §1, v0.240): a
    // `using var` bound to a `Random`. stdlib §2.7 documents its Dispose as a
    // no-op — "its only state is its internal seed; there is nothing to
    // release" — but the INSTANCE is still reclaimed: §28.9's trivial-dispose
    // subsection says "the compiler frees the undischarged value at its owner's
    // release point", and `bz_random_alloc` mallocs one. No arm registered it, so the scope-exit
    // path emitted nothing at all: MEASURED on f069645, a 200-iteration loop
    // over `using var r := new Random()` leaked 3200 bytes in 200 allocations
    // under LSan, while `Array<int>` and `StringBuilder` in the identical loop
    // were clean. Detection mirrors the Stopwatch arm directly above; the
    // release is `emitVtablelessBuiltinRelease`, the same one an explicit
    // `r.Dispose()` now takes.
    //
    // fix #2973 (stdlib §6.4, v0.240): the same hole one receiver over —
    // `using var a := new Atomic<int>(0);` emitted NO scope-exit release at all
    // (measured: 4800 bytes in 200 allocations under generated-code LSan, while
    // the explicit `a.Dispose()` chain's `Atomic` arm was clean). So this arm no
    // longer hardcodes `Random`: the three DETECTION probes below are the
    // reusable part and the NAME is the parameter, supplied by
    // `usingAutoDropVtablelessBuiltin` — which sits next to
    // `emitVtablelessBuiltinRelease`, the release it has to agree with, and
    // carries the measured population.
    {
        const char* vlb = nullptr;
        if (ld->type)
            vlb = usingAutoDropVtablelessBuiltin(
                      builtinTypeName(ctx_.resolvedType(*ld->type)));
        if (!vlb && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
                // The AST SPELLING alone does not say whether this is the
                // built-in or a user class that merely shares its name, and
                // freeing a user object with a built-in's C release is
                // memory-unsafe. The pre-#2973 spelling of this branch read
                // `ne->type->name->parts[0]` bare; #2973 guarded it here, and
                // #2991 moved that guard into `newExprBuiltinHead` so EVERY arm
                // of this chain gets it from one place instead of one arm at a
                // time. (This arm's private `!nrt->declaration` test is the
                // narrower half of what `builtinTypeName` already decides —
                // which also sees a `builtinClassSym` — so routing through the
                // shared helper keeps this arm's behaviour and drops the
                // duplicate.)
                vlb = usingAutoDropVtablelessBuiltin(newExprBuiltinHead(ne));
            }
        }
        if (!vlb && ld->initializer)
            vlb = usingAutoDropVtablelessBuiltin(
                      builtinTypeName(ctx_.exprType(*ld->initializer)));
        if (vlb) {
            Disposal d{it->second, nullptr};
            d.vtablelessBuiltin = vlb;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // stdlib §7.2 / issue #645: a `using var` bound to a FileStream — a builtin
    // heap handle (bz_filestream_t*) with no user TypeSymbol, disposed via
    // bz_filestream_dispose (flush + close). Recognised by the same two
    // patterns as Stopwatch directly above: the NewExpr type name, or the
    // initializer's / declared type's builtin type name.
    {
        bool isFS = false;
        if (ld->type)
            if (auto* rt = ctx_.resolvedType(*ld->type))
                isFS = builtinTypeName(rt) == "FileStream";
        if (!isFS && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isFS = newExprBuiltinHead(ne) == "FileStream";
        }
        if (!isFS && ld->initializer) {
            if (auto* rt = ctx_.exprType(*ld->initializer))
                isFS = builtinTypeName(rt) == "FileStream";
        }
        if (isFS) {
            Disposal d{it->second, nullptr};
            d.fileStream = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // stdlib §10.1/§10.2/§10.3 / §32.6 / fix #977: a `using var` bound to a
    // CString, WString, or RawBytes produced by a static From/FromBytes factory.
    // All three are malloc'd buffers; disposal is a plain free() (null-guarded).
    // Recognised by the initializer's sema exprType having builtinTypeName equal
    // to "CString", "WString", or "RawBytes" (set by the ExprTypecheck fix above).
    // No explicit type annotation pattern is needed — the only way to produce an
    // owned CString/WString/RawBytes without an extern return type is via these
    // static factories; extern-returning CString? lives a different path.
    {
        bool isFfiBuf = false;
        bool isRawBytes = false;   // fix #985: RawBytes needs the two-level free
        if (!isFfiBuf && ld->initializer) {
            if (auto* rt = ctx_.exprType(*ld->initializer)) {
                std::string_view n = builtinTypeName(rt);
                isFfiBuf = (n == "CString" || n == "WString" || n == "RawBytes");
                isRawBytes = (n == "RawBytes");
            }
        }
        if (isFfiBuf) {
            Disposal d{it->second, nullptr};
            d.ffiBuffer = true;
            // fix #985: a RawBytes is a { ptr, len } struct — free both the
            // owned buffer and the struct (bz_rawbytes_free), not a single
            // free() of a bare buffer (CString/WString).
            d.rawBytes = isRawBytes;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §6.1 / §30.8: a `using var` bound to a CancellationTokenSource — a
    // builtin owned class with no user TypeSymbol, disposed via bz_cts_dispose
    // (idempotent: cancels surviving token observers, then frees the source).
    // Recognised by three patterns:
    //   1. Explicit type annotation names CancellationTokenSource (astNode path).
    //   2. Initializer is `new CancellationTokenSource()` (NewExpr type name).
    //   3. (#463) Initializer is a CallExpr whose sema exprType is
    //      CancellationTokenSource — e.g. `CancellationTokenSource.WithCancelAfter(d)`.
    //      After the sema fix, the call expression carries a TypeRef with
    //      builtinClassSym("CancellationTokenSource") as declaration (no user
    //      TypeDecl), so builtinTypeName returns "CancellationTokenSource".
    {
        bool isCTS = false;
        if (ld->type) {
            auto* rt = ctx_.resolvedType(*ld->type);
            isCTS = rt && rt->kind == sema::TypeRef::Kind::Named &&
                    !rt->declaration && rt->astNode && rt->astNode->name &&
                    !rt->astNode->name->parts.empty() &&
                    rt->headName() == "CancellationTokenSource";
        }
        if (!isCTS && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
                isCTS = newExprBuiltinHead(ne) == "CancellationTokenSource";
            }
        }
        // Pattern 3 (#463): static factory (e.g. WithCancelAfter) whose sema
        // return type is CancellationTokenSource — identified via builtinTypeName.
        if (!isCTS && ld->initializer) {
            if (auto* rt = ctx_.exprType(*ld->initializer))
                isCTS = builtinTypeName(rt) == "CancellationTokenSource";
        }
        if (isCTS) {
            Disposal d{it->second, nullptr};
            d.cancellationTokenSource = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §6.2 / issue #647: a `using var` bound to a Mutex.
    // No user TypeSymbol; recognised by NewExpr type name or inferred exprType
    // name "Mutex". At scope end, bz_mutex_dispose is called (idempotent:
    // marks disposed, drops the Mutex object's core ref).
    {
        bool isMx = false;
        // fix-forward #6776 (§6.2 / §28.3 / §2.5, v0.340): no astNode gate. A
        // `using var x := Lib.MakeMutex();` whose type is INFERRED from an
        // imported factory's `owned Mutex` return carries an astNode-less
        // TypeRef (the wire puts the name on `importedName`; `headName()`
        // reads both, per 78d28fd2), so the gate declared it "not a Mutex", no
        // disposal entry was registered, and the Mutex leaked at scope end —
        // pre-#6776 as well (MEASURED at 4bf709ff: 4,800 B / 100 allocs per
        // 100 iterations; at 78d28fd2 the tagged Mutex is two allocations, so
        // 8,800 B / 200). The same-module `new Mutex()` spelling and the
        // annotated `using var x: Mutex := …` spelling are clean on the same
        // binaries, so the gate was the whole defect. `!rt->declaration` still
        // excludes a user class that happens to be named `Mutex`. The #2374
        // astNode-gate audit lists this pattern; this is one site of it.
        auto isMutexTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->headName() == "Mutex";
        };
        if (ld->type)
            isMx = isMutexTypeName(ctx_.resolvedType(*ld->type));
        if (!isMx && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isMx = newExprBuiltinHead(ne) == "Mutex";
        }
        if (!isMx && ld->initializer)
            isMx = isMutexTypeName(ctx_.exprType(*ld->initializer));
        if (isMx) {
            Disposal d{it->second, nullptr};
            d.mutex = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §6.2 / issue #647: a `using var` bound to a Lock (owned guard returned
    // by Mutex.Acquire() / TryAcquire()). No user TypeSymbol; recognised by the
    // inferred expression type name "Lock". At scope end, bz_lock_release is
    // called (idempotent per §28.2: the released flag prevents double-release).
    // bz_lock_release is null-safe (handles a null Lock? on the timeout path).
    {
        bool isLk = false;
        auto isLockTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == "Lock";
        };
        if (ld->type)
            isLk = isLockTypeName(ctx_.resolvedType(*ld->type));
        // Lock can only be obtained from a method call, so check the initializer
        // expression type (the return type of Acquire / TryAcquire).
        if (!isLk && ld->initializer)
            isLk = isLockTypeName(ctx_.exprType(*ld->initializer));
        if (isLk) {
            Disposal d{it->second, nullptr};
            d.lock = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §6.3 / issue #647: a `using var` bound to a Semaphore.
    // No user TypeSymbol; recognised by type name "Semaphore". At scope end,
    // bz_semaphore_dispose is called (idempotent: marks disposed, drops the
    // Semaphore object's core ref).
    {
        bool isSem = false;
        auto isSemaphoreTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == "Semaphore";
        };
        if (ld->type)
            isSem = isSemaphoreTypeName(ctx_.resolvedType(*ld->type));
        if (!isSem && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isSem = newExprBuiltinHead(ne) == "Semaphore";
        }
        if (!isSem && ld->initializer)
            isSem = isSemaphoreTypeName(ctx_.exprType(*ld->initializer));
        if (isSem) {
            Disposal d{it->second, nullptr};
            d.semaphore = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §6.3 / issue #647: a `using var` bound to a SemaphoreToken (owned
    // permit guard returned by Semaphore.Acquire() / TryAcquire()). No user
    // TypeSymbol; recognised by the inferred expression type name "SemaphoreToken".
    // At scope end, bz_semaphore_token_release is called (idempotent per §28.2).
    // bz_semaphore_token_release is null-safe (handles null SemaphoreToken?).
    {
        bool isTok = false;
        auto isSemTokenTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == "SemaphoreToken";
        };
        if (ld->type)
            isTok = isSemTokenTypeName(ctx_.resolvedType(*ld->type));
        // SemaphoreToken can only be obtained from a method call (Acquire /
        // TryAcquire), so check the initializer expression type.
        if (!isTok && ld->initializer)
            isTok = isSemTokenTypeName(ctx_.exprType(*ld->initializer));
        if (isTok) {
            Disposal d{it->second, nullptr};
            d.semaphoreToken = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §30.15 (#600 phase c): a `using var` bound to a Channel<T>.
    // No user TypeSymbol; recognised by type name "Channel". At scope end,
    // bz_channel_dispose is called (closes channel, faults pending receivers with
    // ChannelClosedException, disposes undelivered items in reverse insertion
    // order per §28.11).
    // Detection: NewExpr type name OR inferred exprType name "Channel".
    {
        bool isCh = false;
        // #5313 / §30.15 / stdlib §6.9 (v0.313): `builtinTypeName` sees the
        // imported `astNode == nullptr` / `importedName` shape that a
        // `Channel<T>` returned by an imported factory arrives in; the
        // hand-rolled `astNode` test did not, so the arm was skipped, no
        // `d.channel` disposal was registered, the value leaked at scope end,
        // and #2992's end-of-chain guard fired `internal:` (measured 1600
        // allocations / 412800 bytes over 200 iterations). Same third shape
        // and same fix as the `IsClosed` property arm in LlvmBackend_Exprs.cpp
        // and sema's `builtinInstName`.
        auto isChannelTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   builtinTypeName(rt) == "Channel";
        };
        if (ld->type)
            isCh = isChannelTypeName(ctx_.resolvedType(*ld->type));
        if (!isCh && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isCh = newExprBuiltinHead(ne) == "Channel";
        }
        if (!isCh && ld->initializer)
            isCh = isChannelTypeName(ctx_.exprType(*ld->initializer));
        if (isCh) {
            Disposal d{it->second, nullptr};
            d.channel = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §30.15 (#600 phase c): a `using var` bound to a ChannelSender<T>.
    // No user TypeSymbol; recognised by type name "ChannelSender". At scope end,
    // bz_channel_sender_release is called (decrements sender count; may close
    // the channel if this was the last sender).
    {
        bool isTx = false;
        // #5313: same `builtinTypeName` chokepoint and same imported-shape
        // reason as the `Channel` arm directly above — a `ChannelSender<T>`
        // reached through an imported factory skipped its release too.
        auto isSenderTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   builtinTypeName(rt) == "ChannelSender";
        };
        if (ld->type)
            isTx = isSenderTypeName(ctx_.resolvedType(*ld->type));
        if (!isTx && ld->initializer)
            isTx = isSenderTypeName(ctx_.exprType(*ld->initializer));
        if (isTx) {
            Disposal d{it->second, nullptr};
            d.channelSender = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §28.13 / stdlib §2.16 (#603): a `using var` bound to a Shared<T> handle.
    // No user TypeSymbol; recognised by type name "Shared". At scope end,
    // bz_shared_release decrements the strong count and disposes the inner
    // value exactly once when the last strong handle is released.
    // Detection patterns mirror CTS (declared type OR NewExpr type name):
    //   1. Explicit type annotation names Shared<T>.
    //   2. Initializer is `new Shared<T>(...)` (NewExpr type name).
    //   3. Initializer is a call returning Shared<T> (Clone()).
    {
        bool isShared = false;
        auto isSharedTypeName = [](const sema::TypeRef* rt) {
            return builtinTypeName(rt) == "Shared";
        };
        if (ld->type)
            isShared = isSharedTypeName(ctx_.resolvedType(*ld->type));
        if (!isShared && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isShared = newExprBuiltinHead(ne) == "Shared";
        }
        if (!isShared && ld->initializer)
            isShared = isSharedTypeName(ctx_.exprType(*ld->initializer));
        if (isShared) {
            Disposal d{it->second, nullptr};
            d.sharedHandle = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §28.13 / stdlib §2.16 (#603): a `using var` bound to a Weak<T> handle.
    // No user TypeSymbol; recognised by type name "Weak". At scope end,
    // bz_weak_release decrements the weak count and frees the control block
    // when both strong and weak counts are 0.
    // fix #7508 (spec §28.13, stdlib §2.16, v0.355): the `out using var`
    // slot TryUpgrade used to create is GONE — `TryUpgrade` is the Try
    // shape-(b) NULLABLE RETURN `TryUpgrade(): owned Shared<T>?`, so the
    // handle is produced by the call's RESULT. A `using var` bound to that
    // result is recognised by the sharedHandle arm ABOVE (the result's type
    // head is "Shared", nullable or not), and its scope-end release is
    // null-guarded — a null binding's disposal is a no-op (stdlib §2.16).
    {
        bool isWeak = false;
        auto isWeakTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == "Weak";
        };
        if (ld->type)
            isWeak = isWeakTypeName(ctx_.resolvedType(*ld->type));
        if (!isWeak && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isWeak = newExprBuiltinHead(ne) == "Weak";
        }
        if (!isWeak && ld->initializer)
            isWeak = isWeakTypeName(ctx_.exprType(*ld->initializer));
        if (isWeak) {
            Disposal d{it->second, nullptr};
            d.weakHandle = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // issue #545: a `using var` bound to a __Buffer<T>.
    // No user TypeSymbol; recognised by type name "__Buffer" in the declared type
    // or the NewExpr type name.  At scope end, bz_buffer_free is called (null-safe
    // plain free — value elements carry no disposal obligation).
    {
        bool isBuf = false;
        auto isBufferTypeName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == "__Buffer";
        };
        if (ld->type)
            isBuf = isBufferTypeName(ctx_.resolvedType(*ld->type));
        if (!isBuf && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isBuf = newExprBuiltinHead(ne) == "__Buffer";
        }
        if (!isBuf && ld->initializer)
            isBuf = isBufferTypeName(ctx_.exprType(*ld->initializer));
        if (isBuf) {
            Disposal d{it->second, nullptr};
            d.buffer = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §6.6 / issue #974: a `using var` bound to a TaskCompletionSource<T>,
    // OwningTaskCompletionSource<T>, or TaskCompletionSource (non-generic).
    // No user TypeSymbol; recognised by builtin type name. At scope end:
    //   1. bz_tcs_fault_if_pending(tcs, ioe_vtable) — faults the inner task with
    //      InvalidOperationException if not yet completed (so no awaiter hangs).
    //   2. Error-object cleanup on the inner task (mirrors d.task path).
    //   3. bz_task_fire_and_forget(inner_task) — releases the task when done.
    //   4. bz_tcs_free(tcs) — frees the TCS struct itself.
    // Detection: declared type OR NewExpr type name (both forms appear in practice).
    {
        bool isTcs = false;
        auto isTcsTypeName = [](const sema::TypeRef* rt) {
            if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
            if (rt->declaration) return false;
            if (!rt->astNode || !rt->astNode->name ||
                rt->astNode->name->parts.empty()) return false;
            std::string_view n = rt->headName();
            return n == "TaskCompletionSource" ||
                   n == "OwningTaskCompletionSource";
        };
        if (ld->type)
            isTcs = isTcsTypeName(ctx_.resolvedType(*ld->type));
        if (!isTcs && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isTcs = newExprBuiltinHead(ne) == "TaskCompletionSource" ||
                        newExprBuiltinHead(ne) == "OwningTaskCompletionSource";
        }
        if (!isTcs && ld->initializer)
            isTcs = isTcsTypeName(ctx_.exprType(*ld->initializer));
        if (isTcs) {
            Disposal d{it->second, nullptr};
            d.tcs = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // §6.5 / §24 (#2026): a `using var` bound to an EventSource<T> /
    // AsyncEventSource<T>. These are bz_event_source_t* objects with no user
    // TypeSymbol and no vtable (the same runtime object emitInstanceInit mints
    // for a keyword-form event and that Subscribe/Add/Remove/Raise/RaiseAsync
    // dispatch against); at scope end they are freed via bz_event_source_free
    // (null-safe: reclaims the subscriber list and the struct, NOT the borrowed
    // handler closures — those are owned by their Subscriptions). Sync and async
    // sources share one runtime representation, so both free identically.
    // Without this arm the source leaked its 32-byte struct at scope end (the
    // owned-FIELD path in emitOwnedFieldDisposals already freed EventSource
    // fields via the same runtime call; the local path was simply not wired —
    // pre-existing gap the #2017 generic-factory path merely reaches).
    // Detection mirrors ChannelSender / Shared<T>: declared type name, NewExpr
    // type name, OR inferred initializer exprType name (the generic-factory
    // shape `using var e := MakeSource<T>();`).
    {
        // An imported field's type carries the name without a node (§38.4).
        auto isEvSrcName = [](const sema::TypeRef* rt) {
            const std::string_view head = builtinTypeName(rt);
            return head == "EventSource" || head == "AsyncEventSource";
        };
        bool isES = false;
        if (ld->type) isES = isEvSrcName(ctx_.resolvedType(*ld->type));
        if (!isES && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isES = newExprBuiltinHead(ne) == "EventSource" ||
                       newExprBuiltinHead(ne) == "AsyncEventSource";
        }
        if (!isES && ld->initializer)
            isES = isEvSrcName(ctx_.exprType(*ld->initializer));
        if (isES) {
            Disposal d{it->second, nullptr};
            d.eventSource = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // fix #1832 / stdlib §6.5 (v0.187): a `using var` bound to a
    // SharedEventSource<T>. Same shape as the `eventSource` arm above
    // (declaration-less Named ref, bz_event_source_t* rep), with the
    // cross-domain entry point bz_shared_event_source_free so the
    // synchronized quiescence lands on the right runtime call. Without
    // this arm the source leaks its subscriber list + struct at scope end
    // — the codegen-owned-field path already routes owned SharedEventSource
    // fields through isOwnedSharedEventSourceField above, but the LOCAL
    // path is wired here.
    {
        auto isSharedEvSrcName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->astNode && rt->astNode->name &&
                   !rt->astNode->name->parts.empty() &&
                   rt->headName() == "SharedEventSource";
        };
        bool isSES = false;
        if (ld->type) isSES = isSharedEvSrcName(ctx_.resolvedType(*ld->type));
        if (!isSES && ld->initializer) {
            if (auto* ne =
                    dynamic_cast<const ast::NewExpr*>(ld->initializer.get()))
                isSES = newExprBuiltinHead(ne) == "SharedEventSource";
        }
        if (!isSES && ld->initializer)
            isSES = isSharedEvSrcName(ctx_.exprType(*ld->initializer));
        if (isSES) {
            Disposal d{it->second, nullptr};
            d.sharedEventSource = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // stdlib §6.7 / §30.5: a `using var` bound to a Task / Task<T> / OwningTask<T>.
    // Tasks have no user TypeSymbol; at scope end the task is freed via bz_task_free.
    // Double-free safety: lowerAwait only frees tasks whose operand is an anonymous
    // CallExpr (e.g. `await Producer()`), never a named local (`await t`) — so a
    // using-var-bound task is freed exactly once here at scope end.
    // Recognised by the initializer's inferred expression type name "Task" or
    // "OwningTask", or by the declared type name.
    if (const sema::TypeRef* tt = taskTypeOfLocal(ld)) {
        // fix #3096 follow-up (§28.10 / §28.3 SB-01, v0.252): registration site
        // ONE of the `d.task` scope-end disposal, gated on THE shared
        // owns-the-frame predicate. Today this is implied by the
        // `usingVarSourceIsBorrow` early-return at the top of this function, so
        // the guard changes no behavior — it is here so that the site which
        // REGISTERS the obligation and the site which MOVES it into a chained
        // slot (chainedReturnOwnedTaskSource) ask the same function rather than
        // two expressions that happen to agree. They did not agree: #3096
        // shipped reading `ld->isUsing` alone and chained a borrow pin.
        if (!taskLocalOwnsFrame(ld)) return;
        Disposal d{it->second, nullptr};
        d.task = true;
        // §30.15 (v0.179, #1524): a Receive() task overrides the ordinary
        // disposal below with the channel abandonment give-back protocol — see
        // the field's doc comment (LlvmBackend_impl.hpp) and
        // bz_channel_receive_abandon. `taskOwnedResultDisposer` is deliberately
        // left unset in this branch: the abandon path never disposes a
        // produced item, so no per-T disposer thunk is needed.
        d.channelReceiveTask = isChannelReceiveInitializer(ld);
        // §30.5 / #1258: an OwningTask<T:class> owns its produced result. If the
        // task is dropped at scope end without an intervening await taking the
        // result (bz_task_take_result zeros it on consume), the produced owned
        // class result would leak. Attach the per-T disposer (shared with the
        // plain-`var` auto-drop path so the two cannot drift, #1868).
        attachOwningTaskResultDisposer(d, tt);
        disposeStack_.back().push_back(d);
        return;
    }
    // fix #7075 (§38.3, v0.390): a store may leave any value in an `Object` or
    // interface local that starts with a collection or a `StringBuilder`. The
    // entries below free a value of the initializer's type without asking, so
    // they are for a local that provably still holds its initializer. Whether
    // the ownership pass drops the local at its scope end or only on some
    // paths (a `move` on another, an async body) does not change what the slot
    // may hold. `boxForTarget` has told the header of a borrowing array what
    // its element type knew (§41.1).
    if (ownedClassLocalSlotIsObjectTyped(ld) &&
        !opaqueLocalProvablyUnwritten(ld)) {
        const auto startsWithBuilder = [&] {
            const ast::Expr* const init = ld->initializer.get();
            if (!init) return false;
            if (const auto* made = dynamic_cast<const ast::NewExpr*>(init);
                made && newExprBuiltinHead(made) == "StringBuilder")
                return true;
            const sema::TypeRef* const rt = ctx_.exprType(*init);
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->headName() == "StringBuilder";
        };
        if (collectionTypeOfLocal(ld) || dictTypeOfLocal(ld) ||
            linkedListTypeOfLocal(ld) || startsWithBuilder()) {
            Disposal d{it->second, nullptr};
            d.objectSlotDispose = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // #362 / stdlib §4.5: a `using var` bound to a heap collection
    // (Array<T>/OwningArray<T>/Dictionary/Set/…). These are builtins with no
    // user TypeSymbol, so classOfLocal returns null; recognize them by name and
    // register a collection disposal. For an OWNING collection of class
    // elements the disposal cascades into the elements (the leak fixed here);
    // a borrowing collection or value elements free only the backing.
    // per §4.6/§4.7: a `using var` LinkedList<T>/OwningLinkedList<T>. Check BEFORE
    // the array-backed collection path because isCollectionTypeName now excludes
    // LinkedList (it is bz_llist_t-backed, not bz_array_t-backed).
    if (const sema::TypeRef* llTy = linkedListTypeOfLocal(ld)) {
        Disposal d{it->second, nullptr};
        d.linkedList = true;
        // #602 / §28.11 v0.135: derive element disposer directly from
        // elementPolicyFor (covering class/interface elements).
        {
            // fix-forward #9100 / §3.6 rule 2 / §28.11 (v0.359): the
            // SUBSTITUTED element type, as the list's inserts read it
            // (`slotStringTestElementType`; a no-op outside a monomorphized
            // generic body).
            const sema::TypeRef* llEl = slotStringTestElementType(llTy,
                (!llTy->genericArgs.empty()) ? llTy->genericArgs[0] : nullptr);
            // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
            // (astNode-less, head in `importedName`) must match the same arm.
            bool llIsOwning =
                common::isOwningPrefixedName(llTy->headName());
            d.collectionElemDisposer =
                elementPolicyFor(llEl, llIsOwning).disposerThunk;
            // fix #2686 / §28.9 / §28.11: release the +1 a borrowing
            // `LinkedList<string>` took on each element at insert. Every insert
            // path now retains (`.AddFirst`/`.AddLast`/`.AddBefore`/`.AddAfter`
            // via `llIsStrElem` in LlvmBackend_Calls3.cpp, and the literal arm
            // via `llitIsStrElem` in materializeHeapCollectionLiteral), so this
            // is the balanced half — the same fallback the sibling array branch
            // below and buildCollectionTempDisposal already apply. Without it a
            // `using var`/auto-drop `LinkedList<string>` local would LEAK one
            // reference per element now that construction retains.
            // OwningLinkedList is excluded by construction: elementPolicyFor puts
            // an owning-family string in the Value row (no retain at insert —
            // the element is `owned`, a transfer), so `llIsOwning` must be false.
            // fix #9107 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate
            // is GONE — a `string?` element is the same §28.11 *runtime-managed
            // reference* row as a `string` one (§3.6's *Nullable forms*), so the
            // list co-owns it exactly like `LinkedList<string>` does.
            if (!d.collectionElemDisposer && !llIsOwning && llEl &&
                llEl->kind == sema::TypeRef::Kind::Primitive &&
                llEl->primitive == sema::PrimitiveType::String &&
                elementPolicyFor(llEl, /*owning=*/false).cat ==
                    ElementPolicy::Category::RuntimeManaged)
                d.collectionElemDisposer = stringElementReleaseThunk();
        }
        disposeStack_.back().push_back(d);
        return;
    }
    // fix #2630 / §28.5/§28.11 / stdlib §4.3-§4.5: a `using var` typed by a
    // list interface (IReadOnlyList<T> / IList<T> / IOwningList<T>). The
    // sibling collectionTypeOfLocal branch above deliberately REJECTS these
    // shapes — they are not builtin-concrete array-backed names, and the
    // erased static head erases whether the dynamic backing is borrowing
    // (`Array<T>` — elements must NOT be disposed) or owning (`OwningArray<T>`
    // — elements MUST be, per #2608's disposer-stamped header). The FIELD
    // free site handles this via bz_array_free_dynamic (#2608). Mirror it
    // here for the local-disposal path, which previously registered NOTHING
    // for these shapes and so leaked every Cell of an owning-backed
    // `using var v: IReadOnlyList<Cell>` (measured: 2/2 leaked + the
    // bz_array_t itself, 216 B total).
    //
    // Detection mirrors the field site: derive a static element disposer via
    // elementPolicyFor; fall back to the string-element release thunk for a
    // borrowing string; fall back to bz_array_free_dynamic for a borrowing
    // interface with class/value elements (the disposer header was stamped
    // at construction if the backing is owning, else NULL → degenerate).
    // IOwningList<T> is statically owning and gets the static disposer path
    // — elementPolicyFor(elem, owning=true) yields a vtable thunk that
    // matches OwningArray<T>'s existing scope-end path.
    //
    // Why we do NOT route IOwningList<T> through the dynamic path: the
    // disposer is statically known and bz_array_free(arr, disposer) is one
    // fewer indirection than bz_array_free_dynamic. The dynamic path is the
    // LAST-resort fallback only for the static head that genuinely cannot
    // tell the two backings apart.
    if (const sema::TypeRef* liTy = listInterfaceTypeOfLocal(ld)) {
        bool ifaceIsOwning = builtinTypeName(liTy) == "IOwningList";
        const sema::TypeRef* liEl =
            (!liTy->genericArgs.empty()) ? liTy->genericArgs[0] : nullptr;
        ElementPolicy cp = elementPolicyFor(liEl, ifaceIsOwning);
        Disposal d{it->second, nullptr};
        d.collection = true;
        d.collectionElemDisposer = cp.disposerThunk;
        // String-element release thunk: matches the LinkedList sibling and
        // the field-path string gate (#401/#429). For an OwningList<string>
        // this branch is dead — stdlib §4.4 rejects owning + string — and
        // elementPolicyFor(liEl, true) already yields a non-throwing Value
        // row, so the disposer stays null (correctly: no element release).
        if (!d.collectionElemDisposer && !ifaceIsOwning && liEl &&
                !liEl->nullable &&
                liEl->kind == sema::TypeRef::Kind::Primitive &&
                liEl->primitive == sema::PrimitiveType::String &&
                cp.cat == ElementPolicy::Category::RuntimeManaged)
            d.collectionElemDisposer = stringElementReleaseThunk();
        // fix #9616 / §28.11 / §28.9 (v0.360): the FUNCTION-typed twin. A
        // function element is the same §28.11 *runtime-managed reference* row
        // as `string`: the array-backed slot co-owns ONE reference (the take
        // is the store), and the collection's free gives it back. The pair is
        // a property of the RUNTIME slot, not of the static head's spelling
        // (#9104), so the borrowing list-interface views are in
        // `isFunctionSlotPairedCollectionName` and the `Array<Fn>` branch
        // below installs the very same thunk; without this the view's
        // scope-end free (`bz_array_free_dynamic`) strands the slot's
        // reference and the closure cell outlives the collection. The
        // temporary twin is #9601.
        if (!d.collectionElemDisposer && !ifaceIsOwning &&
            isFunctionElementSlotPaired(liTy, liEl))
            d.collectionElemDisposer = functionElementReleaseThunk();
        // Dynamic-free fallback: a borrowing list interface typed local whose
        // element policy yielded no static disposer — defer to the disposer
        // the owning backing stamped into its bz_array_t header at
        // construction (#2608). A borrowing backing's header is NULL and the
        // dynamic path degenerates to bz_array_free(arr, null) — i.e. exactly
        // the call it replaces for the borrowing backing, bit-for-bit
        // unchanged. Set ONLY when no static disposer was derived; otherwise
        // the statically-known path stays the call (cheaper, one fewer load).
        d.collArrayDynamicFree = !d.collectionElemDisposer && !ifaceIsOwning;
        disposeStack_.back().push_back(d);
        return;
    }
    if (const sema::TypeRef* collTy = collectionTypeOfLocal(ld)) {
        if (isCollectionTypeName(collTy)) {
            // #429 / §28.9 / §4.10: Set<string> is dict-backed (bz_dict_t*), NOT
            // array-backed — intercept BEFORE the d.collection = true branch so we
            // route it through bz_dict_free (with bz_set_string_keys_release) instead
            // of the erroneous bz_array_free path that every Set<T> currently falls
            // into (pre-existing safe-but-leaky behavior for non-string sets). This
            // is the minimal targeted fix for the #429 Set<string> sub-slice; fixing
            // all Set<T> disposal (replacing bz_array_free with bz_dict_free) is a
            // broader correctness fix deferred to a separate lane.
            // #602 / §28.11 v0.135: derive element category from elementPolicyFor.
            // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
            // (astNode-less, head in `importedName`) must match the same arm.
            bool collIsOwning =
                common::isOwningPrefixedName(collTy->headName());
            // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
            // (astNode-less, head in `importedName`) must match the same arm.
            bool isSetName =
                (collTy->headName() == "Set" ||
                 collTy->headName() == "OwningSet" ||
                 // stdlib §4.18 (#1426): SortedSet shares the bz_dict_t* rep.
                 collTy->headName() == "SortedSet");
            // #1012 / §4.10: a Set/OwningSet is DICT-BACKED whenever its element is
            // generic-dict-eligible (records, non-nullable primitives/enums, and —
            // for sets — strings; see genericBackingType / lowerNew). Such a Set
            // MUST be freed via bz_dict_free (the struct AND its entries), not
            // bz_array_free — the latter leaks the bz_dict struct (#1012: Set<int>
            // leaked 64 B + entries; only Set<string> was previously intercepted).
            // String elements are KEYS carrying a co-owned +1, released by
            // dictStringKeys before the free; value-type/record/enum keys carry no
            // per-element obligation (null disposer — value types, nothing to
            // dispose). A class/interface/nullable element is NOT dict-eligible
            // (genericBackingType returns null) → that Set stays array-backed and
            // falls through to the bz_array_free path below with its #888 element
            // disposer, which is correct for that (array-backed) representation.
            bool setDictBacked = isSetName &&
                genericBackingType(collTy, 0, /*isSet=*/true, nullptr) != nullptr;
            if (setDictBacked) {
                Disposal d{it->second, nullptr};
                d.dict = true;
                if (isStringElementSlotPaired(collTy, collTy->genericArgs[0]))
                    d.dictStringKeys = true;  // string keys: release +1 before free
                // fix #4091 / §28.11 / §28.9: an OwningSet<T> whose T is itself a
                // BORROWING built-in collection (Array / Stack / Queue /
                // LinkedList / FrozenArray / Dictionary / SortedDictionary) —
                // the set stores each element as a void* in the generic-key
                // table's key slot (key_size == sizeof(void*)), and the OWNING
                // set must reclaim each non-null inner collection at scope end
                // via its matching runtime free fn (bz_array_free / bz_llist_free
                // / bz_dict_free), with NULL inner disposer (the borrow family
                // does not own its own elements). Set `dictKeyDisposer` to the
                // per-TypeRef thunk built by elementPolicyFor's #4054
                // borrowing-builtin arm — at scope end the disposal emits
                // bz_set_coll_keys_dispose(tbl, disp) BEFORE bz_dict_free(tbl,
                // null); the subsequent bz_dict_free reclaims the key copies and
                // the table itself.
                //
                // Skipped for the borrowing `Set<T>` (the set only borrows the
                // inner collection; its real owner is elsewhere and would double-
                // free if this site disposed too) and for SortedSet (rejected by
                // sema — SortedSet<T> requires `where T: IComparable<T>` which
                // excludes built-in collections). Skipped for value-typed and
                // record/enum/choice elements (no per-element obligation;
                // bz_dict_free(tbl, null) reclaims the value-byte key copies
                // directly).
                if (collIsOwning && collTy && collTy->genericArgs.size() == 1) {
                    const sema::TypeRef* collEl = collTy->genericArgs[0];
                    ElementPolicy kp = elementPolicyFor(collEl, /*owningFamily=*/true);
                    if (kp.disposerThunk &&
                        kp.cat == ElementPolicy::Category::ClassOwned) {
                        d.dictKeyDisposer = kp.disposerThunk;
                    }
                }
                disposeStack_.back().push_back(d);
                return;
            }
            Disposal d{it->second, nullptr};
            d.collection = true;
            // #602 / §28.11 v0.135: element disposer from policy (class/interface
            // owned → vtable thunk; Shared/Weak owned → shared/weak release thunk).
            {
                const sema::TypeRef* collEl =
                    (!collTy->genericArgs.empty()) ? collTy->genericArgs[0] : nullptr;
                ElementPolicy cp = elementPolicyFor(collEl, collIsOwning);
                d.collectionElemDisposer = cp.disposerThunk;
                // fix #10123 (stdlib §4.9 / §28.11 / §28.5, v0.363): an
                // OWNING collection whose ELEMENTS are §4.9
                // `DrainedEntry<K, V>` structs owns every entry (§28.11's
                // element-slot policy: a "class / interface type" element in
                // the OWNING family is an OWNED slot), and the entry OWNS its
                // `V` (stdlib §4.9's `public owned Value: V;`).
                //
                // The entry is LOWERED as the by-value `{K, V}` struct — no
                // user TypeDecl, hence no vtable — so `elementPolicyFor`
                // classifies it as a VALUE row (a null disposer thunk) and
                // `bz_array_free`'s per-element walk (a STRIDE-8 offset)
                // addresses neither field of a 16-byte element. The entries'
                // owned `V`s leaked. The collection's free therefore runs the
                // entry walk itself, at the element's own stride.
                markDrainedEntryElementCollection(d, collEl, collIsOwning);
                // #429 / §4.6 / §28.9: a borrowing Array/Stack/Queue<string>
                // co-owns a +1 per element — use the string-release thunk.
                // Mutually exclusive with the class-disposer above.
                // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable`
                // gate is GONE — a `string?` element is the same
                // §28.11 *runtime-managed reference* row as a `string` one
                // (§3.6's *Nullable forms* rule reads the element category of
                // `V?` as `V`, nullability stripped), so `Array<string?>` co-owns
                // a +1 per element exactly as `Array<string>` does and releases
                // it here (`null` is the null-safe release no-op). The gate was
                // issue #9064 (a +1 producer stored by `Array<string?>.Add` was
                // neither retained nor TRANSFERRED — its +1 was orphaned) and
                // issue #8485 (a BORROWED string stored by the same call was
                // stored without a reference — a use-after-free once the source
                // died). The same reading #8207 applied to a
                // `Dictionary<K, string?>` value.
                if (!d.collectionElemDisposer &&
                        cp.cat == ElementPolicy::Category::RuntimeManaged &&
                        // fix #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359):
                        // the scope-end free is the HALF that gives the slot's
                        // reference back, so it must read the SAME element type
                        // the insert read: the SUBSTITUTED one for the ARRAY
                        // family (whose slot lifecycle is paired — its free /
                        // Remove / Clear), the declaration-site one for the
                        // kinds whose removal path does not release (the
                        // STACK / QUEUE, issue #8453).
                        isStringElementSlotPaired(collTy, collEl)) {
                    d.collectionElemDisposer = stringElementReleaseThunk();
                }
                // fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the
                // FUNCTION-typed twin — a function element is the same
                // §28.11 *runtime-managed reference* row (a shared-reference
                // slot), so the collection co-owns a reference of its own on
                // the cell (the TAKE half is the store, below) and gives it
                // back here, at the collection's free ("Dispose() of the
                // collection: no user-visible work" — the references it holds
                // go back invisibly; the element's own holder keeps its
                // obligation). Before this the collection's reference was
                // never given back: issue #9104 measured the closure env
                // leaking per `Add` (12 800 B / 200 allocations over 200
                // iterations of `Array<Fn>`).
                //
                // The kind gate is the PAIRED one (`Array`): a take is only
                // sound where the collection gives the slot's reference back
                // itself. The element type is read RESOLVED (§3.6 rule 2 /
                // §14.1) so that a monomorphized generic body's take and
                // give-back halves agree.
                if (!d.collectionElemDisposer && collTy &&
                    isFunctionElementSlotPaired(collTy, collEl)) {
                    d.collectionElemDisposer = functionElementReleaseThunk();
                }
            }
            // fix #2660 / §15.4: a `using var xs: Array<Array<int>> := [[…],[…]]`
            // literal tree — free the interior nodes with the root. Only
            // installed for a PROVEN aggregate root (see
            // literalTreeNodeDisposerFor); the policy-derived disposer above is
            // null for exactly these shapes (a borrowing collection element),
            // so nothing is being displaced.
            if (!d.collectionElemDisposer)
                if (llvm::Function* nodeFree =
                        literalTreeNodeDisposerFor(ld, collTy))
                    d.collectionElemDisposer = nodeFree;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // #394 / stdlib §4.9 + #401 / stdlib §4.8: a `using var` bound to a
    // hash-backed dictionary (Dictionary<K,V>/OwningDictionary<K,V>). Dicts are
    // excluded from isCollectionTypeName (they free via bz_dict_free, not
    // bz_array_free), so they get their own disposal kind here. The per-value
    // callback is one of exactly three mutually exclusive things (or null):
    //   * #394: an OwningDictionary<K, class/interface> → cascade disposal into
    //     each surviving value (dispose + free via vtable) — #602: covers
    //     Interface too via elementPolicyFor.
    //   * #401: a borrowing Dictionary<K, record> → free each surviving record
    //     value BOX (plain free; a record is a value type with nothing to
    //     dispose, §3.2 / §9).
    //   * #429 / §28.9: a borrowing Dictionary<K, string> → release each
    //     surviving string value's +1 (bz_string_release via the
    //     stringElementReleaseThunk). The dict co-owns a +1 per stored value.
    // Keys are never disposed via dictValueDisposer (§4.9: keys are value-like;
    // the dictionary owns its values only). Exception: Set<string> stores strings
    // as KEYS — that case sets dictStringKeys = true (see the collection block
    // above) and leaves dictValueDisposer null.
    if (const sema::TypeRef* dictTy = dictTypeOfLocal(ld)) {
        Disposal d{it->second, nullptr};
        d.dict = true;
        // Set<string>: elements are KEYS — pre-free key release, not a val disposer.
        // #602 / §28.11 v0.135: use elementPolicyFor for the is-string-element test.
        // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
        // (astNode-less, head in `importedName`) must match the same arm.
        bool dictIsOwning =
            dictTy->headName() == "OwningDictionary";
        // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
        // (astNode-less, head in `importedName`) must match the same arm.
        bool isSetNameD =
            dictTy->headName() == "Set";
        if (isSetNameD && isStringElementSlotPaired(dictTy, dictTy->genericArgs[0])) {
            d.dictStringKeys = true;
        } else {
            // #602 / §28.11 v0.135: owning dict value disposer from policy.
            {
                const sema::TypeRef* dictVal =
                    (dictTy->genericArgs.size() > 1) ? dictTy->genericArgs[1]
                                                     : nullptr;
                d.dictValueDisposer =
                    elementPolicyFor(dictVal, dictIsOwning).disposerThunk;
            }
            if (!d.dictValueDisposer)
                d.dictValueDisposer = dictValueBoxFreer(dictTy);
            // #429 / §28.9: a borrowing Dictionary<K, string> co-owns a +1 per
            // stored value — release each at scope-end free via the string-release
            // thunk. Mutually exclusive with the owning-class and record-box-free
            // disposers checked above.
            if (!d.dictValueDisposer && !dictIsOwning) {
                const sema::TypeRef* dictVal =
                    (dictTy->genericArgs.size() > 1) ? dictTy->genericArgs[1]
                                                     : nullptr;
                if (dictVal) {
                    ElementPolicy dvp = elementPolicyFor(dictVal, false);
                    if (dvp.cat == ElementPolicy::Category::RuntimeManaged &&
                            dictVal->kind == sema::TypeRef::Kind::Primitive &&
                            dictVal->primitive == sema::PrimitiveType::String)
                        d.dictValueDisposer = stringElementReleaseThunk();
                }
            }
            // #9543 lane A (§28.9 / §28.11, v0.361; stdlib §4.8, §4.17): a
            // borrowing dictionary's function VALUE slot is paired — every
            // store took a reference of the slot's own — so the scope-end
            // free gives each back.
            if (!d.dictValueDisposer && !dictIsOwning &&
                isDictFnValueSlotPaired(dictTy))
                d.dictValueDisposer =
                    fnSlotReleaseThunk(FnSlotSink::DictionaryValue);
        }
        // fix #2660 / §15.4: a `using var groups: Dictionary<string, Array<int>>
        // := ["primes": […]]` literal tree — §15.4's own motivating example, and
        // the form the conformance corpus writes (spec_0060.bzl). Free the
        // interior nodes with the root. Only for a PROVEN aggregate root.
        // fix #5106 follow-up (§15.4/§28.9/§28.11, v0.313): the comment above
        // ("the three value-disposer derivations above all yield null for a
        // collection-typed value") is no longer true — #5106 added a
        // `dictValueBoxFreer` arm that now returns a FLAT thunk (a NULL inner
        // disposer) whenever V is itself a borrowing builtin collection,
        // exactly the aggregate shape this block exists for. Dropping the
        // `!d.dictValueDisposer` gate lets the proven-aggregate recursive
        // disposer win over that flat shortcut; literalTreeNodeDisposerFor
        // itself already returns null unless `ld` is a proven aggregate root,
        // so a non-aggregate collection-typed V is unaffected (it keeps the
        // flat #5106 thunk). Without this, every interior node of a 3-level
        // literal tree leaked (measured: 3 `Array<int>` / 360 bytes under
        // ASan/LSan for the §15.4 `depth_three_nesting` repro).
        if (!d.dictStringKeys)
            if (llvm::Function* nodeFree =
                    literalTreeNodeDisposerFor(ld, dictTy))
                d.dictValueDisposer = nodeFree;
        // fix #5106: the proven-safe flat value free — see
        // `dictFlatValueFreeSafe_`'s comment.
        if (!d.dictValueDisposer)
            d.dictValueDisposer = literalRootFlatValueFreer(ld, dictTy);
        disposeStack_.back().push_back(d);
        return;
    }
    // #628 / stdlib §4.9 v0.135: a `using var` bound to a DrainedEntry<K,V>
    // obtained from `for var entry in d.Drain() do … end`. The entry struct
    // holds {K key; V* value}; ownership of the V instance must be discharged
    // at scope end. Additionally, if K is string the bz_string_t* at field[0]
    // must be released (the drain runtime transferred its ownership to the
    // loop variable). Recognition: initializer's exprType has importedName
    // "DrainedEntry" (synthetic TypeRef set by sema for OwningDictionary.Drain
    // in ExprTypecheck_Calls.cpp).
    //
    // fix #10007 (stdlib §4.9, v0.361): the RECOGNITION is widened from
    // `importedName` to `headName()`, so the WRITTEN form is recognized too —
    // `var e := new DrainedEntry<string, R>(key, value)` (the §4.9 class's own
    // declared constructor). The written form's TypeRef carries an astNode (and
    // an EMPTY importedName), so the old test missed it: the entry's owned
    // `Value` was never discharged at scope end and the value LEAKED
    // (MEASURED under ASan/LSan: 16 B in 1 allocation for a single
    // `new DrainedEntry<string, R>("a", new R(1))` the program never disposed).
    //
    // `headName()` reads the syntactic head from the astNode for a WRITTEN ref
    // and falls back to importedName for the synthetic one — the same
    // written-vs-synthetic carve-out LlvmBackend_Layout.cpp's
    // `DictionaryEntry` / `DrainedEntry` layout branch uses.
    {
        const sema::TypeRef* iniTy = ld->initializer
            ? ctx_.exprType(*ld->initializer) : nullptr;
        bool isDrainedEntry =
            iniTy && iniTy->kind == sema::TypeRef::Kind::Named &&
            !iniTy->declaration && iniTy->headName() == "DrainedEntry" &&
            iniTy->genericArgs.size() >= 2 &&
            iniTy->genericArgs[0] && iniTy->genericArgs[1];
        if (isDrainedEntry) {
            const sema::TypeRef* kTy = iniTy->genericArgs[0];
            const sema::TypeRef* vTy = iniTy->genericArgs[1];
            Disposal d{it->second, nullptr};
            d.drainedEntry = true;
            // fix #9050 (F1): classify the RESOLVED key (§14.1); see
            // lowerDictDrainFor's decode, which mints the string at K = string.
            const sema::TypeRef* kCls = resolveTypeParamRef(kTy);
            d.drainedEntryKeyIsString =
                kCls->kind == sema::TypeRef::Kind::Primitive &&
                kCls->primitive == sema::PrimitiveType::String;
            // Build LLVM types for field GEPs (K and V*).
            d.drainedEntryKeyType = lowerTypeRef(kTy);
            d.drainedEntryValType = lowerTypeRef(vTy);  // ptr for class
            // Value disposer thunk (for owning class V). elementPolicyFor
            // returns the vtable-based thunk when V is a user class; null
            // for builtins (use emitDisposeAndReclaim directly in emitDisposals).
            d.drainedEntryValDisposer =
                elementPolicyFor(vTy, /*owning=*/true).disposerThunk;
            disposeStack_.back().push_back(d);
            return;
        }
    }
    // #1185 / stdlib §3.1: a `using var` bound to a StringBuilder. The builder is
    // a bz_array_t* of string parts and OWNS a +1 per part (Append/ctor retain or
    // transfer it). Its value is the array pointer itself (a heap-pointer builtin
    // with no user TypeSymbol, so classOfLocal returns null below and every other
    // special case misses it — without this it leaked the whole parts array).
    // Disposal reuses the borrowing-Array<string> path: bz_array_free with the
    // string-element release thunk, which bz_string_release's each part (null-/
    // sentinel-safe) and frees the backing array. Mutators that flatten-and-reset
    // (Insert/Remove/Replace) release the old parts themselves (bz_sb_reset_to).
    {
        // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
        // (astNode-less, head in `importedName`) must match the same arm.
        auto isSbName = [](const sema::TypeRef* rt) {
            return rt && rt->kind == sema::TypeRef::Kind::Named &&
                   !rt->declaration && rt->headName() == "StringBuilder";
        };
        bool isSB = false;
        if (ld->type) isSB = isSbName(ctx_.resolvedType(*ld->type));
        if (!isSB && ld->initializer) {
            if (auto* ne = dynamic_cast<const ast::NewExpr*>(
                    ld->initializer.get()))
                isSB = newExprBuiltinHead(ne) == "StringBuilder";
            if (!isSB) isSB = isSbName(ctx_.exprType(*ld->initializer));
        }
        if (isSB) {
            Disposal d{it->second, nullptr};
            d.collection = true;
            d.collectionElemDisposer = stringElementReleaseThunk();
            disposeStack_.back().push_back(d);
            return;
        }
    }

    const sema::TypeSymbol* cls = classOfLocal(ld);
    if (cls && disposerFns_.find(cls) != disposerFns_.end()) {
        Disposal d{it->second, cls};
        // fix #10068 (§28.7 / §8.6 / §28.9, v0.361): a class-initialized local
        // DECLARED `Object` / an interface may hold a §8.6 box or a `string`
        // by scope end (`o := 5`); its discharge discriminates at run time
        // and leaves a value the box / string arm owns to that arm.
        d.objectSlotDispose = ownedClassLocalSlotIsObjectTyped(ld);
        disposeStack_.back().push_back(d);
        return;
    }
    // fix #10100 (§28.3 *Adoption*, §28.7, v0.361): an `Object`/INTERFACE-
    // typed local the ownership pass armed for the affine auto-drop
    // (`autoDropAtScopeEnd`) whose INITIALIZER was not a class instance
    // (`var o: Object? := 3;` — a §8.6 box, an enum, a record, a `string`, or
    // `null`). It ADOPTS the owned state of a later `o := new Foo(k);`
    // (§28.3 *Adoption*), so at scope end it holds an instance it owns.
    //
    // The arm above missed it: `classOfLocal` returns null — the DECLARED type
    // is `Object`, a primitive, and the initializer is not a `new` — so no
    // scope-end discharge was registered and the ADOPTED instance leaked at
    // every scope end.
    //
    // The discharge runs through the run-time DISCRIMINATOR
    // (`objectSlotDispose`): a class instance is disposed and reclaimed, a
    // §8.6 box or a `string` is left to its own rule (§28.9) — the same
    // protocol the class-initialised `Object?` twin above uses. The
    // `autoDropAtScopeEnd` gate keeps the arm to the affine auto-drop: a
    // `using var` local has its own rules and reaches the arms below.
    // // per §28.3, §28.7, §8.6, §28.9, v0.361, #10100
    if (ld->autoDropAtScopeEnd && ownedClassLocalSlotIsObjectTyped(ld)) {
        Disposal d{it->second, nullptr};
        d.objectSlotDispose = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // #405 / §28.10 / §31.1: a `using var` whose type is a BUILTIN exception
    // (e.g. `using var e := new InvalidOperationException("x");`). Built-in
    // exceptions have no user TypeSymbol, so classOfLocal returns null and the
    // branch above misses them; they are nevertheless ordinary owned heap class
    // instances and must be disposed + reclaimed at scope end. Dispose
    // dynamically through the object's own vtable (slot 2 = no-op bz$exDispose;
    // the 16-byte block is reclaimed, the runtime-managed message string is
    // not). The value is never an in-flight exception here: a `using var` forbids
    // the move that a `throw` would require (§28.10), so this slot and the
    // exception-machinery free can never alias (no double-free).
    if (usingVarOwnsBuiltinException(ld)) {
        Disposal d{it->second, nullptr};
        d.dynamicDispose = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // #383 / §28.8.1: `using var u := move x.f;` — the using var now owns the
    // moved-out class object and discharges it at scope end (dynamically; the
    // concrete class is the field's runtime type).
    // Both arms that read the slot as an object pointer ask the slot too: an
    // inferred type may be a reference where the slot holds a value.
    const auto cell = cellVars_.find(it->second);
    const bool slotIsPointer =
        (cell != cellVars_.end() ? cell->second : it->second->getAllocatedType())
            ->isPointerTy();
    if (slotIsPointer && usingVarIsMovedClassObject(ld)) {
        Disposal d{it->second, nullptr};
        d.dynamicDispose = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // #990 / §4.5 / §14.2: `using var _ := item` where `item` is the loop var of
    // a `for var item in coll.Drain()` over an owning sequence collection whose
    // element type is an unresolved generic class type parameter `T`.  In the
    // generic TEMPLATE body classOfLocal cannot resolve T to a concrete class, so
    // the static-disposal branch above missed it; dispose the drained class
    // element dynamically through its own vtable (exactly once).  Concrete
    // (non-generic) drains resolved to a class above and never reach here.
    if (usingVarIsDrainedOwningElement(ld)) {
        Disposal d{it->second, nullptr};
        d.dynamicDispose = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // #383 / §28: a `using var` owning a class/interface object whose concrete
    // class classOfLocal does not capture — an interface-typed slot, or a call
    // returning `owned T` (NOT a borrow return, per §28.10). Dispose via the
    // object's own vtable.
    if (usingVarOwnsClassObjectDynamically(ld)) {
        Disposal d{it->second, nullptr};
        d.dynamicDispose = true;
        disposeStack_.back().push_back(d);
        return;
    }
    // fix #4328 (§28.3 / §28.2 / §28.12, v0.298): a `using var` / `await using var`
    // whose declared-type or initializer-type head is one of the BUILT-IN
    // INTERFACE HEADS `IDisposable` / `IAsyncDisposable` (declaration-less
    // Named refs, in `kBuiltinInterfaceHeads` since fix #4326 — that fix
    // deliberately keeps them out of the vtable-less set, so the §28.10
    // disposal-registration predicates above miss this population by
    // construction). The runtime value is always a vtable-bearing user
    // class instance per §8.1 (every class implicitly implements
    // `IDisposable`; a class may explicitly implement `IAsyncDisposable`,
    // stdlib §2.10), and the explicit-Dispose chain already confirms
    // vtable-slot-2 = Dispose + reclaim is the right IR for it. Mirror
    // `usingVarOwnsClassObjectDynamically`'s shape: register
    // `d.dynamicDispose = true`, which `emitDisposals` lowers to vtable
    // slot 2 + reclaim. For `await using var d: IAsyncDisposable := move r`
    // this is the sync-fallback half of §28.12 — same trade #2739 records
    // for the iterator-format / builtin-collection await-using twins and
    // the same #3470 records for any class that lost its DisposeAsync
    // resolution; the compiler does not yet mint an awaited-DisposeAsync
    // state machine for this head, so vtable Dispose is the defined
    // degraded behavior.
    //
    // Why a NEW arm rather than widening `usingVarOwnsClassObjectDynamically`:
    // that predicate's `isClassOrInterfaceRef` explicitly
    // requires `rt->declaration`, and the #2921/#4326 vtable-classification
    // derivation forces the subtraction in the OTHER direction — adding
    // these names to a "class-like" check would also widen the explicit-
    // Dispose classification and risk silently treating them as vtable-
    // less. Keeping the gate local to the `using var` site preserves the
    // shape every other arm above already uses for a slot one this scope
    // owns: dispose dynamically through the runtime vtable.
    {
        std::string_view dh;
        const sema::TypeRef* dlt = ld->type
            ? ctx_.resolvedType(*ld->type) : nullptr;
        if (dlt && dlt->kind == sema::TypeRef::Kind::Named &&
            !dlt->declaration && dlt->astNode && dlt->astNode->name &&
            !dlt->astNode->name->parts.empty())
            dh = dlt->headName();
        if (dh.empty() && ld->initializer) {
            const sema::TypeRef* initTR = ctx_.exprType(*ld->initializer);
            if (initTR && initTR->kind == sema::TypeRef::Kind::Named &&
                !initTR->declaration && initTR->astNode && initTR->astNode->name &&
                !initTR->astNode->name->parts.empty())
                dh = initTR->headName();
        }
        if (dh == "IDisposable" || dh == "IAsyncDisposable") {
            Disposal d{it->second, nullptr};
            d.dynamicDispose = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }

    // fix #5437 (§28.9 / §28.2 / §8.1 / §8.7, v0.314): a holder of a
    // `new Object()` INSTANCE. `Object` is a trivial-dispose class — §8.1
    // declares no destructor and no fields, §3.4 makes it a class, and §28.9's
    // trivial-dispose definition ("no destructor, no `owned` fields of
    // non-trivial-dispose type, no owning-inline-array fields, trivial-dispose
    // base") is met clause by clause (it has no base at all). §28.9 then says
    // the compiler "inserts a free … at that holder's release point", and
    // stdlib §1 says the same. Nothing exempts `Object`: §28.9's
    // runtime-managed list is exactly `string`, `Type`, boxed value types, and
    // function values (§22.8 separately bars an `owned` `Type` FIELD, and
    // `Type` tokens are interned per type, which is a different case from a
    // user allocation of an ordinary class).
    //
    // WHY NO ARM CLAIMED IT. `Object` is a `sema::PrimitiveType`
    // (TypeResolution.cpp maps the name to `PrimitiveType::Object`), so EVERY
    // arm above missed it for the same reason: `classOfLocal` returns a symbol
    // only for `Kind::Named`, `usingVarOwnsClassObjectDynamically`'s
    // `isClassOrInterfaceRef` requires `rt->declaration` on a Named, and
    // `usingVarBuiltinHeadName`/`builtinTypeName` answer only for Named. The
    // #2992 end-of-chain guard below did not fire either — its predicate is
    // `common::isVtableLessBuiltinClassName`, and `Object` is neither
    // vtable-less (it carries `bvt$Object`) nor a named head. So the holder
    // registered NOTHING and the instance was freed by nobody: MEASURED 8 bytes
    // per allocation, in every spelling (plain `var`, `using var`, typed or
    // inferred), against a `new Empty()` control that was freed correctly — an
    // equally trivial-dispose USER class, which is what makes the gap specific
    // to `Object` rather than to trivial-dispose.
    //
    // WHY A NEW Disposal FLAG, NOT `dynamicDispose`. The `dynamicDispose` arm
    // emits `emitDisposeAndReclaim`, which reclaims UNCONDITIONALLY. An
    // `Object`-typed slot does not necessarily hold an `Object` instance: §5.1
    // makes `any type to Object` an implicit reference conversion, value types
    // by BOXING (§8.6), and MEASURED `var o: Object := 42;` allocates a 24-byte
    // box — as does a later `o = 42;` into an `Object`-typed slot. Boxes are
    // runtime-managed (§28.9) and are reclaimed by their own rule; freeing one
    // here would be a soundness regression, strictly worse than the leak. So
    // `objectReclaim` reclaims under a RUNTIME vtable-identity test instead —
    // see the arm in emitDisposals for why the test is runtime rather than
    // static.
    //
    // Placement: after every arm above, so each of those keeps its shape. It
    // cannot double-register with them — each arm returns, and this one is
    // reached only when all of them declined.
    {
        // Read the EFFECTIVE type: the declared type, else the initializer's.
        // `using var o := new Object()` declares no type and infers `Object`,
        // and an inferred local must reach the same release point as a typed
        // one — the two spellings differ by the annotation alone.
        const sema::TypeRef* objTy = nullptr;
        if (ld->type) objTy = ctx_.resolvedType(*ld->type);
        if (!objTy && ld->initializer)
            objTy = ctx_.exprType(*ld->initializer);
        if (slotIsPointer && objTy && objTy->kind == sema::TypeRef::Kind::Primitive &&
            objTy->primitive == sema::PrimitiveType::Object) {
            Disposal d{it->second, nullptr};
            d.objectReclaim = true;
            disposeStack_.back().push_back(d);
            return;
        }
    }

    // fix #2992 (§28.3 / §28.9, v0.240): END-OF-CHAIN GUARD. Every arm above
    // tried and none claimed this `using var` local. If the local's type is a
    // built-in CLASS that owns heap (a vtable-less builtin that is NOT a value
    // type), the chain has a HOLE — a built-in that owns heap but no arm
    // releases it. Pre-#2992 this fell through in SILENCE (no release, no
    // diagnostic) — the structural defect behind #2921 (Random) and #2973
    // (Atomic), found twice. The guard makes the NEXT omission loud rather than
    // the next leak silent: an `internal:` note, the codebase's degrade-site
    // convention (#2434/#2491), not a hard error (a bounded leak is recoverable;
    // aborting the compile is not — the same trade recorded on #2874/#2823).
    //
    // The population is BROADER than the §28.10 vacuity lint's disposable table
    // (common::isDisposableBuiltinHeadName, 41 names): the lint's table is
    // narrower by design (#2695 deliberately excluded the borrowing collections
    // so the lint fires on a bound-then-pinned alias whose `const` remedy
    // compiles). The guard uses the DERIVED predicate
    // common::isVtableLessBuiltinClassName (all reserved built-in classes minus
    // interface heads) and subtracts the known VALUE types (which carry no
    // disposal obligation, §28.9). The subtraction fails SAFE: a new value type
    // forgotten here triggers a false `internal:` note (a bounded alarm), never
    // a silent leak — the same trade isVtableLessBuiltinClassName itself makes.
    // per §28.3 / §28.9, fix #2992
    //
    // fix #3449 (v0.283): REACHABLE FROM `await using` TOO. Until #3449 the
    // `ld->isAwaitUsing` branch above always returned, so for that spelling
    // this guard — and every residual built-in arm between it and the branch —
    // was dead code, and the guard could not do the one job it exists for. The
    // head resolution below is now `usingVarBuiltinHeadName`, the SAME call the
    // branch's fall-through test makes, so the two cannot disagree about which
    // declarations reach here.
    {
        const sema::TypeRef* headTy = nullptr;
        std::string_view headName = usingVarBuiltinHeadName(ld, &headTy);
        if (!headName.empty() &&
            common::isVtableLessBuiltinClassName(headName)) {
            // Exclude value types — they carry no disposal obligation (§28.9).
            // Path A: builtinClassSym sets isValueBuiltin (DateTime, TimeSpan,
            // Guid, CancellationToken, Range, DateOnly, TimeOnly).
            if (headTy && headTy->declaration &&
                headTy->declaration->isValueBuiltin)
                return;
            // Path B: declaration-less value builtins — check the head name.
            // A small, stable set (the §2.5 / §9.8 / §32.7 value types). These
            // never own heap; a `using var` of one is vacuous (the §28.10 lint
            // fires, not this guard).
            if (headName == "Guid" || headName == "DateTime" ||
                headName == "TimeSpan" || headName == "DateOnly" ||
                headName == "TimeOnly" || headName == "Range" ||
                headName == "CancellationToken" || headName == "JsonOptions" ||
                headName == "IntPtr" || headName == "UIntPtr" ||
                headName == "ArraySpan" || headName == "ReadOnlyArraySpan" ||
                headName == "Span" || headName == "ReadOnlySpan" ||
                headName == "ReadOnlyStringSpan" ||
                headName == "ExceptionInfo" || headName == "LinkedListNode")
                return;
            ctx_.diagnostics().report(
                Severity::Warning, ld->span.begin,
                std::string("internal: `") +
                    (ld->isAwaitUsing ? "await using var" : "using var") +
                    "` of disposable built-in `" + std::string(headName) +
                    "` has no disposal arm — the value leaks at scope end "
                    "(§28.3 / §28.9); this is a compiler bug — #2992");
        }
    }
}


bool Emitter::isBuiltinOwnedTransferCall(const ast::CallExpr& call) {
    // #1414 stage 4 phase A: the codegen-side consumer of the shared ownership-
    // facts core. The builtin owned-TRANSFER expression-shape classification
    // (#1349/#642) now lives in common::isBuiltinOwnedTransferCall; behaviour is
    // byte-identical to the pre-extraction predicate.
    return common::isBuiltinOwnedTransferCall(call, ctx_);
}


const sema::TypeSymbol* Emitter::unwindOwnedLocalClass(const ast::LocalDecl* ld) {
    // §28.3: a plain `var` owned local eligible for exception-unwind disposal.
    // Restrict to a definitely-owned, definitely-assigned class/interface object
    // so the unwind disposal (dynamic dispatch) is always valid:
    //   (a) initializer is `new ClassType(...)`  — owned, class, assigned; or
    //   (b) initializer is a call returning `owned T` (T class/interface).
    // Collections/dicts/subscriptions are excluded (they free via their own
    // runtime calls, not class dispatch, and are not the §28.3 leak findings);
    // a borrow initializer (no `owned`) carries no disposal obligation; an
    // uninitialized/null/value-typed local has nothing to dispose.
    if (!ld->initializer) {
        // fix #4329 (§28.3 / §28.7, v0.298): a NO-INITIALIZER plain local
        // (`var x: Res;`) that BECOMES owned via reassignment over a silently-
        // poisoned join (`if cond then x := new Res(5); end;` — `joinInto`'s
        // O4 catch-all poisons, preserving `obligationOrigin`; the reassignment
        // overwrites the state) needs both the exception-unwind disposal (this
        // function) AND `disposeDisplacedOwnedClassLocal`'s drop-on-overwrite
        // to fire. Without this guard the early `!ld->initializer` return would
        // skip the becomesOwnedViaReassign block below and the prior Owned
        // value's allocation would leak — measured on r18-c4 base `f99d7c4`,
        // `--sanitize=address` × 50 iterations: 800 B / 50 allocations.
        // BORROW-INIT locals are still excluded (the ownership pass's setter
        // at handleAssignment guards against them, and the borrow-init path
        // never reaches here); the setter is also restricted to the
        // O4-poisoned-with-obligation case, so a no-init local that reaches
        // Owned on BOTH branches (the `own_join.owned_on_both_branches_
        // carries_obligation` test's case) keeps the existing K3.14
        // scope-end auto-drop behavior unchanged — the setter only fires on
        // the explicit Poisoned-with-obligation shape.
        if (ld->becomesOwnedViaReassign) {
            const sema::TypeSymbol* cls = classOfLocal(ld);
            if (cls && cls->kind == ast::TypeDeclKind::Class &&
                disposerFns_.find(cls) != disposerFns_.end())
                return cls;
            if (cls && cls->kind == ast::TypeDeclKind::Interface)
                return reinterpret_cast<const sema::TypeSymbol*>(1);
            if (ld->type) {
                const sema::TypeRef* rt = ctx_.resolvedType(*ld->type);
                const sema::TypeRef* rrt = resolveTypeParamRef(rt);
                if (isClassOrInterfaceRef(rt) || isClassOrInterfaceRef(rrt))
                    return reinterpret_cast<const sema::TypeSymbol*>(1);
            }
        }
        return nullptr;
    }
    if (collectionTypeOfLocal(ld) || dictTypeOfLocal(ld) ||
        linkedListTypeOfLocal(ld)) return nullptr;
    // stdlib §6.7 / §30.5: Task / Task<T> — disposed via bz_task_free, not
    // class vtable dispatch. Exclude from the owned-class unwind path.
    if (taskTypeOfLocal(ld)) return nullptr;
    if (ld->type && isSubscriptionType(ctx_.resolvedType(*ld->type)))
        return nullptr;
    if (isSubscriptionExpr(*ld->initializer)) return nullptr;
    // (a-1) §17.15 (v0.216, #2098): a plain `var x := (var w := E; BODY);` —
    // a binding-ATOM initializer classifies by its peeled BODY (§28.3
    // producers row: the atom's classification is the body's,
    // transparently; common::peelBindAtomToBody is the shared peel). An
    // owned-class body (`new C(w)`, an `owned`-returning call, an owned
    // arm-meet) makes x an ordinary owned local needing the §28.3
    // unwind/reclaim coverage; a borrow body carries no obligation and
    // returns null. The atom's INTERNAL clause disposals are lowerBindExpr's
    // own scope and are independent of this statement-level classification.
    // One whose body is null says nothing of what the local holds later.
    if (auto* bxInit =
            dynamic_cast<const ast::BindExpr*>(ld->initializer.get());
        bxInit && !ld->becomesOwnedViaReassign) {
        const ast::Expr* atomBody = common::peelBindAtomToBody(bxInit);
        if (!atomBody) return nullptr;
        bool bodyOwned = isFreshOwnedClassProducer(atomBody);
        if (!bodyOwned &&
            (dynamic_cast<const ast::ConditionalExpr*>(atomBody) ||
             dynamic_cast<const ast::CaseExpr*>(atomBody)))
            bodyOwned = common::conditionalCaseArmMeetIsOwned(
                *atomBody, ctx_,
                [this](const sema::TypeRef* t) { return resolveTypeParamRef(t); });
        if (!bodyOwned) return nullptr;
        const sema::TypeRef* initTy = ctx_.exprType(*atomBody);
        if (isClassOrInterfaceRef(initTy) ||
            isClassOrInterfaceRef(resolveTypeParamRef(initTy))) {
            if (initTy && initTy->kind == sema::TypeRef::Kind::Named &&
                initTy->declaration &&
                initTy->declaration->kind == ast::TypeDeclKind::Class &&
                disposerFns_.find(initTy->declaration) != disposerFns_.end())
                return initTy->declaration;
            return reinterpret_cast<const sema::TypeSymbol*>(1);
        }
        return nullptr;
    }
    // (a0) §28.3 arm-meet (v0.184, #1661): a plain `var x := new T() if c else
    // Make();` (owned-meet if/case). The initializer is neither a NewExpr nor a
    // call, so (a)/(b) below miss it — the owned value was never reclaimed on an
    // explicit `x.Dispose()` (the destructor ran, the block leaked — the LSan
    // finding) nor disposed on an exception unwind. Recognize the owned-meet via
    // the SAME shared predicate the ownership pass (producerState) consults and
    // route it through the dynamic dispose+reclaim, exactly like an owned `new`/
    // call result — exactly one arm runs, so disposal is exactly-once. A
    // borrowed-meet (predicate false) carries no obligation and a mixed set is
    // rejected in sema, so neither registers here. // per §28.3
    if ((dynamic_cast<const ast::ConditionalExpr*>(ld->initializer.get()) ||
         dynamic_cast<const ast::CaseExpr*>(ld->initializer.get())) &&
        common::conditionalCaseArmMeetIsOwned(
            *ld->initializer, ctx_,
            [this](const sema::TypeRef* t) { return resolveTypeParamRef(t); })) {
        const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
        if (isClassOrInterfaceRef(initTy) ||
            isClassOrInterfaceRef(resolveTypeParamRef(initTy))) {
            if (initTy && initTy->kind == sema::TypeRef::Kind::Named &&
                initTy->declaration &&
                initTy->declaration->kind == ast::TypeDeclKind::Class)
                return initTy->declaration;
            return reinterpret_cast<const sema::TypeSymbol*>(1);
        }
        return nullptr;
    }
    // (a-move) §28.8.1 / §28.11 (#2119): a plain `var x := move coll[i]` — the
    // slot-TAKE form on an OWNING collection (`OwningArray<C>` / the value of an
    // `OwningDictionary<K,C>`, and the owning-Span / inline-owned-array element
    // slots that share lowerMoveFromCollectionSlot). The moved-out element is a
    // class/interface object the binding now SOLELY owns; the move NULLS the
    // source slot, so the collection's scope-end cascade skips it (no double-
    // free). The initializer is a UnaryExpr("move", IndexExpr), matched by
    // NEITHER (a) NewExpr NOR (b) CallExpr below — so it fell through to null:
    // an explicit `x.Dispose()` only DISPATCHED the destructor
    // (explicitDisposeOwnedReceiverSlot returned null) and never RECLAIMED the
    // block, and registerUnwindOwnedLocal registered no exception-edge disposal
    // — the element's storage LEAKED though its destructor ran (the #2119
    // finding; the `Pop*`/`Drain()` take-out forms reclaim via case (b3)
    // isBuiltinOwnedTransferCall and are already clean). The ownership pass
    // ALREADY classifies this Owned (producerState's generic `move <class/
    // interface>` rule), so recognizing the same shape here restores parity: the
    // explicit-dispose reclaim+null and the §28.3 unwind disposal both fire,
    // exactly-once. Dispatch is dynamic (vtable slot 2), so the concrete class is
    // returned only when it carries a disposer (for the disposerFns_ lookup);
    // otherwise a sentinel drives dynamic dispatch. A value-typed / Shared / Weak
    // element yields no class/interface result and falls through to null — its
    // reclaim is a different runtime path (bz_shared_release / value copy), not
    // this class-vtable dispatch. The affine AUTO-DROP variant (no explicit
    // discharge, ld->autoDropAtScopeEnd) is unaffected — it routes through the
    // TYPE-keyed registerUsingDisposal and was already leak-free. // per §28.11
    // A local that the ownership pass holds as a borrow leaves the value in the field.
    if (fieldTakenAsBorrow(ld->initializer.get(), ctx_)) return nullptr;
    // §38.4 (v0.387) #11126: a local that takes an owned field's value owns it too,
    // also as `(move h.F)!` or `move h.F!`.
    if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(
            peelForInSourceBang(ld->initializer.get()))) {
        if (ue->op == "move" && ue->operand &&
            (dynamic_cast<const ast::IndexExpr*>(ue->operand.get()) ||
             dynamic_cast<const ast::MemberAccessExpr*>(
                 peelForInSourceBang(ue->operand.get())))) {
            const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
            if (isClassOrInterfaceRef(initTy) ||
                isClassOrInterfaceRef(resolveTypeParamRef(initTy))) {
                if (initTy && initTy->kind == sema::TypeRef::Kind::Named &&
                    initTy->declaration &&
                    initTy->declaration->kind == ast::TypeDeclKind::Class &&
                    disposerFns_.find(initTy->declaration) != disposerFns_.end())
                    return initTy->declaration;
                return reinterpret_cast<const sema::TypeSymbol*>(1);
            }
        }
        // fix #3968 (§28.3 / §28.11 / §28.8.1, v0.295): a plain
        // `var y := move x;` — the SOURCE is a plain identifier (a plain owned
        // local, NOT a collection index slot as in (a-move) above), and y now
        // SOLELY owns the value. Sema's ownership pass ALREADY classifies `y`
        // Owned on this shape (Ownership.cpp's `move <class/interface>`
        // generic rule — the same rule that admits the move at all), so the
        // §28.3 dispose obligation is on `y`'s slot, not on `x`'s. Without
        // this arm, `unwindOwnedLocalClass(ld)` returned null: an explicit
        // `y.Dispose()` then fell out of explicitDisposeOwnedReceiverSlot's
        // slot-reclaim arm (none of `isUsing` / (a)/(a-move) / out-owned /
        // etc. matched) AND out of `isFreshOwnedClassProducer(y)` (y is an
        // IdentifierExpr, not a NewExpr/CallExpr), landing on the bare
        // `emitDynamicDispose(recv)` path — the destructor ran, but the heap
        // block was NEVER reclaimed (the #3968 finding: 7984 B / 499
        // allocations at 500 iterations, byte-identical before and after
        // #3950). The scope-end auto-drop path was unaffected: it routes
        // through `registerUsingDisposal` keyed on the TYPE and reclaimed
        // correctly, which is precisely why the leak surfaced only on the
        // explicit-Dispose arm and stayed invisible to one-shot LSan.
        //
        // Mirror (a-move)'s structure exactly: classify the result as a class/
        // interface, return the concrete class symbol when its disposer is
        // known (so `disposerFns_` finds it in `emitDisposals`), else a
        // sentinel that drives dynamic dispatch. Sema rejects `move` of a
        // borrowing/non-owned source (`b` is not allowed to be `move`d unless
        // it is itself an owned slot), so the source-side ownership test is
        // already done upstream and we don't need to re-verify it here. The
        // affine AUTO-DROP variant (no explicit discharge,
        // ld->autoDropAtScopeEnd) is unaffected — that path is keyed on the
        // TYPE through registerUsingDisposal and was already leak-free
        // (which is exactly why explicit Dispose leaked while the loop body
        // itself, with no explicit Dispose, was clean). // per §28.3, §28.11
        if (ue->op == "move" && ue->operand &&
            dynamic_cast<const ast::IdentifierExpr*>(ue->operand.get())) {
            const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
            if (isClassOrInterfaceRef(initTy) ||
                isClassOrInterfaceRef(resolveTypeParamRef(initTy))) {
                if (initTy && initTy->kind == sema::TypeRef::Kind::Named &&
                    initTy->declaration &&
                    initTy->declaration->kind == ast::TypeDeclKind::Class &&
                    disposerFns_.find(initTy->declaration) != disposerFns_.end())
                    return initTy->declaration;
                return reinterpret_cast<const sema::TypeSymbol*>(1);
            }
        }
    }
    // (a) `new ClassType(...)` — an owned class instance.
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
        const sema::TypeSymbol* cls = classOfLocal(ld);
        if (cls && cls->kind == ast::TypeDeclKind::Class &&
            disposerFns_.find(cls) != disposerFns_.end())
            return cls;
        // #1024 / §28.3 / §28.5: an INTERFACE-typed local initialized with a
        // concrete `new C(...)` — `var f: IThing := new Factory()`. classOfLocal
        // short-circuits on the declared type and returns the INTERFACE symbol
        // (kind != Class), so the concrete class above is missed and this local
        // fell through to the unwind path's no-op AND the explicit-dispose reclaim
        // gate (explicitDisposeOwnedReceiverSlot). An explicit `f.Dispose()` then
        // ran the destructor via vtable but never RECLAIMED the block (a normal-
        // path leak — the concrete-typed `var f := new Factory(); f.Dispose()`
        // does reclaim, so this was an interface/concrete parity gap). Scope-end
        // disposal is correct on its own (autoDropAtScopeEnd routes through
        // registerUsingDisposal). Recover the concrete class from the NewExpr so
        // the explicit-dispose reclaim+null and the §28.3 unwind disposal both
        // fire; dispatch through emitDisposeAndReclaim is dynamic regardless, so
        // returning the concrete class (with a disposer) is sufficient.
        if (ne->type) {
            if (auto* rt = ctx_.resolvedType(*ne->type)) {
                if (rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
                    rt->declaration->kind == ast::TypeDeclKind::Class &&
                    disposerFns_.find(rt->declaration) != disposerFns_.end())
                    return rt->declaration;
            }
        }
        return nullptr;
    }
    // (a2) #1018 / #911 / §25: a user-defined binary operator whose `operator OP`
    // returns `owned T` — `var r := a + b`. The initializer is a BinaryExpr (not a
    // NewExpr or CallExpr), so (a)/(b) miss it: the operator-result block was
    // neither reclaimed on an explicit `r.Dispose()` (the #1018 leak — this slot
    // never reached explicitDisposeOwnedReceiverSlot's reclaim) nor disposed on an
    // exception unwind. Sema attaches the operator MethodSymbol to the BinaryExpr;
    // OperatorDecl::returnOwned is the authority that the operator owns its result.
    // Recognize it here so the operator result behaves exactly like a `new`/owned-
    // call result for both the explicit-dispose reclaim+null and the §28.3 unwind
    // disposal — mirroring usingVarOwnsClassObjectDynamically (b0b). The normal-
    // path affine auto-drop (#965, ld->autoDropAtScopeEnd) is unaffected: it routes
    // through registerUsingDisposal, and a local that is explicitly discharged is
    // NOT flagged autoDropAtScopeEnd, so the unwind-only registration added here
    // does not double with it (the `else if`/`else` in lowerLocalDecl is exclusive).
    if (auto* be = dynamic_cast<const ast::BinaryExpr*>(ld->initializer.get())) {
        if (auto* ms = dynamic_cast<sema::MethodSymbol*>(
                ctx_.exprSymbol(*ld->initializer))) {
            // fix #3189 (family M2 of umbrella #3152): both-sources marker
            // read; `ms->isOperator` is the both-sources spelling of the old
            // `dynamic_cast<ast::OperatorDecl*>(ms->decl) != nullptr`, so the
            // gate stays exactly as narrow. An IMPORTED operator's `decl` is
            // null, so this arm never fired cross-module and the owned
            // operator result was neither unwind-disposed nor reclaimed on an
            // explicit `r.Dispose()`.
            const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
            if (ms->isOperator && sema::methodReturnsOwned(*ms, ctx_) &&
                (isClassOrInterfaceRef(initTy) ||
                 isClassOrInterfaceRef(resolveTypeParamRef(initTy)))) {
                if (initTy && initTy->kind == sema::TypeRef::Kind::Named &&
                    initTy->declaration &&
                    initTy->declaration->kind == ast::TypeDeclKind::Class)
                    return initTy->declaration;
                return reinterpret_cast<const sema::TypeSymbol*>(1);
            }
        }
        // #1029 / §28.3: built-in `??` (NullCoalescing) with a fresh owned-class
        // RHS — mirrors the producerState counterpart in Ownership.cpp. Needed for
        // the unwind-only disposal path (everDischarged > 0 → autoDropAtScopeEnd
        // false → registerUnwindOwnedLocal called here). The disposal is dynamic
        // (vtable) and null-guarded; the concrete class is returned when available
        // so the disposerFns_ gate (emitDisposals) finds it; otherwise a sentinel
        // triggers dynamic dispatch. // per §28.3
        if (be->op == "??" && be->right &&
            isFreshOwnedClassProducer(be->right.get())) {
            const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
            if (isClassOrInterfaceRef(initTy)) {
                if (initTy->kind == sema::TypeRef::Kind::Named &&
                    initTy->declaration &&
                    initTy->declaration->kind == ast::TypeDeclKind::Class)
                    return initTy->declaration;
                return reinterpret_cast<const sema::TypeSymbol*>(1);
            }
        }
        return nullptr;
    }
    // (b) a call returning `owned T` (class/interface). Dispatch is dynamic, so
    // the concrete class is not needed — return a sentinel non-null class when
    // the static type is a class with a disposer, else rely on dynamic dispatch.
    if (auto* call = dynamic_cast<const ast::CallExpr*>(ld->initializer.get())) {
        if (call->callee) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(
                ctx_.exprSymbol(*call->callee));
            if (ms) {
                // SEAM-ACCESSOR: local-path cast; the imported case is
                // handled via sema::methodReturnsOwned two lines below
                // (per #3189); `md` itself is only used later for a
                // LOCAL-only concern (documented there). #3152
                auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
                // §28.10 / #707: for imported methods ms->decl is null (the
                // ModuleLoader attaches no AST MethodDecl); the owned-return
                // flag lives in SemaContext::importedReturnOwned_, consulted
                // when the AST decl is absent — but ONLY when it is true (a
                // borrow return must NOT be disposed).
                //
                // fix #3189 (family M2 of umbrella #3152): that hand-rolled
                // disjunction is now `sema::methodReturnsOwned`, byte-for-byte
                // the same decision on this path. It was one of only three
                // copies that HAD the fallback, against a dozen that did not —
                // drift #6 of the audit is literally this expression present at
                // `:14918` and absent at its sibling 40 lines above. `md` stays
                // live below for the #1499 static-factory body scan, which
                // genuinely needs the AST node.
                bool isOwned = sema::methodReturnsOwned(*ms, ctx_);
                // §11.8 / §28.7 (#1425 sub-item 3): `total := T.Zero()` /
                // `T.Method()` through a static-interface constraint has a
                // BARE-type-parameter static return (`declaration == nullptr`
                // at the unsubstituted AST level — sema type-checks the
                // generic body once, so `ctx_.exprType` never resolves T).
                // `isClassOrInterfaceRef` alone therefore always reads false
                // for a T-typed producer even though this specialized body
                // (buildSpecializedMethodFn) is compiling a genuine class/
                // interface instantiation — the sibling classifiers below
                // ((a2) BinaryExpr operator, (a0) arm-meet, (a-1) bind-atom)
                // already resolve the bare param through the ACTIVE
                // substitution (resolveTypeParamRef / subst_.semaTypes())
                // before testing isClassOrInterfaceRef; this CallExpr branch
                // was the one shape missing that fallback, so a bare-T
                // `owned T` call result (`T.Zero()`, `T.Member()`) never
                // registered as an owned plain local — its drop-on-overwrite
                // disposal (disposeDisplacedOwnedClassLocal, §28.7) silently
                // no-op'd on every reassignment, leaking the displaced value
                // (confirmed under ASan/LSan: the spec's own §11.8 `Sum<T>`
                // accumulator leaks T.Zero()'s result plus every displaced
                // intermediate `total + x`). Spec §11.8 "Dispatch through the
                // type parameter" (v0.228) is explicit that at a class/
                // interface substitution `total` "is an owned local" whose
                // "reassignment disposes the displaced previous total by
                // drop-on-overwrite (§28.7)" — this restores that.
                const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
                if (isOwned && (isClassOrInterfaceRef(initTy) ||
                                isClassOrInterfaceRef(
                                    resolveTypeParamRef(initTy)))) {
                    // Use the resolved class when available (for the disposer
                    // map); dispatch is dynamic in emitDisposals regardless.
                    if (initTy && initTy->kind == sema::TypeRef::Kind::Named &&
                        initTy->declaration &&
                        initTy->declaration->kind == ast::TypeDeclKind::Class)
                        return initTy->declaration;
                    // Interface return, or a bare-T return resolved only
                    // through the active substitution: dynamic dispatch with
                    // a null cls.
                    return reinterpret_cast<const sema::TypeSymbol*>(1);
                }
                // (b2u) §28.3 "Factory methods and sourceless returns" /
                // Appendix C.3 (fix #1499): an unannotated STATIC method whose
                // EVERY return is a fresh owned producer is treated as OWNED by
                // the caller — mirrors the sema producerState classification
                // and the usingVarOwnsClassObjectDynamically (b2u) mirror below.
                // Covers the exception-unwind edge for a plain `var` bound to
                // such a call and discharged on only SOME paths. A borrow-
                // returning static method (`Get() => _shared`) fails the
                // every-return-fresh check and is NOT disposed (§28.10).
                if (md && !isOwned) {
                    const sema::TypeRef* initTy =
                        ctx_.exprType(*ld->initializer);
                    if (common::staticFactoryReturnsFreshOwned(
                            *md, initTy, ctx_,
                            [this](const sema::TypeRef* t) {
                                return resolveTypeParamRef(t);
                            })) {
                        if (initTy &&
                            initTy->kind == sema::TypeRef::Kind::Named &&
                            initTy->declaration &&
                            initTy->declaration->kind ==
                                ast::TypeDeclKind::Class)
                            return initTy->declaration;
                        return reinterpret_cast<const sema::TypeSymbol*>(1);
                    }
                }
            }
            // (b3) #1349 / #642 / §28.3 / §28.11: builtin owned-TRANSFER calls
            // (Pop/Dequeue on owning stacks/queues, PopLast/PopFirst/PopAt/
            // PopValue, T.Deserialize, TakeCurrent on owning enumerators) have
            // no MethodSymbol, so (b) above missed them: a plain
            // `var x := s.Pop()` was neither reclaimed by an explicit
            // `x.Dispose()` (destructor dispatched, block leaked — found by the
            // #1349 merge-gate ASan probe) nor disposed on an exception unwind,
            // and §28.7 drop-on-overwrite skipped it. Mirrors the using-var
            // allowlist (usingVarOwnsClassObjectDynamically b2).
            if (!ms && isBuiltinOwnedTransferCall(*call)) {
                const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
                // #2349 / stdlib §2.15 (v0.360): the `ParseOwned<T>` facade
                // body binds `var v := T.Deserialize(d);` (`where T: class`),
                // whose sema type is the bare parameter. Read it through the
                // active substitution, as the using-var twin
                // (usingVarOwnsClassObjectDynamically) already does, so the
                // instantiation's class result is an owned local — disposed
                // on the exhaustion fault's unwind. Restricted to the factory:
                // the owning-collection removals keep their reading.
                // // per §2.15, §28.3, §14.2
                if (auto* cma = dynamic_cast<const ast::MemberAccessExpr*>(
                        call->callee.get());
                    cma && cma->member == "Deserialize")
                    initTy = resolveTypeParamRef(initTy);
                if (isClassOrInterfaceRef(initTy)) {
                    if (initTy->kind == sema::TypeRef::Kind::Named &&
                        initTy->declaration &&
                        initTy->declaration->kind == ast::TypeDeclKind::Class)
                        return initTy->declaration;
                    return reinterpret_cast<const sema::TypeSymbol*>(1);
                }
            }
            // (b1f) #9139 / §27.1 / §28.3 announcement-table row 1 / §28.7:
            // the callee may be a FUNCTION-TYPED VALUE — a local, a field, or
            // another call's result — whose declared return slot carries
            // `owned` (`h: () -> owned W; var w := h();`). §28.3's
            // announcement table row 1 ("`owned T` over a non-mint-announcing
            // type") reads "Instance, extension, function-value invocation:
            // Owned", so the invocation produces an OWNED value and `w` is an
            // owned local — the same verdict the ownership pass reaches (its
            // `producerState` reads the callee's function type's
            // `funcReturnOwned` flag, #1290 / §27.1), so the ownership side
            // already treats the local's reassignment as a COVERED
            // drop-on-overwrite (`localDropOnOverwriteCovered`).
            //
            // Codegen missed it: (b) above keys on a MethodSymbol callee, so a
            // function-value callee fell through to null — and (b) is the gate
            // `disposeDisplacedOwnedClassLocal` reads for the §28.7
            // drop-on-overwrite, so the displaced value was never disposed and
            // leaked (the scope-end disposal covers the FINAL value only).
            // MEASURED on r30-c1 @ e97a8efbc (`bezelc --sanitize=address`, 200
            // iterations): `var w := h(); w := new W();` left 3200 B in 200
            // allocations leaked and ran the destructor 200 times instead of
            // 400, while the byte-identical DIRECT-CALL twin (`var w :=
            // C.Get();`, a method returning `owned W`) was clean.
            //
            // The fact is the callee's function type's `funcReturnOwned` flag —
            // the SAME flag the ownership pass's `producerState` reads (#1290)
            // and the using-var classifier's (b1f) arm reads — so the three
            // sides cannot drift. The `!ms` gate keeps the arm to the spelling
            // this arm is about (a callee that is NOT a method): the method
            // path (b) above already owns the method-call twin, and a builtin
            // owned-transfer call is (b3) above. A value-typed owned return
            // has no heap disposal obligation and stays unregistered (the
            // class/interface test). // per §27.1, §28.3, §28.7, v0.359
            if (!ms) {
                if (const sema::TypeRef* cty = ctx_.exprType(*call->callee)) {
                    if (cty->kind == sema::TypeRef::Kind::Function &&
                        cty->funcReturnOwned) {
                        const sema::TypeRef* initTy =
                            ctx_.exprType(*ld->initializer);
                        if (isClassOrInterfaceRef(initTy) ||
                            isClassOrInterfaceRef(resolveTypeParamRef(initTy))) {
                            if (initTy &&
                                initTy->kind == sema::TypeRef::Kind::Named &&
                                initTy->declaration &&
                                initTy->declaration->kind ==
                                    ast::TypeDeclKind::Class)
                                return initTy->declaration;
                            return reinterpret_cast<const sema::TypeSymbol*>(1);
                        }
                    }
                }
            }
        }
    }
    // §28.7 / §28.3 (#1625): a null-INITIALIZED plain local (`var x: T? := null;`)
    // that BECOMES owned via reassignment is an owned class/interface local for
    // disposal purposes, even though its initializer (`null`) is not itself an
    // owned producer. The ownership pass sets becomesOwnedViaReassign ONLY for a
    // null-initialized local (handleAssignment) on its first Owned reassignment.
    // The restriction is load-bearing: a BORROW-initialized local must NOT be
    // classified as owned here — disposeDisplacedOwnedClassLocal would otherwise
    // dispose the displaced BORROW on the first owned assignment (a double-free;
    // the exclusion that helper documents) — and a no-initializer local returns
    // null at the top of this function (the `!ld->initializer` gate). A null-
    // initialized slot starts null, so treating it as owned for drop-on-overwrite
    // (§28.7) and scope-end/unwind disposal (§28.3) is sound: the disposal is
    // dynamic (vtable) and null-guarded, so a slot still null or moved-from at
    // the dispose site disposes nothing. The state-match rule (§28.3) guarantees
    // such a local is never reassigned a borrow. Recover the class from the
    // declared type (a nullable `T?` resolves to T with nullable=true).
    // Collections/wrappers/tasks/subscriptions were excluded above.
    if (ld->becomesOwnedViaReassign) {
        const sema::TypeSymbol* cls = classOfLocal(ld);
        if (cls && cls->kind == ast::TypeDeclKind::Class &&
            disposerFns_.find(cls) != disposerFns_.end())
            return cls;
        // An INTERFACE-typed nullable local (`var x: IThing? := null;
        // x := new C();`): classOfLocal returns the interface symbol (no
        // disposerFns_ entry), but the concrete object behind it has a vtable,
        // so dispose dynamically. Mirrors the interface handling in the `new`
        // branch above and usingVarOwnsClassObjectDynamically (a).
        if (cls && cls->kind == ast::TypeDeclKind::Interface)
            return reinterpret_cast<const sema::TypeSymbol*>(1);
        // A declared class/interface type whose declaration did not resolve
        // (a generic type parameter under the active substitution): resolve
        // through subst_.semaTypes(), else dispose dynamically when the
        // declared type is recognisably a class/interface.
        if (const sema::TypeRef* const rt = ld->type ? ctx_.resolvedType(*ld->type)
                                                     : ctx_.exprType(*ld->initializer)) {
            const sema::TypeRef* rrt = resolveTypeParamRef(rt);
            if (isClassOrInterfaceRef(rt) || isClassOrInterfaceRef(rrt))
                return reinterpret_cast<const sema::TypeSymbol*>(1);
        }
    }
    // §28.3 / §28.10 (v0.180, #1962): a plain `var y := owned x;` — the binding-
    // position transfer marker. The initializer is a bare IdentifierExpr (the
    // named owned source), so the (a)/(b)/(a2) shape checks above miss it, exactly
    // as they miss `var y := move x;`. When the binding is discharged on some path
    // (so the ownership pass did NOT flag autoDropAtScopeEnd and the auto-drop
    // registerUsingDisposal is not used) it must still be disposed on the
    // exception-unwind edge that PRECEDES the discharge — otherwise the moved-in
    // value leaks on a throw. The source `x` is left moved-from (marked ineligible
    // by UnwindIneligibleWalker, which walks `var y := x` as a consume of x), so
    // `y` is the sole owner: an unwindOnly dynamic dispose here is exactly-once.
    // Recover the class from the initializer's inferred type (the source's type);
    // dispatch is dynamic (vtable) and null-guarded regardless. // per §28.3 v0.180
    if (ld->initializerHasOwnedMarker &&
        dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get())) {
        const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
        const sema::TypeRef* rInit = resolveTypeParamRef(initTy);
        if (isClassOrInterfaceRef(initTy) || isClassOrInterfaceRef(rInit)) {
            if (initTy && initTy->kind == sema::TypeRef::Kind::Named &&
                initTy->declaration &&
                initTy->declaration->kind == ast::TypeDeclKind::Class &&
                disposerFns_.find(initTy->declaration) != disposerFns_.end())
                return initTy->declaration;
            return reinterpret_cast<const sema::TypeSymbol*>(1);
        }
    }
    return nullptr;
}


// fix #7480 / §28.10 *`using var` initialized from a borrow* (v0.350): "When
// the right-hand side of a `using var` declaration is a borrow rather than an
// owned value (… an indexer access, a field read, …) the `using var` does
// **not** assume a disposal obligation … at scope end, no `Dispose()` is
// called, because the value is not owned by this scope." The ownership pass
// records that verdict as `usingVarSourceIsBorrow` (its field-read arm,
// MethodOwnership::usingVarInitIsRecognizedBorrow). The move-only local
// registrations below bypass the using / unwind chain that reads the flag, so
// they must read it themselves: `using var x := h.F;` over an owning choice or
// an owning inline array field is a pin, and disposing `x`'s slots as well as
// `h`'s own field teardown freed the payload twice. Keyed on the storage-read
// shape too, because the flag is also set over a bare read of a move-only
// LOCAL, which §28.10 says adopts ("an unmarked read of a **move-only value**
// binding moves instead and is an owned right-hand side") and so must keep
// its disposal. The plain `var x := h.F;` twin carries no flag and is not
// changed here (open spec-question issue #7612). // per §28.10, §28.12, v0.350
//
// fix #7688 (§28.10 / §17.8 / §7.5, v0.350): every SPELLING of that storage
// read is the same pin, so the shape test reads what the spelling denotes,
// not its outermost node: the `!` spelling `h.G!` ("classified by its position
// exactly as the bare read", §17.8), the `?.` spelling `h?.F`, a property read
// `h.P` (a getter lends: "a property or indexer getter may not return a
// freshly-produced owned value", §28.6 — no move-only type is mint-announcing,
// and the ownership pass's flag is the authority on the getter, #2137 /
// #6404), and a meet whose every value arm is such a read (`(if c then h.F
// else h2.F)`, an expression `case`, `??`; `null` / `throw` arms absorb, K7.5)
// — "the `using var` is a borrow-pin of the union of sources". Each of them
// disposed the payload at the pin's scope end and again at the holder's
// teardown (a heap-use-after-free). A bare identifier still counts only when
// it resolves to a FIELD or a PROPERTY (the implicit-`this` read), never to a
// local or parameter.
static bool usingVarMoveOnlyStorageReadShape(const ast::Expr* e,
                                             sema::SemaContext& ctx,
                                             bool& sawRead) {
    e = peelForInSourceBang(e);
    if (!e) return false;
    if (dynamic_cast<const ast::NullLiteralExpr*>(e) ||
        dynamic_cast<const ast::ThrowExpr*>(e))
        return true;  // absorbing arm (K7.5)
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e))
        return usingVarMoveOnlyStorageReadShape(c->thenValue.get(), ctx,
                                                sawRead) &&
               usingVarMoveOnlyStorageReadShape(c->elseValue.get(), ctx,
                                                sawRead);
    if (auto* be = dynamic_cast<const ast::BinaryExpr*>(e)) {
        if (be->op != "??") return false;
        return usingVarMoveOnlyStorageReadShape(be->left.get(), ctx,
                                                sawRead) &&
               usingVarMoveOnlyStorageReadShape(be->right.get(), ctx,
                                                sawRead);
    }
    if (auto* cs = dynamic_cast<const ast::CaseExpr*>(e)) {
        for (const auto& arm : cs->arms) {
            if (arm.bodyKind != ast::CaseArmBodyKind::Expression ||
                !arm.exprBody ||
                !usingVarMoveOnlyStorageReadShape(arm.exprBody.get(), ctx,
                                                  sawRead))
                return false;
        }
        return true;
    }
    if (!dynamic_cast<const ast::MemberAccessExpr*>(e) &&
        !dynamic_cast<const ast::NullCondMemberExpr*>(e) &&
        !dynamic_cast<const ast::IdentifierExpr*>(e))
        return false;
    sema::Symbol* sym = ctx.exprSymbol(*e);
    bool read = dynamic_cast<sema::FieldSymbol*>(sym) != nullptr;
    if (auto* ps = dynamic_cast<sema::PropertySymbol*>(sym))
        read = !ps->isIndexer;
    if (read) sawRead = true;
    return read;
}

static bool usingVarPinsMoveOnlyFieldRead(const ast::LocalDecl* ld,
                                          sema::SemaContext& ctx) {
    if (!ld->isUsing || !ld->usingVarSourceIsBorrow || !ld->initializer)
        return false;
    bool sawRead = false;
    return usingVarMoveOnlyStorageReadShape(ld->initializer.get(), ctx,
                                            sawRead) &&
           sawRead;
}

bool Emitter::registerInlineOwnedArrayDisposal(const ast::LocalDecl* ld) {
    // §15.3 / §15.1.1 (#747): a move-only OWNING inline-array local
    // ([N owned]T? / [N owned]T) auto-disposes its non-null slots at scope end.
    const sema::TypeRef* rt =
        ld->type ? ctx_.resolvedType(*ld->type)
                 : (ld->initializer ? ctx_.exprType(*ld->initializer) : nullptr);
    if (!rt || rt->kind != sema::TypeRef::Kind::InlineArray || !rt->arrayOwned)
        return false;  // not a move-only owning inline array — caller continues.
    // From here it IS a move-only owning inline array: handle it (return true)
    // so the using/task/unwind chain is bypassed (§28.10: `using var`
    // has no disposal effect on a move-only array; the auto-dispose below runs
    // regardless). Whether we actually register disposal depends on transfer.
    if (emittingDisposerBody_) return true;
    // §28.10 (v0.350, issue #7480): a `using var` pin over a field read owns
    // no slots — the field's holder disposes them. // per §28.10
    // Nor does a plain `var` over one (§15.3, v0.377). #11477
    if (ld->bindsStorageRead || usingVarPinsMoveOnlyFieldRead(ld, ctx_))
        return true;
    // Only register when the transfer analysis covers the current body; a
    // lambda/thunk body lowered mid-function inherits a stale set, so skip
    // (a safe leak, never a double-free).
    if (currentFn_ != moveOnlyArrayTransferredFn_) return true;
    // Transferred out of the local somewhere → the receiver / callee owns the
    // slots; disposing here would double-free. Skip (the conservative default).
    if (moveOnlyArrayTransferred_.count(static_cast<const void*>(ld))) return true;
    if (disposeStack_.empty()) return true;
    auto it = locals_.find(ld);
    if (it == locals_.end() || !it->second) return true;
    llvm::AllocaInst* slot = it->second;
    auto* arrTy = llvm::dyn_cast<llvm::ArrayType>(slot->getAllocatedType());
    if (!arrTy) return true;  // defensive: a non-aggregate alloca → skip.
    Disposal d{slot, nullptr};
    d.inlineOwnedArray = true;
    d.inlineSlotCount = static_cast<unsigned>(arrTy->getNumElements());
    disposeStack_.back().push_back(d);
    handOverInlineElements(ld->initializer.get());  // #11478
    return true;
}


bool Emitter::registerOwningChoiceDisposal(const ast::LocalDecl* ld) {
    // §35.4 (v0.200, #2045 stage 3): an OWNING-classified choice local.
    // The classifier (#2045 stage 1) walks every case's payload fields —
    // an `owned` marker or a move-only value-typed payload decides Owning.
    // For an owning choice, the active-case disposal (§35.4 "Disposal is
    // defined by the active case") emits a switch on the runtime tag and
    // disposes the active case's owned payloads in payload declaration
    // order. This is the SAME disposal a `using var` triggers — the flag
    // makes the disposal run regardless of the local-decl flavor, so
    // `var o: Outcome := …;` (must-use warning path) and
    // `using var o: Outcome := …;` (auto-dispose path) both reach it.
    //
    // Why bypass the using/task/unwind chain: a plain `var x: Class := new C();`
    // is NOT auto-disposed at scope end on the normal exit (sema enforces a
    // must-reach-discharge rule, §28.3). But owning choices are VALUE-typed,
    // not reference-typed — there is no separate `owned x: Outcome`; the
    // value lives on the stack as the choice struct. The active-case disposal
    // is the SOLE disposal site for the slot's owned payloads; routing through
    // `classOfLocal` (null for choice) or `unwindOwnedLocalClass` (also null
    // for choice — not a class/interface ref) would miss it entirely.
    const sema::TypeRef* rt =
        ld->type ? ctx_.resolvedType(*ld->type)
                 : (ld->initializer ? ctx_.exprType(*ld->initializer) : nullptr);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration) {
        return false;
    }
    // Resolve via the active generic substitution so a generic choice at a
    // concrete instantiation resolves to its specialized fields — the same
    // path choiceStruct walks.
    rt = resolveTypeParamRef(rt);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration) {
        return false;
    }
    if (rt->declaration->kind != ast::TypeDeclKind::Choice) {
        return false;
    }
    // Re-classify under the (possibly specialized) substitution. Per §3.6 rule 2
    // + §35.4: classification is per-instantiation, with the `owned` marker's
    // meaning fixed by §28.1's per-instantiation erasure. The classifier returns
    // std::nullopt for non-choice types — we just guarded that.
    auto verdict = common::classifyChoiceType(rt, ctx_);
    if (!verdict || *verdict != common::ChoiceClassification::Owning) {
        return false;  // value-like / borrow-bearing — no per-tag switch needed
    }
    if (disposeStack_.empty()) return true;
    if (emittingDisposerBody_) return true;  // class disposer walks fields directly
    // §28.10 (v0.350, issue #7480): a `using var` pin over a field read owns
    // no payload — the field's holder disposes it. // per §28.10
    // Nor does a plain `var` over one (§15.3, v0.377). #11477
    if (ld->bindsStorageRead || usingVarPinsMoveOnlyFieldRead(ld, ctx_))
        return true;
    auto it = locals_.find(ld);
    if (it == locals_.end() || !it->second) return true;
    Disposal d{it->second, nullptr};
    d.owningChoice = true;
    d.owningChoiceTy = rt->declaration;
    d.owningChoiceRef = rt;  // instantiated (genericArgs) — for §28.1 per-field
                             // erasure + specialized-struct substitution (#2047)
    disposeStack_.back().push_back(d);
    return true;
}


// fix #6170 step 2 (§28.9 / §35.4, v0.338): is `ldNode` a value-like choice
// local initialized by a plain COPY of a named local or parameter
// (`var b := a;`)? Such a local, when armed, retains the whole value at bind.
//
// fix #7316 / §28.10 (v0.344): the `using var` SPELLING of that same copy
// (`using var b := a;`) IS the same copy, and the `v.isUsing` refusal this
// predicate used to carry is GONE. The spelling decides the DISPOSAL
// OBLIGATION (§28.10: "`using var` accepts a value-type or runtime-managed
// right-hand side. For ordinary value types and runtime-managed types, the
// disposal at scope end is a no-op (these types do not require disposal per
// §28.9), and the only effect is the reassignability restriction" — spec
// §28.10); it does NOT decide whether the value is copied. A
// value type is copied on assignment (§3.6), so `b` holds an INDEPENDENT copy
// of the choice value and must own its own reference to the runtime-managed
// payload string (§28.9) — exactly as its plain-`var` twin does. The two
// spellings must therefore have the SAME RUNTIME LIFETIME, which is what the
// refusal broke: the `using var` copy was never a candidate, never armed, and
// so never released the payload's reference at scope end (the leak #7316
// reports).
//
// THE ADMISSION OF A SPELLING IS THE CALLER'S, AND IT IS DECIDED UPSTREAM OF
// THIS PREDICATE — so `await using var` stays refused either way:
//   - `valueLikeChoiceLocalMintsStringPayload`'s `allowUsingVar` gate refuses
//     the `await using var` spelling (§28.12 owns that spelling, #7306)
//     BEFORE it reaches the copy branch below;
//   - the retain-at-bind site (armValueLikeChoiceStrRelease) gates on the
//     ARMED set, and the `await using var` spelling is never in it, because
//     the candidate scan excludes it from the `using var` choice arm.
bool Emitter::valueLikeChoiceLocalIsCopy(const ast::Node* ldNode) const {
    LocalDeclInitView v = localDeclInitView(ldNode);
    if (!v.init) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(v.init);
    if (!id || id->name == "this" || id->name == "base") return false;
    sema::Symbol* sym = ctx_.exprSymbol(*id);
    return dynamic_cast<sema::LocalSymbol*>(sym) ||
           dynamic_cast<sema::ParameterSymbol*>(sym);
}


const sema::TypeRef* Emitter::valueLikeChoiceLocalMintsStringPayload(
        const ast::Node* ldNode,
        std::vector<const ast::Expr*>* retainedArgs,
        bool allowUsingVar) const {
            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    // fix #2115 / §28.9 / §35.4: classify a `var` choice local for scope-end
    // managed-payload release. The value-like choice struct is a value-typed
    // stack slot; a +1 producer string stored into a case payload
    // (`Msg.Note("he" + "llo")`) is held by NO other owner — the §35.3
    // construction path stores the pointer raw, with no retain tracking — so it
    // leaks unless the scope-end auto-dispose releases the active case's string
    // slot. This helper recognizes the shape that makes a scope-end release
    // SOUND: the slot provably owns +1 on the active case's strings (every
    // string payload arg is a +1 producer or a sentinel literal, or — fix
    // #6170 — a borrow the construction lowering retains for this local), so a
    // single release balances the +1. The escape walk (collectStringReleaseEligible,
    // via StringEscapeWalker) is the SECOND gate — performed by the caller — so
    // a copied/returned/captured/case-matched local is never armed (its value
    // may alias into a longer-lived owner; a scope-end release would dangle or
    // double-free). Returns the instantiated choice TypeRef when eligible, null
    // otherwise. // per §28.9 (string refcount discipline), §35.4 v0.226.
    // fix #3416 (§21.1 / §28.9 / §35.4, v0.283): read the declaration through
    // the shared `localDeclInitView`, so a §21.1 runtime `const` binding
    // (ast::LocalConstDecl) is classified exactly as its `var` twin is. An
    // all-null view (any other node kind) answers "not a candidate" through the
    // `!v.init` test — the same answer the old `!ld` test gave.
    LocalDeclInitView v = localDeclInitView(ldNode);
    if (!v.init) return nullptr;
    // fix #7305 / §28.10 (v0.344): the `using var` SPELLING of a value-like
    // choice local. §28.10 (spec §28.10) says of a value-typed
    // right-hand side that "the disposal at scope end is a no-op (these types
    // do not require disposal per §28.9), and the only effect is the
    // reassignability restriction" — so the `using var` spelling must have the
    // SAME RUNTIME LIFETIME as the plain-`var` spelling, which owns the
    // construction's +1 payload and releases it at scope end. The plain-`var`
    // twin is classified here and the `using var` twin was not: the
    // `v.isUsing` term here refused it, so a `using var` value-like choice
    // local was never a candidate and never got a scope-end release — the
    // payload leaked. `allowUsingVar` (the caller's opt-in) admits that
    // spelling; `await using var` stays refused EITHER WAY, because the async
    // disposal machinery owns that spelling (#7306).
    // A §21.1 `const` local never reaches the `isAwaitUsing` test below: it is
    // not a `using` binding at all (§21.1 - a `const` binding never takes a
    // disposal obligation; §28.10 - `using var` is that spelling), so the
    // refusal has nothing to refuse for it. The `using`/`await using` spelling
    // is admitted by the parser only on a `var` binding (see Parser_Stmts.cpp).
    // See the LOCALDECL-ONLY marker at the cast.
    if (v.isUsing) {
        if (!allowUsingVar) return nullptr;
        // fix #7374 / §28.12 (v0.345): the `await using var` SPELLING is
        // ADMITTED here, like its `using var` twin.
        //
        // §28.12 (v0.345): "`await using var` takes §28.10's admission
        // unchanged ... Over an owned right-hand side with no `DisposeAsync` to
        // await - a value-type, runtime-managed or move-only right-hand side
        // ... scope exit takes the synchronous disposal (or the no-op) and
        // likewise awaits nothing." A VALUE-LIKE CHOICE is a value type
        // (§35.4), so its scope exit is the NO-OP — and §28.10's no-op "is the
        // reassignability restriction" and NOTHING ELSE, so the awaited
        // spelling's RUNTIME LIFETIME is the plain-`var` twin's. §28.12 also
        // says the awaited spelling "takes §28.10's admission UNCHANGED" —
        // the admission and the runtime lifetime together.
        //
        // The refusal this replaces (`isAwaitUsing` -> null, #7306) was the
        // AWAIT-SPELLING copy path's twin of #7316's `v.isUsing` refusal: it
        // kept the `await using var` copy of a value-like choice local out of
        // the armed set, so the copy took no reference at bind and, because
        // it took no reference, the escape walk's `choiceOwnerAliases`
        // relaxation did not fire for it — so the SOURCE was classified as
        // escaping and dropped from the armed set too. The SOURCE's +1 was
        // then never discharged: the leak.
        //
        // MEASURED on this tree's base (e4a55c95), bezelc --sanitize=address
        // (LSan), 101 iterations:
        //
        //   var a := Msg.Note("a" + "b"); await using var b := a;
        //     -> 3535 byte(s) leaked in 202 allocation(s)
        //
        // and the relocation table for that shape is 1x release / 0x retain:
        // the copy is never ARMED, so the source's +1 is never discharged.
        //
        // THE AWAIT SPELLING IS NOT THE ASYNC DISPOSAL MACHINERY'S ANY MORE.
        // A value-typed right-hand side has no class, so §28.12 gives its
        // scope exit the no-op — the async machinery claims no value-typed or
        // runtime-managed right-hand side at all (the same correction #7322
        // made for the runtime-managed `await using var` producer). What
        // remains is the RUNTIME'S OWN REFERENCE, which is not a disposal
        // obligation and never was: §28.9's exemption is from MANUAL
        // disposal.
        //
        // The `uld` local is now unused, so the LOCALDECL-ONLY cast is gone
        // with it — the `await using var` spelling is reached here through the
        // SAME `v.isUsing` gate as the `using var` spelling, and a §21.1
        // `const` local still reports isUsing FALSE through the shared
        // `Emitter::localDeclInitView` (a runtime `const` is an
        // `ast::LocalConstDecl`, which has no `isUsing` member at all).
    }
    // Resolve the choice type (the declared annotation wins; else the
    // initializer's inferred type), through the active substitution so a
    // generic choice at a concrete instantiation resolves to its specialized
    // cases — the same path registerOwningChoiceDisposal walks.
    const sema::TypeRef* rt =
        v.type ? ctx_.resolvedType(*v.type) : ctx_.exprType(*v.init);
    rt = resolveTypeParamRef(rt);
    // narrow #11170 (§14.1, §35.4, v0.377): a local of a generic body is an
    // owner at the instantiation being lowered. `G<U>` over `U = string` is
    // `G<string>` there and takes its path; read as written, its payload was
    // no `string`, and the local neither retained nor released it.
    rt = types_->substitute(rt, subst_.semaTypes());
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration) {
        return nullptr;
    }
    if (rt->declaration->kind != ast::TypeDeclKind::Choice) return nullptr;
    // fix #6170 step 2 (§6.6 / §35.4, v0.338): a `P?` local's slot is the
    // nullable wrapper `{ i8, P }`, not the choice struct the active-case
    // walk reads, so it is never an owner here.
    if (rt->nullable) return nullptr;
    auto verdict = common::classifyChoiceType(rt, ctx_);
    if (!verdict || *verdict != common::ChoiceClassification::ValueLike) {
        return nullptr;  // owning (handled by registerOwningChoiceDisposal) /
                         // borrow-bearing — no string release here.
    }
    // The choice's TypeDecl — needed for §28.1 / #2047 per-instantiation
    // payload-type substitution. A generic choice payload declared as the bare
    // type-parameter `T` (`Result<int, E>.Error(...)`) must be looked up in
    // the instantiation's `genericArgs` (the substituted TypeRef `rt`), not in
    // the parameter-declared raw type (which still reads as the bare `T`
    // Named-with-null-declaration TypeRef). Without the substitution the
    // generic `Error("x" + "y")` payload is classified non-string (the bare
    // `E` doesn't have `kind==Primitive && primitive==String`), so the +1
    // producer it carries is never registered for release — the leak #2115
    // ships with a generic gap.
    //
    // fix #3150 / #3144 (family F9 of #3152): this line WAS
    //
    //     dynamic_cast<const ast::TypeDecl*>(rt->declaration)
    //
    // — a cast of a `sema::TypeSymbol*` to an unrelated `ast::TypeDecl*`, which
    // yields null ALWAYS, for local types too (its own comment claimed it was
    // "the same `choiceDecl` cast the owning-choice emit uses", and the two
    // sibling sites spell it `choiceTy->decl`, which is a different expression).
    // So the #2115 generic-payload substitution below has never once executed.
    // `substitutedChoicePayloadType` now takes the SYMBOL, which is both the
    // correct value here and the one an imported choice also has.
    const sema::TypeSymbol* choiceDecl = rt->declaration;
    // The initializer must be a choice-case construction. A value flowing from
    // any other source (a call returning a choice, a field/param read) is
    // conservatively rejected: the payload's ownership cannot be proved at this
    // analysis level, so release is unsafe (the value may be a borrow).
    // fix #6170 step 2 (§28.9 / §35.4, v0.338): two more initializer shapes
    // make the slot an owner. A COPY from a named local or parameter
    // (`var b := a;`) is retained whole at bind (armValueLikeChoiceStrRelease)
    // when the local is armed, and a payload-free case (`P.No`) holds no
    // string; either may later be reassigned, which retains the new value and
    // releases the old (lowerValueLikeChoiceLocalReassign).
    if (valueLikeChoiceLocalIsCopy(ldNode)) return rt;
    // fix #6170 step 3: a read of a value-like choice field that owns its
    // strings is retained whole as it is lowered (lowerExpr), so the local
    // owns its own references.
    if (valueLikeChoiceFieldBindReads_.count(v.init)) return rt;
    if (auto* cc0 = dynamic_cast<sema::ChoiceCaseSymbol*>(
            ctx_.exprSymbol(*v.init));
        cc0 && cc0->caseDecl && cc0->caseDecl->payload.empty() &&
        !dynamic_cast<const ast::CallExpr*>(v.init))
        return rt;
    auto* call = dynamic_cast<const ast::CallExpr*>(v.init);
    if (!call || !call->callee) return nullptr;
    auto* cc = dynamic_cast<sema::ChoiceCaseSymbol*>(
        ctx_.exprSymbol(*call->callee));
    if (!cc || !cc->caseDecl) return nullptr;
    // Walk the constructed case's payload fields in declaration order. A
    // string-typed field's call argument must be a +1 producer (concat /
    // interpolation / range-slice / ToString-mint) or a string literal (a
    // sentinel global — bz_string_release is a no-op on it); any BORROW string
    // arg disqualifies the local (releasing the slot would release a string the
    // local does not own). At least one string payload must be a +1 producer —
    // otherwise there is no leak to fix and registering a release is pointless
    // (a literal-only payload is all sentinels). Non-string fields are ignored
    // (the active-case release walk only touches string-typed payload slots).
    bool anyProducer = false;
    // fix #6170 (§28.9 / §35.3 / §35.4, v0.338): a BORROW string arg (a local,
    // parameter or field read) no longer disqualifies the local. The §35.3
    // construction lowering RETAINS each such arg when the local is armed
    // (`valueLikeChoiceCtorRetainedArgs`), so the slot owns +1 on it exactly
    // as it owns a producer's +1 — the plain-string owner model (§28.9: every
    // owner holds its own reference). Positional args only: the retain and
    // this walk both index payload fields by argument position, which a §22.5
    // named-arg reorder would break.
    bool allPositional = true;
    for (const auto& a : call->args)
        if (!a.name.empty()) { allPositional = false; break; }
    std::vector<const ast::Expr*> borrowArgs;
    for (std::size_t i = 0; i < cc->caseDecl->payload.size(); ++i) {
        const ast::Param& pf = cc->caseDecl->payload[i];
        if (!pf.type) continue;
        // fix #2115 (generic-choice payload substitution): `pf.type` is the
        // PARAMETER-DECLARED type, which for a generic choice payload is the
        // bare type-parameter TypeRef — not the concrete instantiated type.
        // Resolve through the instantiation's genericArgs so a generic
        // `Result<int, E>.Error(e)` at `E = string` classifies as the string
        // payload and the +1 producer is recognized. A non-generic payload
        // (no substitution needed) returns the resolved declared type
        // unchanged — the existing behavior.
        const sema::TypeRef* ft = common::substitutedChoicePayloadType(
            pf, choiceDecl, rt, ctx_);
        // narrow #11170 (§14.1, v0.377): a payload still typed by a bare type
        // parameter. This walk can run before the instantiation is in place;
        // the construction is lowered under it. So the argument is recorded
        // here, and the construction decides there whether the payload is a
        // `string` and whether the argument is a borrow (§35.3 lowering).
        if (isBareTypeParamRef(ft)) {
            if (allPositional && i < call->args.size() && call->args[i].value)
                borrowArgs.push_back(call->args[i].value.get());
            continue;
        }
        if (!ft || ft->kind != sema::TypeRef::Kind::Primitive ||
            ft->primitive != sema::PrimitiveType::String) {
            continue;  // non-string payload field — irrelevant to this walk
        }
        // This payload field is string-typed. Its call argument (positional,
        // same index — sema binds the case payload like a parameter list, §35.3)
        // must be a +1 producer or a literal.
        const ast::Expr* arg =
            (i < call->args.size() && call->args[i].value)
                ? call->args[i].value.get()
                : nullptr;
        if (!arg) return nullptr;  // under-bound — defensive (sema rejects)
        bool isProducer = isPlusOneStringProducer(arg);
        bool isLiteral =
            dynamic_cast<const ast::StringLiteralExpr*>(arg) ||
            dynamic_cast<const ast::VerbatimStringExpr*>(arg);
        if (!isProducer && !isLiteral) {
            if (!allPositional) return nullptr;  // borrow arg, unmappable
            borrowArgs.push_back(arg);  // fix #6170: retained at construction
            continue;
        }
        if (isProducer) anyProducer = true;
    }
    // fix #6170 step 2: a literal-only payload is armed too (its release is a
    // no-op on the sentinel), because the local may be reassigned or copied
    // into, and only an armed local owns what it is given.
    (void)anyProducer;
    if (retainedArgs) *retainedArgs = std::move(borrowArgs);
    return rt;  // eligible — the slot owns +1 on the active case's strings.
}


void Emitter::registerUnwindOwnedLocal(const ast::LocalDecl* ld) {
    // §28.3: a plain `var` owned local is auto-disposed when an
    // exception unwinds out of its scope (an `unwindOnly` Disposal — normal exit
    // skips it). Only register the conservative eligible subset (see
    // unwindOwnedLocalClass + unwindIneligible_) so the unwind disposal can
    // never double-dispose a value that was moved out / disposed / reassigned on
    // the way to the throw.
    if (disposeStack_.empty()) return;
    // Only register when the ineligible analysis covers the current body — see
    // unwindIneligibleFn_ (skips lambda/thunk bodies whose moves/disposes were
    // not analyzed, to avoid a double-dispose).
    if (currentFn_ != unwindIneligibleFn_) return;
    if (unwindIneligible_.count(static_cast<const void*>(ld))) return;
    const sema::TypeSymbol* cls = unwindOwnedLocalClass(ld);
    // fix-forward #8137 (§30.3 / §28.3, v0.355): the SECOND owned-local form
    // this registration must admit — the §30.3 owned `Result` READ of an
    // `OwningTask` ("reading it on a completed task in an owned-consuming
    // position transfers ownership of the result to the reader exactly as
    // `await` does"). The ownership pass classifies `var c := t.Result` OWNED
    // through the shared fact's CLASSIFICATION form
    // (`common::owningTaskResultReadClassifiesOwned`, `producerState`), so it
    // ACCEPTS a later `TakeO(move c)` — and a local discharged on SOME path is
    // not `autoDropAtScopeEnd`, so this unwind-only registration is its ONLY
    // exception-edge disposal. But `unwindOwnedLocalClass` classifies by the
    // INITIALIZER FORM (`new C()` / an `owned`-returning call / `move` / a
    // bind atom / an arm-meet / `??`) and has no arm for the `Result` read,
    // so nothing was registered and the transferred object LEAKED on every
    // throw between the read and the move: MEASURED on the unit's tip
    // (`--sanitize=address`, 100 iterations, every other one throwing) 50
    // allocations / 800 bytes, the class's live counter at 50, while the
    // `new`-initialised twin is clean. Programs the base REJECTED ("a borrow
    // cannot be passed where an `owned` value is required") had become
    // leaking accepts — an inversion of §28.3's "every owned value is
    // disposed exactly once on every path".
    //
    // Read the SAME classification form the ownership pass and the §28.7
    // drop-on-overwrite gate (`disposeDisplacedOwnedClassLocal`) read, so the
    // three cannot drift (the #1414 "one fact, one home" rule); the form has
    // no resolver, so a GENERIC body's bare-`T` read stays a borrow on every
    // side (the gap recorded on #8137). The `Disposal` below carries no
    // class, so dispatch is DYNAMIC exactly as for the interface / bare-T
    // arms of `unwindOwnedLocalClass`; the reload is null-guarded, and every
    // discharge the walker leaves ELIGIBLE nulls the slot (`TakeO(move c)`
    // through `transferredOwnedArgSlots`, `c.Dispose()` through the
    // ownership-stamped `disposeReclaimsReassignedBorrow` reclaim), so a
    // value moved out or disposed before the throw is skipped — the
    // `eligible => nulled` invariant the walker is licensed by.
    //
    // The arm lives HERE and not in `unwindOwnedLocalClass`: that
    // classifier's other callers (the iterator / async frame-keyed disposals
    // in LlvmBackend_Iterators.cpp and LlvmBackend_Async.cpp, the explicit-
    // dispose slot reclaim in LlvmBackend_Calls2.cpp) were not measured with
    // the `Result` form, and this registration is the one site the leak was
    // measured at. // per §30.3, §28.3, §28.7, v0.355, #8137
    const bool ownsTransferredResult =
        !cls && ld->initializer &&
        common::owningTaskResultReadClassifiesOwned(ld->initializer.get(),
                                                    ctx_);
    // fix #10087 (§28.3 *Adoption*, v0.361): an `Object`/interface local
    // whose initializer was not a class instance but which ADOPTS an owned
    // instance from a later store (`var o: Object? := 3; o := new Foo(k);`)
    // owes the adopted instance's disposal on the unwind path too. Admitted
    // only when every value the slot can hold is either that owned instance
    // or one the run-time discriminator leaves alone (see
    // adoptedObjectUnwindOk_), so the discharge never frees a loan. The
    // `objectSlotDispose` arm below then disposes through that discriminator.
    const bool adoptedOwned =
        !cls && !ownsTransferredResult &&
        ownedClassLocalSlotIsObjectTyped(ld) &&
        adoptedObjectUnwindOk_.count(static_cast<const void*>(ld)) &&
        !adoptedObjectUnwindBad_.count(static_cast<const void*>(ld)) &&
        adoptedObjectSafeStoreSource(ld->initializer.get());
    if (!cls && !ownsTransferredResult && !adoptedOwned) return;
    // fix #10099 (§28.7, §28.3 *Adoption*, v0.361): a local whose slot can
    // hold a LOAN gets NO exception-edge discharge. The discharge reloads the
    // slot and disposes what it finds; a loan is owned elsewhere, so disposing
    // it frees a value its owner still holds (measured heap-use-after-free at
    // the owner's next read). The shape: a null-initialized local that adopted
    // an owned instance, dropped it back to the polymorphic-null state
    // (`x := null;`) and then took a borrow (`x := b;`) — §28.3's state match
    // admits a borrow into a polymorphic-null location, while the sticky
    // `becomesOwnedViaReassign` flag still calls the local an owned class
    // local. The adopted instance is discharged at the §28.7 drop-on-overwrite
    // that displaced it, so nothing is lost.
    if (cls && loanSlotLocals_.count(static_cast<const void*>(ld))) return;
    auto it = locals_.find(ld);
    if (it == locals_.end()) return;
    Disposal d{it->second, nullptr};
    d.unwindOnly = true;
    // fix #10068 (§28.7 / §8.6, v0.361): the unwind twin of
    // registerUsingDisposal's `Object`/interface-typed class local.
    d.objectSlotDispose = ownedClassLocalSlotIsObjectTyped(ld);
    // fix #10265 (§28.3 Adoption / §27.5, v0.361): the scope's own last
    // store, seeded with the initializer's value; every later plain `:=` of
    // the declaring body refreshes it (the local store in lowerStmt's
    // assignment arm, recordAdoptShadowStore). The unwind discharge reads it
    // only for a lambda capture's cell holder.
    if (d.objectSlotDispose) {
        d.adoptShadow = allocCleanupSlot();
        builder_.CreateStore(
            builder_.CreateLoad(ptrTy(), it->second, "adopt.shadow.init"),
            d.adoptShadow);
    }
    disposeStack_.back().push_back(d);
}


// fix #10265 (§28.3 Adoption / §27.5, v0.361): see the declaration.
void Emitter::recordAdoptShadowStore(const ast::Expr& target,
                                     llvm::Value* stored) {
    if (!stored || !stored->getType()->isPointerTy()) return;
    llvm::AllocaInst* local = localSlot(target);
    if (!local) return;
    for (auto scopeIt = disposeStack_.rbegin(); scopeIt != disposeStack_.rend();
         ++scopeIt) {
        for (auto dispIt = scopeIt->rbegin(); dispIt != scopeIt->rend();
             ++dispIt) {
            if (dispIt->slot != local || !dispIt->adoptShadow) continue;
            // Only the DECLARING body's stores: a lambda body's write into
            // the same cell is exactly the content this shadow tells apart.
            if (dispIt->adoptShadow->getFunction() != currentFn_) return;
            builder_.CreateStore(stored, dispIt->adoptShadow);
            return;
        }
    }
}


void Emitter::registerUnwindOwnedParam(sema::Symbol* psym,
                                       llvm::AllocaInst* slot,
                                       bool lambdaBody) {
    // §28.3: an `owned` parameter is auto-disposed when an exception
    // unwinds out of its method (same unwindOnly mechanism as plain owned
    // locals). Registered in the outermost scope so it covers the whole body.
    if (disposeStack_.empty()) return;
    if (emittingDisposerBody_) return;
    // fix #8970 (§28.3.10, v0.359): the gate below matches the
    // `unwindIneligible_` set to the function whose body walk produced it.
    // A CLOSURE's body is walked as part of its ENCLOSING method's body
    // (`UnwindIneligibleWalker` descends into `lam->stmts`), so the set
    // already carries the closure body's own verdicts and the gate must not
    // reject them — the closure's own `owned` parameter is registered with
    // `lambdaBody` set for exactly that reason.
    if (!lambdaBody && currentFn_ != unwindIneligibleFn_) return;
    // fix #3035 / §28.3 / §28.10 (v0.240): the unwinding-INELIGIBLE bail moved
    // DOWN below the autoDropAtScopeEnd branch. The walker stays
    // over-conservative for the unwindOnly path (it can't distinguish a real
    // consume from a borrow position like `var alias := r;` — K3.13), so it
    // taints `r` as unwind-ineligible for any "consuming-looking" use of the
    // slot. But the auto-drop branch's disposal covers the NORMAL exit too
    // (a never-discharged owner is the precondition for the K3.14 affine
    // auto-drop: the slot holds a live value at method end by construction).
    // An unmoved owned parameter under a `var alias := r;` alias binding
    // MUST dispose on the normal exit; bailing here before reaching the
    // autoDrop branch would leak the parameter on every path (the issue's
    // 40-byte-in-2-allocations measured leak). The autoDrop / builtin /
    // collection branches are all safe to fire on a parameter the walker
    // tainted: the ownership pass has proven the slot holds a live value at
    // method end (never-discharged), so the disposal is exactly once — no
    // double-free with any prior consume the walker may have seen. The bail
    // STAYS in its originally intended place — the unwindOnly branch — where
    // it continues to guard the double-free hazard the walker was designed
    // to bound. // per §28.3 K3.13, K3.14
    auto* ps = dynamic_cast<sema::ParameterSymbol*>(psym);
    if (!ps) return;
    // Must be a class/interface type to have a Dispose to call. fix #1483 /
    // §28.3: `rt` alone misses an `owned t: T` parameter of a generic method,
    // where T is a bare (erased) type parameter — rt->declaration is null and
    // isClassOrInterfaceRef(rt) is false even though the ACTIVE substitution
    // (subst_) binds T to a concrete class/interface
    // for this specialization. Fall back through resolveTypeParamRef, mirroring
    // the other disposal-registration sites that already handle this case
    // (usingVarOwnsClassObjectMoveInit and the local-variable tracking).
    // The Disposal below carries `cls = nullptr` regardless (the
    // `dynamicDispose`/`unwindOnly` path already dispatches through the live
    // object's own vtable, exactly as it does for an interface-typed slot), so
    // no further plumbing of the resolved type is needed here.
    const sema::TypeRef* rt = parameterTypeOf(*ps);
    // §14.1: `owned v: T` at a built-in argument is disposed as a parameter of
    // that type is.
    if (const sema::TypeRef* argument = resolveTypeParamRef(rt);
        argument && argument->kind == sema::TypeRef::Kind::Named &&
        !argument->declaration)
        rt = argument;
    // fix #7722 (§15.3 *Parameter passing*, §28.1 clause 1, §35.4, v0.359): a
    // MOVE-ONLY (owning-classified choice) PARAMETER is a LIVE owning binding
    // in the callee, and the callee owns the value.
    //
    // §15.3 *Parameter passing*: "a parameter declared `(x: V)` for an ordinary
    // V is by value (copy); for a move-only V, it is by value-move (transfer
    // ownership). The caller's argument expression is in moved-from state after
    // the call." ⇒ the CALLER's binding is moved-from and disposes nothing;
    // the CALLEE holds the value and owes the scope-end discharge (§28.3.10:
    // "for an `owned` parameter, at the end of the method").
    //
    // §28.1 CLAUSE 1 — THE `owned` MODIFIER IS IRRELEVANT HERE. "Move-only
    // value types (§15.3): the modifier is admitted-but-redundant — the
    // type's own move semantics already transfer the obligation." §15.3 says
    // it in full: "A parameter declared `(owned x: V)` is identical to plain
    // `(x: V)` for a move-only V; the modifier is admitted for documentation
    // but is redundant." ⇒ the branch below must NOT be
    // gated on `ps->modifier == "owned"`. Before #7722 it WAS, and the PLAIN
    // spelling — the one §15.3's own example writes, and the one the issue's
    // repro uses — fell through every check and was silently skipped: the
    // callee's scope-end pass disposed NOTHING and the value leaked.
    // MEASURED on the base (r30-c1 227d95a17): `Call(f: (OChoice) -> int,
    // o: OChoice)` called with `OChoice.Text(new Res())` leaks
    // "1600 byte(s) in 100 allocation(s)" over 100 iterations, and the
    // destructor counter prints 0 (none of the 100 `Res` is disposed).
    // The `owned o: OChoice` spelling of the same shape does NOT leak (100
    // dispositions) — the differential control that pins the defect on the
    // MODIFIER rather than on the shape.
    //
    // §35.4: "Disposal is defined by the active case" — the owning choice's
    // active case's `owned` payloads are disposed in place; that is the
    // `d.owningChoice` entry (the same mechanism the `owned` spelling used).
    //
    // `releaseOnUnwindOnly` — NOT THE GATE THE ISSUE'S REPRO NEEDS. The
    // owning-choice arm of `emitDisposals` fires on BOTH the normal and the
    // unwind exit; it consults `unwindOnly`, not `releaseOnUnwindOnly`, so the
    // flag does not decide the normal-exit discharge. The gate that DID
    // decide it was `ps->modifier == "owned"` — the one removed above. The
    // sibling move-only arm below (fix #8376, the owning INLINE ARRAY)
    // documents the trap for ITS arm: "the owning-choice arm's
    // `d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;` must NOT be copied",
    // because `autoDropAtScopeEnd` is set only for an `owned` parameter.
    //
    // WHY THE ADMISSION IS EXACTLY ONCE (the moved-out half). §15.3's
    // *Parameter passing* also says the CALLER's argument is moved-from, so a
    // callee that moves the parameter ON — into a local, into another
    // callee, or out through a `return` — hands the value to the receiver.
    // Every one of those transfer sites already ZERO-STOREs the source slot
    // (`markOwningChoiceMovedFromCore`: the local target, the call argument
    // [#5436], the parameter source [#7415], the return [#7890]), and
    // `emitOwningChoiceActiveCaseDisposal` NULL-GUARDS every owned payload
    // pointer it reads — so the scope-end pass over a moved-from slot disposes
    // nothing, and the receiver's own disposal is the sole one. Exactly once,
    // on either edge.
    if (rt && rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
        rt->declaration->kind == ast::TypeDeclKind::Choice) {
        const sema::TypeRef* instRt = resolveTypeParamRef(rt);
        auto verdict = common::classifyChoiceType(instRt, ctx_);
        if (verdict && *verdict == common::ChoiceClassification::Owning) {
            // fix #7722: the PLAIN spelling is admitted, but ONLY where the
            // CALL SITE is guaranteed to mark the caller's source moved-from
            // BEFORE the call. The two disposals can never meet only if the
            // caller has already given the value up when the callee disposes
            // it; where the call site cannot know that, the callee must not
            // dispose the value either, and the caller's own scope-end
            // discharge remains the sole one.
            //
            // THE CALLEE-SIDE MIRROR OF THE CALL SITE'S `calleeEntryMayThrow`
            // GATE (`markMoveOnlyChoiceArgsMovedFrom`'s predicate in
            // LlvmBackend_Calls2.cpp). The call site declines to mark when the
            // callee's ENTRY may raise before its root scope opens — and then
            // the callee does not dispose the parameter — so the callee must
            // NOT dispose it either, or the caller's scope-end discharge and
            // the callee's own meet.
            //
            // The mirror is deliberately CONSERVATIVE: it skips the
            // registration in every case the call site might skip, and in a
            // few more. A skip leaves the base's behaviour (the caller's
            // scope-end discharge is the sole one) — a LEAK, the defect this
            // fix addresses — and NEVER a double free. The direction that
            // matters is therefore "skip when in doubt": a callee-side check
            // that is too narrow would let the callee dispose a value the
            // caller also disposes, which is memory corruption.
            //
            // MEASURED on the base (r30-c1 227d95a17) and on this tip over
            // the spelling x shape matrix (probe/matrix/): the shapes the
            // mirror skips — a dynamically dispatched member, a member of a
            // class that implements an interface, an imported callee, a
            // `requires` clause, an expression body, an async method — keep
            // the base's verdict on both arms, and the shapes it admits (a
            // static, block-bodied, non-imported member with no `requires`
            // clause) go from LEAK to clean.
            //
            // fix-forward (r42-rev-m71): the admission is no longer decided
            // from the callee's SHAPE alone. A shape-admitted callee disposed
            // its parameter for EVERY caller, but a call through a FUNCTION
            // VALUE (a method reference, a function-typed field, a lambda that
            // forwards its own parameter) reaches the same body with no
            // caller-side mark, so caller and callee both disposed (MEASURED:
            // heap-use-after-free on `var f := Program.Take; f(b)`). The
            // predicate now also requires that no such path exists anywhere in
            // the module — see `plainMoveOnlyParamDischargedByCallee`.
            if (ps->modifier != "owned") {
                // The OWNER is read from the parameter symbol itself, not from
                // `currentMethod_`: a lambda's formal is bound while
                // `currentMethod_` is the ENCLOSING method, and a generic
                // instantiation's body is emitted on demand while it is still
                // the CALLER (MEASURED: `Wrap<int>.Take` bound with
                // `currentMethod_` = `Main`). A formal no method owns (a
                // lambda's) is never admitted.
                sema::MethodSymbol* cms = plainMoveOnlyParamOwner(psym);
                const bool ownFormal = cms != nullptr;
                // Not admitted: the caller's scope-end discharge is the sole
                // one (the base's behaviour) — a leak, never a double free.
                if (!ownFormal || !plainMoveOnlyParamDischargedByCallee(cms))
                    return;
            }
            Disposal d{slot, nullptr};
            d.owningChoice = true;
            d.owningChoiceTy = instRt->declaration;
            d.owningChoiceRef = instRt;
            // The owning-choice arm of `emitDisposals` fires on BOTH the
            // normal and the unwind exit (§28.3.10's auto-drop on the
            // normal-exit edge, §28.3's exception-path discharge on the
            // unwinding one); it consults `unwindOnly`, not
            // `releaseOnUnwindOnly`. The flag carries the `owned` spelling's
            // verdict so the two spellings register IDENTICALLY (§15.3
            // *Parameter passing*: "A parameter declared `(owned x: V)` is
            // identical to plain `(x: V)` for a move-only V"; §28.1 clause 1:
            // "the modifier is admitted-but-redundant — the type's own move
            // semantics already transfer the obligation").
            d.releaseOnUnwindOnly =
                (ps->modifier == "owned") ? !ps->autoDropAtScopeEnd : false;
            disposeStack_.front().push_back(d);
            return;
        }
    }
    // fix #8376 (§15.3 *Parameter passing* / *Local lifetime*, §28.1 clause 1,
    // §28.3, §15.1.1): a MOVE-ONLY OWNING inline-array PARAMETER ([N owned]T?
    // / [N owned]T) is a LIVE move-only binding in the callee, and the callee
    // owns its slots.
    //
    // THE DEFECT. §15.3 *Parameter passing*: "for a move-only V, it is by
    // value-move (transfer ownership). The caller's argument expression is in
    // moved-from state after the call." The CALLER's binding is moved-from —
    // so the CALLER disposes nothing — and the CALLEE holds the slots. §15.3
    // *Local lifetime* then makes the callee's frame owe the slot disposal:
    // "a move-only local's owned slots are auto-disposed at scope end by the
    // compiler, in reverse slot order (§15.1.1)". The callee's parameter
    // binding is such a live move-only binding (it is NOT moved-from — the
    // CALLER's is), so the slot pass is owed to the CALLEE's frame.
    //
    // Before this arm, `registerUnwindOwnedParam` had NO branch for a
    // move-only inline-array parameter: the slot fell through every check
    // and was silently skipped. The caller had already moved its binding, so
    // NOBODY disposed the slots — the issue's own repro disposes 0 of 100
    // `Res` objects. (The OWNING-CHOICE arm above is the precedent, and the
    // reason that twin does NOT leak.)
    //
    // §28.1 CLAUSE 1 — THE `owned` MODIFIER IS IRRELEVANT HERE. "(owned x: V)
    // is identical to plain (x: V) for a move-only V; the modifier is admitted
    // for documentation but is redundant." This arm is therefore deliberately
    // NOT gated on `ps->modifier == "owned"`, and it must sit ABOVE the
    // "Only an `owned` parameter carries a disposal obligation" gate below:
    // a branch placed after that gate would be DEAD CODE for the plain
    // `(e: [1 owned]T?)` spelling — which is exactly the spelling the issue's
    // repro uses and the one that leaked.
    if (rt) {
        // §15.3: "A parameter whose declared type is or contains a type
        // parameter is a move-only parameter at every instantiation whose
        // substitution makes that type move-only (§3.6 rule 2)". Resolve the
        // ACTIVE substitution first, exactly as the owning-choice arm above
        // does, so a generic `method Take<T>(e: T)` instantiated at
        // `[1 owned]Res?` reaches this arm too.
        const sema::TypeRef* instRt = resolveTypeParamRef(rt);
        if (instRt && instRt->kind == sema::TypeRef::Kind::InlineArray &&
            instRt->arrayOwned) {
            // The slot count comes from the ALLOCA, the same derivation the
            // LOCAL path uses (`registerInlineOwnedArrayDisposal`): the
            // parameter's slot is `entryAlloca(arg.getType())`, an [N x ptr]
            // aggregate. A non-aggregate alloca is not an owning inline array
            // → skip (defensive).
            auto* arrTy =
                llvm::dyn_cast<llvm::ArrayType>(slot->getAllocatedType());
            if (!arrTy) return;  // defensive: a non-aggregate alloca → skip.
            // §15.3 / §15.1.1 (#747): the TRANSFER analysis must cover THIS
            // body before a parameter's slots may be disposed. A body the
            // whole-body walk never analysed has UNKNOWN transfer status, and
            // disposing a parameter that was moved out would DOUBLE-FREE (the
            // receiver owns the slots). This is the local path's own guard
            // (`currentFn_ != moveOnlyArrayTransferredFn_`), verbatim: skip
            // (a safe leak, never a double-free).
            if (currentFn_ != moveOnlyArrayTransferredFn_) return;
            // The parameter was MOVED OUT of this body — a return, a pass-on to
            // another callee, a local-to-local copy. The receiver owns the
            // slots now, so disposing them here would double-free. The
            // whole-body transfer walk (`MoveOnlyArrayTransferWalker`)
            // collects exactly that set; `markIdent` now admits a
            // `sema::ParameterSymbol*` into it (the walker's `dynamic_cast<
            // sema::LocalSymbol*>` used to FAIL for a parameter, so the
            // parameter was never recorded — which is why the parameter leaked
            // on the one hand and would have double-freed on the other).
            //
            // The set is flow-INsensitive: a move under a branch suppresses
            // the source's disposal on the untaken path too. That is the
            // established behaviour of the LOCAL path (the same set, the same
            // walker, the same flow-insensitivity) — a conservative LEAK, never
            // a double-free. The path-exact alternative is the owning choice's
            // runtime zero-store (`markOwningChoiceLocalMovedFrom`), whose
            // call sites live in LlvmBackend_Stmts.cpp / LlvmBackend_Calls2.cpp
            // / LlvmBackend_Exprs.cpp / LlvmBackend_Disposal.cpp — four files
            // outside this lane's declared set, hence a handback item and not
            // a silent edit.
            if (moveOnlyArrayTransferred_.count(static_cast<const void*>(ps)))
                return;
            // §15.3 *Local lifetime*: the auto-dispose of an owning inline
            // array is UNCONDITIONAL — "No must-use warning attaches to this
            // auto-drop at an owning inline array (§28.3's lint, K3.14): the
            // slot pass is unconditional and runs identically under plain `var`
            // and under `using var`". It therefore fires on the NORMAL exit
            // as well as the unwind exit (the array's scope ends either way;
            // a given exit goes one way only → exactly once per exit,
            // §15.1.1).
            //
            // ⇒ `releaseOnUnwindOnly` MUST stay FALSE here, and the owning-
            // choice arm's `d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;`
            // must NOT be copied: `autoDropAtScopeEnd` is set ONLY for an
            // `owned` parameter (src/ownership/Ownership.cpp), and the
            // modifier is REDUNDANT for a move-only V (§28.1 clause 1), so a
            // plain `(e: [1 owned]T?)` parameter has `autoDropAtScopeEnd ==
            // false` → `releaseOnUnwindOnly` would be TRUE → the disposal
            // would fire ONLY on the unwind edge and the NORMAL exit — the
            // path the repro takes — would STILL LEAK.
            Disposal d{slot, nullptr};
            d.inlineOwnedArray = true;
            d.inlineSlotCount = static_cast<unsigned>(arrTy->getNumElements());
            // A parameter lives for the WHOLE method, so its disposal belongs
            // to the ROOT scope — `disposeStack_.front()`, exactly as the
            // owning-choice parameter arm above does. (The LOCAL path uses
            // `disposeStack_.back()`, because a local dies at ITS scope end.)
            disposeStack_.front().push_back(d);
            return;
        }
    }
    // Only an `owned` parameter carries a disposal obligation (§28.8); `ref`/
    // `out`/borrow params do not. (`out owned` is by-ref — the callee writes the
    // caller's storage and does not own at entry — and is excluded.)
    if (ps->modifier != "owned") return;
    // §30.15 / §28.13 (#1957): a builtin ChannelSender<T> / Channel<T> /
    // Shared<T> owned parameter has NO user TypeSymbol (rt->declaration == null),
    // so isClassOrInterfaceRef below rejects it and the disposal registration is
    // skipped entirely — the auto-dropped owned sender is never released, its
    // channel stays open (it was the last sender, §30.15), the graph leaks, and a
    // cross-domain producer deadlocks. Detect these compiler-known builtins by
    // head name — exactly the using-var path (usingVarOwns…) — and register their
    // TYPE-SPECIFIC runtime release (bz_channel_sender_release / bz_channel_dispose
    // / bz_shared_release) instead of the generic vtable dispatch, which does not
    // touch the sender/channel/handle refcount and cannot close the channel. This
    // must run BEFORE the class/interface gate. The auto-drop case (§28.3, a
    // never-discharged owner) releases on BOTH exits (the sole release); a
    // discharged owned param (moved/returned/disposed on the normal path)
    // releases only on unwind (releaseOnUnwindOnly), mirroring the generic
    // unwindOnly owned-param path — the discharge site owns the normal exit.
    {
        // #5313 / §30.15 / stdlib §6.9 (v0.313): `builtinTypeName` — the
        // chokepoint that also sees the imported `astNode == nullptr` /
        // `importedName` shape. The hand-rolled `astNode` gate below skipped
        // the auto-drop release for a `Channel<T>` / `ChannelSender<T>` that
        // arrived from an imported factory, leaving the channel open (it was
        // the last sender) and the graph leaked. Same third shape and same fix
        // as the two `using var` arms above.
        auto builtinHead = [](const sema::TypeRef* r) -> std::string_view {
            if (!r || r->kind != sema::TypeRef::Kind::Named)
                return std::string_view{};
            return builtinTypeName(r);
        };
        std::string_view bhead = builtinHead(rt);
        bool isTx = bhead == "ChannelSender";
        bool isCh = bhead == "Channel";
        bool isSh = bhead == "Shared";
        if (isTx || isCh || isSh) {
            Disposal d{slot, nullptr};
            d.channelSender = isTx;
            d.channel       = isCh;
            d.sharedHandle  = isSh;
            // Never-discharged owner (auto-drop) → release on both exits; a
            // discharged owned param → release only on the unwind exit.
            d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;
            disposeStack_.front().push_back(d);
            return;
        }
    }
    // fix #3033 / §28.3 / §28.11 (v0.240): the SAME shape as the #1957 builtin
    // branch above, one family further out — a COLLECTION-typed `owned`
    // parameter (`OwningArray<T>`, `Array<T>`, `OwningDictionary<K,V>`,
    // `LinkedList<T>`, `Set<T>`, `Stack<T>`, `Queue<T>`, …) is likewise a
    // compiler-known builtin with NO user TypeSymbol (`rt->declaration ==
    // nullptr`), so `isClassOrInterfaceRef` below rejects it and the §28.3
    // auto-drop registration was skipped entirely — the container's backing
    // (`bz_array_t` / `bz_dict_t` / `bz_llist_t`) and, for the owning family,
    // every element it still held were never freed. The compiler had already
    // promised otherwise, in the very diagnostic that fires at this site:
    // "owned parameter `elements` is implicitly disposed at the end of the
    // method (§28.3 auto-drop)". §28.3 (v0.240): "Every owned local
    // (and undischarged `owned` parameter) is disposed exactly once on every
    // path by the affine auto-drop"; §28.11 for the owning family: "The
    // collection's `Dispose()` cascades through every element."
    //
    // The classification is NOT re-derived here: `buildCollectionTempDisposal`
    // is the existing (slot, TypeRef) → Disposal helper that already picks the
    // right runtime free and the right per-element/per-value disposer from
    // `elementPolicyFor`, and is the same selection `registerUsingDisposal`
    // makes for a named `using var` collection local. Reusing it is what keeps
    // the auto-drop and `using var` spellings from drifting.
    //
    // narrow #3036 / §28.3 / §28.11 (v0.240+): the §28.3 "Exception-path
    // discharge" applies whether or not the body ALSO carries a normal-exit
    // discharge point (the "undischarged" qualifier on the affine auto-drop
    // above is orthogonal — an `owned` parameter's normal exit is owned by its
    // discharge site if any, but the exception edge is always §28.3's implicit
    // `try`/`finally`). The auto-drop case still disposes on BOTH exits; the
    // discharged case needs an unwind-ONLY entry (`releaseOnUnwindOnly =
    // !autoDropAtScopeEnd`), mirroring the ChannelSender/Channel/Shared branch
    // one family out (#1957). The collection/dict/linkedList arms of
    // `emitDisposals` are extended to (a) skip on the normal exit when
    // `releaseOnUnwindOnly` is set (the new gate), and (b) null the slot
    // after freeing (the class path's dispose-exactly-once pattern) so a
    // sibling / outer disposal registered against the same slot reads null
    // on its later unwind path and skips — without the null, a duplicate
    // entry would double-free. // per §28.3, §28.11
    // fix #6433 / §28.1 / §28.3 / §28.5 / §28.11 / §8.1 (v0.338): a
    // POLYMORPHIC COLLECTION-INTERFACE HEAD as the declared type of a sync
    // `owned` parameter (`Take(owned x: ICollection<int>)` and its two sibling
    // heads). This arm sits one family out from the concrete-name
    // collection branch below and, unlike it, matches NO concrete builtin name
    // — a head is not a concrete class — while `rt->declaration == nullptr`
    // makes `isClassOrInterfaceRef` reject it below too. So the §28.3 auto-drop
    // registration was skipped ENTIRELY: the diagnostic this very call site
    // prints ("owned parameter `x` is implicitly disposed at the end of the
    // method (§28.3 must-use / auto-drop)") promised a release that never ran.
    //
    // §28.1's type requirement admits `owned` at the method-parameter position on
    // "a class type other than `Type`, **an interface type**, or a bare type
    // parameter", and §28.3 requires the undischarged value to be "disposed
    // exactly once on every path by the affine auto-drop". For an interface-typed
    // owned value the spec states the MECHANISM in §28.5 — "runtime dispatch
    // resolves disposal to the underlying class's `Dispose()`" — at its FIELD
    // position; this site applies that same mechanism at the parameter position,
    // which §28.3's dispose-exactly-once demands once §28.1 admits the type. The
    // three citations together leave no reading under which this parameter may
    // simply not be discharged, so it is an implementation defect rather than a
    // spec ambiguity — and the emitted code is exactly §28.5's mechanism, so
    // nothing depends on how a narrower reading would have resolved.
    //
    // MEASURED, 500 calls per row, `bezelc --sanitize=address` +
    // `ASAN_OPTIONS=detect_leaks=1`, pre-fix (the exact legs the seven leak
    // rows in the regression test reproduce), EVERY row silent (`internal:`
    // count 0 — not one leaked byte attributed to a runtime frame):
    //
    //   Take(owned x: ICollection<int>)         <- new Array<int>(1)   29940 B /  998
    //   Take(owned x: ICollection<int>)         <- new MyColl()        41916 B / 1497
    //   Take(owned x: ICollection<int>)         <- new LinkedList<int>() 28000 B / 500
    //   Take(owned x: ICollection<int>)         <- new Set<int>()    175648 B /  998
    //   Take(owned x: IReadOnlyCollection<int>) <- new Array<int>(1)   29940 B /  998
    //   Take(owned x: IOwningCollection<C>)     <- new OwningArray<C>  91816 B /  998
    //   Take(owned x: IOwningCollection<C>)     <- new OwningList<C>   28000 B /  500
    //
    // The user-class row leaks the class's own `owned` fields too, because
    // nothing reaches its destructor — which is why 41916 B is larger than the
    // 29940 B the same head leaks for a plain array backing. The `Set` row is
    // larger still because a `bz_dict_t` carries its own hash table.
    //
    // WHY THIS ARM CANNOT BE THE CONCRETE-NAME BRANCH'S SHAPE. The three LIST
    // heads admit exactly one implementer pair (`Array<T>` / `OwningArray<T>`,
    // stdlib §4.5), so the array arm is sound for them. These heads do not:
    // MEASURED, `ICollection<int>` accepts `new Array<int>(1)` (a `bz_array_t`),
    // `new LinkedList<int>()` (a `bz_llist_t`, count at offset 16 where
    // `bz_array_t` has it at 8) and `new Set<int>()` (a `bz_dict_t`), and
    // `IReadOnlyCollection<int>` accepts those plus `Stack<int>` / `Queue<int>`.
    // Selecting the free from the declared type here would be a WILD FREE, not
    // a leak.
    //
    // So the free is chosen at RUN TIME, and the discriminating information
    // ALREADY EXISTS — this is not a new runtime foundation:
    //   * `Disposal::collIfaceRuntimeKind` routes the release in `emitDisposals`
    //     through `bz_obj_is_string` (a REGISTERED class vtable -> the user
    //     class's own `Dispose()`, §28.5) and otherwise `bz_runtime_dispose`,
    //     which is #3026's kind-tag dispatcher over the three tagged backings —
    //     the SAME helper the explicit `.Dispose()` path already emits for
    //     these very heads (LlvmBackend_Calls2.cpp's `isCollectionInterfaceName`
    //     arm). #3026's tag was built for exactly this population: "a
    //     polymorphic collection-interface receiver ... whose concrete backing
    //     is unknown at the call site cannot pick the matching `bz_*_free`
    //     statically".
    //   * The element disposer is derived from the STATIC head's owning /
    //     borrowing split, the same shape that arm uses: `IOwningCollection` is
    //     owning and takes `elementPolicyFor(elem, owning=true)`; `ICollection`
    //     and `IReadOnlyCollection` are borrowing and take NULL. A BORROWING
    //     head with a `string` element takes `stringElementReleaseThunk()` —
    //     `elementPolicyFor` yields a NULL thunk for that row (§28.11 v0.135)
    //     but the array inserter retained a +1 per element that the free must
    //     release, the same correction `registerUsingDisposal`'s
    //     `listInterfaceTypeOfLocal` arm makes below.
    //
    // `isCollIfaceHead` deliberately EXCLUDES the three list heads: those are
    // #6415's scope (its own producer recorded that it "still declines, and
    // still LEAKS" them and filed the residual here), and its discriminator
    // is the narrower array-only one. Re-admitting them from this arm would
    // overlap that fix at the same site.
    {
        std::string_view ifaceHead{};
        if (rt && rt->kind == sema::TypeRef::Kind::Named && !rt->declaration) {
            const std::string_view h = builtinTypeName(rt);
            // #6415's three LIST heads, excluded by NAME rather than through
            // `isListInterfaceName` — that helper additionally requires an
            // `astNode` name (it reads `rt->astNode->name->parts`), which an
            // imported-module TypeRef carrying only `importedName` does not
            // have, and this arm's head source is `builtinTypeName`, which does
            // read that shape. Matching the name keeps the two fixes disjoint at
            // the same site in every spelling.
            const bool isListHead =
                h == "IList" || h == "IReadOnlyList" || h == "IOwningList";
            // `isCollectionInterfaceName` is `Emitter::`'s own sanctioned
            // accessor: exactly IReadOnlyCollection / ICollection /
            // IOwningCollection.
            //
            // The ENUMERABLE heads (`IEnumerable<T>` / `IOwningEnumerable<T>`)
            // are DELIBERATELY NOT admitted, and the reason is measured, not
            // stylistic. An enumerable head is ITERATED, so the argument-
            // conversion path materialises a backing collection into a vtable-
            // backed enumerator WRAPPER whose word 0 is an UNREGISTERED
            // iterator vtable — a THIRD representation (#6414 measured the same
            // one at the owned enumerable FIELD site). Two consequences, both
            // observed:
            //   * #3026's kind tag cannot help: the wrapper's offset 48 carries
            //     no sentinel, so `bz_runtime_dispose` returns WITHOUT DOING
            //     ANYTHING. MEASURED on a revision that routed every head
            //     there: `IEnumerable<int>` + `new Array<int>(1)` still leaked
            //     30,000 B / 1000 allocs while `IReadOnlyCollection<int>` +
            //     the SAME argument was clean, from BYTE-IDENTICAL callee
            //     code — the difference is entirely in what the CALLER passes.
            //   * The wrapper's OWNER is the CALLER, not the callee. The caller
            //     disposes the wrapper after the call whatever the parameter's
            //     modifier is; with a BORROWED `x: IEnumerable<int>` parameter
            //     the array then leaks 30,000 B, its own separate defect (that
            //     30,000 B row is MEASURED; it is unchanged by this arm either
            //     way). The USE-AFTER-FREE, by contrast, is the OWNED case and
            //     not the borrowed one: an `owned` parameter is the one whose
            //     value this arm releases, and on an OWNED
            //     `x: IEnumerable<int>` parameter admitting the head here makes
            //     the callee release the wrapper as well — which is what the
            //     iterator vtable contract at this slot calls for — on top of
            //     the caller's own disposal. On that same
            //     "routed every head there" revision ASan catches the double
            //     release as a heap-use-after-free in `main` one instruction
            //     after `Take` returns. The split is structural, not
            //     incidental:
            //     `registerUnwindOwnedParam` is reached only from
            //     `pendingOwnedParams_` (LlvmBackend_Setup.cpp ~46957), so a
            //     BORROWED parameter registers nothing at this slot AT ALL and
            //     is not a case this arm can make worse.
            // So this is an EVIDENCED decline, not a stylistic one: the borrowed
            // 30,000 B is measured, and the owned-side use-after-free is
            // structural (the callee release this arm performs plus the
            // caller's own, on a value both can reach). It STRENGTHENS the case
            // for keeping the enumerable heads out: the counterfactual a reader
            // would otherwise have to imagine — "the wrapper is already disposed
            // by the caller, so a callee release is free" — is exactly the
            // mis-free, and it is confined to the owned modifier.
            // For the same reason the enumerable heads need the ARGUMENT-LOWERING
            // ownership transfer for an enumerable argument reconciled first (who owns
            // the materialised wrapper), which is a different site and a
            // different subsystem from this discharge. Recording the residual
            // rather than half-fixing it here is the same call #6415's producer
            // made for the list heads, one family out.
            // fix #9850: that reconciliation is now made (the argument lowering
            // transfers the wrapper at an `owned` formal), and the pure
            // `IEnumerable<T>` head is discharged by the #7961 iterator-format
            // arm below — never by this collection arm's runtime kind tag.
            // This conjunction IS the classifier the comments above and in
            // `LlvmBackend_impl.hpp` call `isCollIfaceHead`; naming it here is
            // what makes a reader's grep for that name land.
            const bool isCollIfaceHead =
                !h.empty() && !isListHead && isCollectionInterfaceName(rt);
            if (isCollIfaceHead) ifaceHead = h;
        }
        if (!ifaceHead.empty()) {
            bool ifaceIsOwning = ifaceHead == "IOwningCollection";
            const sema::TypeRef* elem =
                (!rt->genericArgs.empty()) ? rt->genericArgs[0] : nullptr;
            ElementPolicy ep = elementPolicyFor(elem, ifaceIsOwning);
            Disposal d{slot, nullptr};
            d.collection = true;
            d.collectionElemDisposer = ep.disposerThunk;
            if (!d.collectionElemDisposer && !ifaceIsOwning && elem &&
                !elem->nullable &&
                elem->kind == sema::TypeRef::Kind::Primitive &&
                elem->primitive == sema::PrimitiveType::String &&
                ep.cat == ElementPolicy::Category::RuntimeManaged)
                d.collectionElemDisposer = stringElementReleaseThunk();
            // §28.5 / §28.11: the release is chosen at run time because the
            // declared type erases the backing — NOT because the disposer is
            // unknown. `collArrayDynamicFree` (the list heads' "consult the
            // stamped disposer header" flag) is deliberately NOT set: the
            // backing here may be an llist or a dict, whose stamped-disposer
            // convention is `bz_runtime_dispose`'s job, and
            // `bz_array_free_dynamic` reads an array-layout offset off all
            // three.
            d.collIfaceRuntimeKind = true;
            d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;
            disposeStack_.front().push_back(d);
            return;
        }
    }
    if (isLinkedListTypeName(rt) || isDictTypeName(rt) ||
        isCollectionTypeName(rt)) {
        // fix-forward #9461 / §28.3 / §28.11 (v0.360): the §28.3.10
        // "Exception-path discharge" cover of a DISCHARGED `owned` collection
        // parameter — the collection sibling of the CLASS branch's `unwindOnly`
        // entry (the collection arm of `emitDisposals` skips it on the normal
        // exit, so it is the unwind-edge disposal and nothing else).
        //
        // It is registered UNCONDITIONALLY — there is deliberately NO
        // `unwindIneligible_` gate here. §28.3.10's discharge disposes the
        // value "if it is still owned (not already moved-from and not already
        // explicitly disposed)", and the moved-from state is REPRESENTED by
        // the NULL SLOT the transfer lowering writes. So the entry must
        // EXIST — a throw BEFORE the transfer (or on a path that never
        // reaches it) finds the parameter live and must dispose it, which is
        // the #3036 property — and it must be NULL-GUARDED — a throw AFTER
        // the transfer finds a null slot and skips it, which is the #9461
        // double-free.
        //
        // The null is written by the TRANSFER lowering itself, at the
        // transfer site: the binding-position transfer `using var hold := move
        // x;` / `var y := move x;` NULLS the source slot (`lowerLocalDecl` —
        // the #1962 `owned` binding marker already did; its §28.3.7 `move`
        // spelling did not, and that asymmetry WAS #9461), and the call-site
        // transfer `Sink(move x)` nulls it the same way (#1918's
        // `transferredOwnedArgSlots`).
        //
        // WHY NOT THE CLASS BRANCH'S GATE. `unwindIneligible_` is the
        // walker's FLOW-INSENSITIVE verdict that the slot was consumed
        // SOMEWHERE in the body; it cannot tell that a throw BEFORE the
        // transfer, or on a path that never reaches it, still finds the
        // parameter live. Gating on it drops the discharge for exactly those
        // paths and LEAKS the container — MEASURED, `q01`/`q03`/`q08`/`q09`/
        // `q14` (a throw before the adoption, an adoption on one branch and a
        // throw on the other, a plain call-argument consume on one branch and
        // a throw on the other) leak with the gate and are clean without it.
        // The class arm carries that gate as a documented residual leak; the
        // collection arm must not, because §28.3.10's discharge is
        // unconditional on the "still owned" qualifier and the null slot
        // answers that qualifier exactly.
        Disposal d = buildCollectionTempDisposal(slot, rt);
        d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;
        disposeStack_.front().push_back(d);
        return;
    }
    // fix #2823 / §32.5 / §32.6 / §28.3 / §28.9 (v0.273): the FFI-buffer trio
    // CString / WString / RawBytes has NEITHER a user TypeSymbol NOR a builtin
    // class type — it is a malloc'd byte buffer (or, for RawBytes, a { ptr, len
    // } struct whose `ptr` owns a buffer; stdlib §10.3) — so `isClassOrInterfaceRef`
    // below rejects it and the §28.3 auto-drop / unwind-only registration was
    // SKIPPED ENTIRELY. The §28.3 "auto-drop" diagnostic the compiler prints at
    // this very site ("owned parameter `c` is implicitly disposed at the end of
    // the method") promised a release that never ran: an `owned c: CString` (or
    // WString / RawBytes) parameter that is never discharged on the normal
    // path leaked its malloc'd buffer at every call site; an explicit
    // `c.Dispose()` followed by a throw also leaked (the dispose ran, the
    // unwind edge had no entry to skip-on-unwind). The using-var sibling
    // (#977 / #985, Setup.cpp ~14513) has the corresponding arm — a
    // `Disposal{slot, nullptr}` with `ffiBuffer = true` / `rawBytes = isRaw`,
    // already null-guarded + null-after-free by the `ffiBuffer` arm in
    // `emitDisposals` (Disposal.cpp ~5285, #2733) — and `emitDisposals`'s
    // `ffiBuffer` arm is exactly the existing sink we register for, so the fix
    // is symmetric, not new infrastructure: one more sibling branch that
    // detects the family through `isFfiBufferTypeRef` (#2809 / #2757's single
    // home for {CString, WString, RawBytes}, reading `builtinTypeName` so it
    // answers correctly for BOTH the declaration-less annotation TypeRef and
    // the `builtinClassSym` factory-result TypeRef — same shape the `using var`
    // arm and #2825/#2823's Pointer fix ride on), registers the same Disposal
    // shape, and mirrors the #1957 / #3033 releaseOnUnwindOnly discipline
    // exactly: auto-drop releases on both exits (the sole release); a
    // discharged owned param (moved/returned/explicitly Dispose()'d on the
    // normal path) releases only on the unwind exit, so the normal-path
    // discharge site is the sole release on that edge. // per §28.3, §32.5,
    // §32.6; stdlib §10.1 / §10.2 / §10.3, v0.273.
    if (isFfiBufferTypeRef(rt)) {
        Disposal d{slot, nullptr};
        d.ffiBuffer = true;
        d.rawBytes = builtinTypeName(rt) == "RawBytes";
        d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;
        disposeStack_.front().push_back(d);
        return;
    }
    // fix #4328 (§28.3 / §28.2 / §28.12, v0.298): the `IDisposable` /
    // `IAsyncDisposable` BUILT-IN INTERFACE HEADS (declaration-less Named
    // refs, in `kBuiltinInterfaceHeads` since fix #4326 — that fix deliberately
    // keeps them out of the vtable-less set, so the prior arms above miss this
    // population by construction; `isClassOrInterfaceRef` below also rejects
    // them because `rt->declaration == nullptr`). The runtime value is a
    // vtable-bearing user class per §8.1 (every class implicitly implements
    // `IDisposable`; a class may explicitly implement `IAsyncDisposable`,
    // stdlib §2.10), and vtable slot 2 = Dispose + reclaim is the right IR
    // for both — the same path the explicit-Dispose chain takes and the same
    // path the `usingVarOwnsClassObjectDynamically` #383 sibling takes for
    // a class/interface-typed using-var. Register `d.dynamicDispose = true`,
    // mirroring the class/interface branch below and the unwindOnly branch's
    // discharge-aware split. (The async method's full DisposeAsync+await
    // state machine is the wider question §28.12 defers; this sync fallback
    // is the same degraded behavior the `await using` builtin heads already
    // accept per #2739/#3437.) // per §28.3, §28.2, §28.12, fix #4328
    if (rt && rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
        rt->astNode && rt->astNode->name &&
        !rt->astNode->name->parts.empty()) {
        std::string_view bn = rt->headName();
        if (bn == "IDisposable" || bn == "IAsyncDisposable") {
            Disposal d{slot, nullptr};
            d.dynamicDispose = true;
            d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;
            disposeStack_.front().push_back(d);
            return;
        }
    }
    // fix #4667 / §28.3 (v0.307): every OTHER vtable-less builtin the
    // `using var` sibling path already covers per-type in
    // `registerUsingDisposal` (Mutex, Lock, Semaphore, SemaphoreToken,
    // CancellationTokenSource, Subscription, StringBuilder, Stopwatch,
    // FileStream, EventSource/AsyncEventSource, TaskCompletionSource/
    // OwningTaskCompletionSource) or via its `usingAutoDropVtablelessBuiltin`
    // catch-all (Random, Atomic, AtomicInteger) has NO user TypeSymbol either
    // (`rt->declaration == nullptr`, same shape as the #1957 ChannelSender/
    // Channel/Shared trio above and the #3033 collection family one arm up),
    // so `isClassOrInterfaceRef` below rejects it too and the owned-PARAMETER
    // auto-drop registration was silently skipped — the diagnostic this very
    // call site prints ("owned parameter `m` is implicitly disposed at the
    // end of the method (§28.3 auto-drop)") promised a release that never
    // ran.
    //
    // Measured (#4667): `Worker.Run(owned m: Mutex)` discharging `m` only
    // through an unmarked `using var s := m;` borrow-pin (§28.10 — a
    // borrow-pin assumes no obligation, so `m` itself stays undischarged and
    // relies on THIS auto-drop) leaked the Mutex core (48 bytes) on every
    // call — `bz_mutex_dispose` is hit on NEITHER the direct-call NOR the
    // `Domain.Spawn`-invoked path pre-fix (confirmed via a gdb breakpoint on
    // both). Reached through `Domain.Spawn` the leak is LSan-visible (the
    // worker thread's teardown makes the abandoned pointer unreachable);
    // called directly the identical defect is masked because the pointer
    // happens to still be reachable from a live stack slot in the
    // (still-running) caller frame — the one-shot leak-oracle blind spot
    // this run's "Oracles that pass vacuously" catalogue warns about. An
    // explicit adopt (`using var m2 := owned m;`) or explicit `m.Dispose()`
    // were unaffected (they discharge through a different, already-correct
    // path), which is what isolated the gap to auto-drop specifically.
    //
    // Reuse the SAME classification `emitVtablelessBuiltinRelease` (#4185)
    // dispatches on, through the existing generic `Disposal::vtablelessBuiltin`
    // field `emitDisposals` already knows how to release (Disposal.cpp
    // ~8395) — so this arm cannot drift from what a `using var` of the same
    // type already does. `usingAutoDropVtablelessBuiltin`'s own discipline
    // (never storing `bn`'s own AST-derived pointer in a field that outlives
    // this call) is mirrored here: only a name from this fixed literal table
    // — one every `classifyVtablelessBuiltinRelease` case compares against —
    // is ever stored.
    {
        std::string_view bn;
        if (rt && rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
            rt->astNode && rt->astNode->name &&
            !rt->astNode->name->parts.empty())
            bn = rt->headName();
        static const char* const kVtablelessBuiltinNames[] = {
            "StringBuilder", "Random", "Atomic", "AtomicInteger",
            "EventSource", "AsyncEventSource",
            "TaskCompletionSource", "OwningTaskCompletionSource",
            "Stopwatch", "Mutex", "Lock", "Semaphore", "SemaphoreToken",
            "CancellationTokenSource", "FileStream", "Subscription",
        };
        for (const char* name : kVtablelessBuiltinNames) {
            if (bn != name) continue;
            Disposal d{slot, nullptr};
            // §37.5 #11358: released on every path that leaves the slot full. A
            // `return` of the parameter skips it (`perPathDisposedSlot`).
            d.vtablelessBuiltin = name;
            disposeStack_.front().push_back(d);
            return;
        }
    }
    // fix #TBD (§15.3 / §35.4, v0.315): an `owned` parameter of an
    // owning-classified choice type.  §15.3: parameter passing for a move-only
    // type is by value-move; the callee's scope-end auto-dispose must cover
    // the incoming value on every exit path.  Before this fix,
    // registerUnwindOwnedParam had no branch for owning choice parameters —
    // the slot fell through all type-specific branches and was silently skipped,
    // causing a direct leak.  Classify the resolved parameter type and register
    // the active-case disposal entry if it is Owning.
    if (rt && rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
        rt->declaration->kind == ast::TypeDeclKind::Choice) {
        const sema::TypeRef* instRt = resolveTypeParamRef(rt);
        auto verdict = common::classifyChoiceType(instRt, ctx_);
        if (verdict && *verdict == common::ChoiceClassification::Owning) {
            Disposal d{slot, nullptr};
            d.owningChoice = true;
            d.owningChoiceTy = instRt->declaration;
            d.owningChoiceRef = instRt;
            d.releaseOnUnwindOnly = !ps->autoDropAtScopeEnd;
            disposeStack_.front().push_back(d);
            return;
        }
    }
    // fix #8118 (§28.1 / §8.1 / §28.5, v0.355): an `owned` PARAMETER whose
    // declared type is `Object` (or `Object?`).
    //
    // §28.1 admits the marker there — "`Object` is such a class type (§8.1),
    // here and at an `owned` field (§28.5): the marker transfers whatever value
    // the position holds" — and the #7921 owner ruling (reading (A)) settles
    // the admission. Before this arm the parameter fell through EVERY
    // type-specific branch above and through the `isClassOrInterfaceRef` gate
    // below (an `Object` TypeRef is `Kind::Primitive`, so the gate rejects
    // it), so NO disposal entry was registered: the value the callee is given
    // was never discharged on either the normal or the unwind edge — the leak
    // the §28.1 marker promises to transfer.
    //
    // The discharge is DYNAMIC because the declared type cannot say what the
    // slot holds (§5.1: `Object` is the universal reference type — a class
    // instance, a §8.6 box, a `string` or a function value may all sit
    // there, and only the first carries the obligation). See
    // `emitObjectSlotDisposal` for the runtime discrimination.
    // fix #7961 (§28.1 clause 1 / §28.3 / §28.6 / §29.7, v0.357): an `owned`
    // parameter at a SYNC ITERATOR-FORMAT ENUMERATOR head (`IEnumerator<T>` /
    // `IOwningEnumerator<T>`) is owned by the CALLEE (§28.1: "the callee owns
    // an `owned` parameter"), and the enumerator's disposal is the iterator
    // vtable's slot-1 Dispose (§29.7: it runs the pending `finally` blocks and
    // frees the frame). The head is declaration-less, so none of the arms above
    // recognised it and the parameter fell through to the class/interface test
    // and was skipped: the frame leaked and its `finally` never ran. Register
    // the same slot-1 disposal a local at this head gets (the `isSyncIterEnum`
    // arm of registerUsingDisposal), with the parameter arms' own auto-drop /
    // unwind-only split.
    //
    // fix #9850 (§28.1 / §28.3 *Unbound owned temporaries* / §28.8.1, §29.11,
    // v0.360): the same disposal for an `owned` parameter at the pure
    // `IEnumerable<T>` head. The callee owns such a parameter exactly as it
    // owns an `owned IEnumerator<T>` one (§28.1), and the value it holds is a
    // §29.11 vtable-backed enumerable whose slot-1 Dispose frees the frame and
    // whatever the frame owns (a wrapped `new` user class, a drained pipeline,
    // an iterator frame). The argument lowering (`buildOrderedArgs` and the
    // imported-callee arm) now TRANSFERS the wrapper it mints at an `owned`
    // formal instead of keeping a scope-end disposal of it, so this entry is
    // the one discharge: an undischarged parameter is auto-dropped here, a
    // stored / forwarded / returned one is disposed on the unwind edge only.
    // A raw user class reaching the slot (a caller that does not wrap) takes
    // the class arm of the same slot-0 discriminator.
    const bool ownedIEnumerableHead =
        rt && rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
        rt->astNode && rt->astNode->name &&
        !rt->astNode->name->parts.empty() && rt->headName() == "IEnumerable";
    if (rt && rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
        rt->astNode && rt->astNode->name &&
        !rt->astNode->name->parts.empty() &&
        (common::isSyncIterFormatEnumeratorHead(rt->headName()) ||
         ownedIEnumerableHead)) {
        Disposal d{slot, nullptr};
        // A user class may implement `IEnumerator<T>` and reach the slot as a
        // RAW class instance (class vtable, Dispose at slot 2, §28.2), not an
        // iterator frame (slot 1, §29.11). The static head cannot tell them
        // apart, so the disposal asks the VALUE (slot-0 self-reference, §29.2)
        // — the same discriminator the `for`-in loop-end entry uses. MEASURED:
        // the plain slot-1 dispatch SEGV'd on a `new MyE()` argument.
        d.iterEnumOrClassDispose = true;
        if (ps->autoDropAtScopeEnd) {
        } else {
            if (unwindIneligible_.count(static_cast<const void*>(psym))) return;
            d.unwindOnly = true;
        }
        disposeStack_.front().push_back(d);
        return;
    }
    if (rt && rt->kind == sema::TypeRef::Kind::Primitive &&
        rt->primitive == sema::PrimitiveType::Object) {
        Disposal d{slot, nullptr};
        d.objectSlotDispose = true;
        if (ps->autoDropAtScopeEnd) {
            // §28.3: a never-discharged owner — dispose it at method end on
            // BOTH the normal and the unwind edges (the same split the
            // class/interface arm below takes).
        } else {
            // Discharged on the normal path by the body: the unwind edge only.
            if (unwindIneligible_.count(static_cast<const void*>(psym))) return;
            d.unwindOnly = true;
        }
        disposeStack_.front().push_back(d);
        return;
    }
    // fix #6337 / §28.3 *Unbound owned temporaries* + §28.8, §31.4 (v0.338):
    // this is the CALLEE-side mirror of the caller-side gate #6311 widened in
    // `buildOrderedArgs`. `isClassOrInterfaceRef` reads the kind off
    // `->declaration`, and a §31.4 language-built-in exception carries NO user
    // TypeSymbol (`TypeRef::declaration == nullptr`), so the function returned
    // here for EVERY `owned x: Exception` / `owned e: IOException` parameter:
    // no `Disposal` entry was ever pushed onto `disposeStack_.front()`, and the
    // owned value the callee holds at entry — which §28.8 makes the callee
    // responsible for disposing exactly once — was never released on either the
    // normal or the unwind edge. MEASURED: `Take(new IOException("a"))` into
    // `Take(owned x: Exception)` leaked 40 B per call —
    // `SUMMARY: AddressSanitizer: 19960 byte(s) leaked in 499 allocation(s)`
    // over 500 iterations. §31.1 makes a built-in exception an ordinary owned
    // heap class instance and §28.3 states the obligation for it exactly as for
    // any other class in the same position, so the twin is admitted, not a new
    // rule; the caller-side admission is #6311's, and this is where the value
    // the callee is GIVEN is discharged.
    //
    // SCOPE — deliberately narrow, and it is the same named recognizer the
    // owned-field / using-var auto-dispose paths and #6311's caller-side gate
    // already use for this same population: `isBuiltinExceptionTypeRef`
    // requires a declaration-less Named TypeRef whose astNode NAME resolves in
    // `builtinVtable_`, i.e. exactly the §31.4 hierarchy. A vtable-less built-in
    // (a collection, a Task, a `FileStream`) is NOT in `builtinVtable_` and
    // stays excluded, which is what keeps the word-0-as-vtable read in
    // `dynamicDispose` away from a plain C struct. The `resolveTypeParamRef(rt)`
    // twin is widened identically, so a generic parameter bound to a built-in
    // exception is admitted too.
    const sema::TypeRef* resolvedRt = resolveTypeParamRef(rt);
    // fix #10123 (stdlib §4.9, §28.3, §28.5, v0.363): an `owned` PARAMETER of
    // the §4.9 `DrainedEntry<K, V>` type.
    //
    // The entry is a CLASS that OWNS its `V` (stdlib §4.9's `public owned
    // Value: V;` — §28.5's owned-field cascade), but it is LOWERED as the
    // by-value `{K, V}` struct, so it carries no user TypeDecl and
    // `isClassOrInterfaceRef` below rejects it: the §28.3 auto-drop / unwind
    // registration was SKIPPED ENTIRELY, and the entry's owned `V` — and the
    // key's reference — LEAKED at every call. MEASURED on r30-c1 under
    // ASan/LSan: `Take(move entry)` with `static method Take(owned e:
    // DrainedEntry<string, R>)` printed no `disp` line and leaked 102 B in 6
    // allocations; the §28.3 diagnostic this very site prints ("owned
    // parameter `e` is implicitly disposed at the end of the method") promised
    // a release that never ran.
    //
    // The discharge is the `drainedEntry` protocol (the struct's own
    // discharge — dispose the owned `V` at field[1], release the key at
    // field[0]), NOT the class-vtable dispatch, which would read the struct's
    // first word as a vtable pointer. The protocol's fields are filled by the
    // ONE helper the other three discharge sites use, so the sites cannot
    // disagree about the entry's shape.
    //
    // The EDGE split mirrors the class arm below exactly: a never-discharged
    // owner (`autoDropAtScopeEnd`) is disposed at method end on BOTH edges; a
    // parameter the body discharges on the normal path is discharged here on
    // the UNWIND edge only (`releaseOnUnwindOnly` — the flag the
    // `drainedEntry` arm of `emitDisposals` reads), and the walker's
    // `unwindIneligible_` verdict declines the registration altogether (the
    // documented residual leak, never a double free). // per §4.9, §28.3,
    // §28.5, v0.363
    if (common::isDrainedEntryClassType(resolvedRt) ||
        common::isDrainedEntryClassType(rt)) {
        Disposal d{slot, nullptr};
        if (!makeDrainedEntryDisposal(d, resolvedRt ? resolvedRt : rt)) return;
        if (!ps->autoDropAtScopeEnd) {
            if (unwindIneligible_.count(static_cast<const void*>(psym))) return;
            d.releaseOnUnwindOnly = true;
        }
        disposeStack_.front().push_back(d);
        return;
    }
    if (!isClassOrInterfaceRef(rt) && !isClassOrInterfaceRef(resolvedRt) &&
        !isBuiltinExceptionTypeRef(rt) && !isBuiltinExceptionTypeRef(resolvedRt))
        return;
    Disposal d{slot, nullptr};
    if (ps->autoDropAtScopeEnd || ps->dischargedByArmTransfer) {
        // §28.3 v0.152 (#1008 Part B): the ownership pass flagged this dropped
        // owned parameter for affine auto-drop — dispose it at method end on
        // BOTH the normal and unwind edges (the null-guarded dynamic dispatch a
        // dropped owned local gets, dynamicDispose). It is a never-moved owner
        // (everDischarged == 0, never reassigned), so the slot holds a live value
        // at method end and is disposed exactly once.
        d.dynamicDispose = true;
    } else {
        // Otherwise an `owned` parameter is auto-disposed only on the exception-
        // unwind path (the param is discharged on the normal path). The walker
        // taints the parameter as unwinding-INELIGIBLE when it sees what looks
        // like a consume of the slot; if the actual transfer nulls the slot
        // (`buildOrderedArgs` for a user method, the explicit-dispose `Dispose()`
        // nulling, etc.), the null-guard catches the double-free — but for a
        // borrow-position "consume" the walker can't structurally distinguish
        // (e.g. `var alias := r;` — K3.13: a borrow, the slot is NOT nulled),
        // bailing here keeps the residual prudent (a leak on the unwind edge,
        // never a double-free). The auto-drop branch above is the #3035 fix
        // path that this guard does NOT cover — a never-discharged owner.
        if (unwindIneligible_.count(static_cast<const void*>(psym))) return;
        d.unwindOnly = true;
    }
    disposeStack_.front().push_back(d);
}

// #383 / §28: a reference TypeRef carrying a vtable — a user class or
// interface (Named, with a class/interface declaration). Such objects are
// disposed dynamically through their own vtable slot 2 (CG35-itable). A built-in
// value type's symbol has kind `Class` too, but its value has no vtable (#10002).
static bool isClassOrInterfaceRef(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration ||
        rt->declaration->isValueBuiltin)
        return false;
    return rt->declaration->kind == ast::TypeDeclKind::Class ||
           rt->declaration->kind == ast::TypeDeclKind::Interface;
}


bool Emitter::usingVarOwnsClassObjectDynamically(const ast::LocalDecl* ld) {
    // (a-1) §17.15 (v0.216, #2098): a binding-ATOM initializer classifies by
    // its peeled BODY (§28.3 producers row; the shared peel). An owned
    // class/interface body — a fresh producer or an owned arm-meet — makes
    // the binding own the atom's value; dispose dynamically (the concrete
    // class is the body's runtime type). A borrow body was flagged
    // usingVarSourceIsBorrow by the ownership pass and never reaches here
    // (registerUsingDisposal returns first); returning false for it anyway
    // keeps this classifier sound on the plain-`var` auto-drop path.
    if (ld->initializer) {
        if (auto* bxInit =
                dynamic_cast<const ast::BindExpr*>(ld->initializer.get())) {
            const ast::Expr* atomBody = common::peelBindAtomToBody(bxInit);
            if (!atomBody) return false;
            bool bodyOwned = isFreshOwnedClassProducer(atomBody);
            if (!bodyOwned &&
                (dynamic_cast<const ast::ConditionalExpr*>(atomBody) ||
                 dynamic_cast<const ast::CaseExpr*>(atomBody)))
                bodyOwned = common::conditionalCaseArmMeetIsOwned(
                    *atomBody, ctx_, [this](const sema::TypeRef* t) {
                        return resolveTypeParamRef(t);
                    });
            if (!bodyOwned) return false;
            const sema::TypeRef* bt = ctx_.exprType(*atomBody);
            return isClassOrInterfaceRef(bt) ||
                   isClassOrInterfaceRef(resolveTypeParamRef(bt));
        }
    }
    // (a) Interface-typed slot. classOfLocal returns the interface symbol but
    // an interface has no disposerFns_ entry; the concrete object behind it
    // still has a vtable, so dispose it dynamically. An interface-typed slot
    // initialized by `new`/factory always holds an owned class instance here
    // (matching the existing class-annotation policy, which disposes a
    // class-typed using var regardless of owned/borrow — see
    // abstract_dynamic_dispose_test's using_var_subclass_disposed_dynamically).
    if (ld->type) {
        const sema::TypeRef* rt = ctx_.resolvedType(*ld->type);
        if (rt && rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
            rt->declaration->kind == ast::TypeDeclKind::Interface)
            return true;
    }
    // (a1) §28.3 / §28.10 (v0.180, #1962): a bare-identifier `owned`-marked binding
    // whose (possibly INFERRED) type is a class or interface — `var y := owned x;`
    // / `using var y := owned x;` where the source is interface-typed and the
    // binding is UNANNOTATED. classOfLocal recovers the interface symbol (which has
    // no disposerFns_ entry), and the initializer is neither a `new`/call/operator/
    // `??`/arm-meet shape (a2/b0..b2 below) nor type-annotated (a above), so every
    // branch missed it and the adopted value LEAKED on the NORMAL path. (The throw
    // edge is covered by unwindOwnedLocalClass's mirror branch.) The marker MOVED
    // the sole owner into this binding (the source is left moved-from and marked
    // unwind-ineligible), so a single dynamic (vtable-slot-2) dispose at scope end
    // is exactly-once. A CLASS-typed source is already disposed by the classOfLocal
    // static path (which returns before this function is reached), so this fires
    // only for the interface / erased-generic case — no double-registration.
    // // per §28.3 v0.180 #1962
    if (ld->initializerHasOwnedMarker && ld->initializer &&
        dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get())) {
        const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
        if (isClassOrInterfaceRef(initTy) ||
            isClassOrInterfaceRef(resolveTypeParamRef(initTy)))
            return true;
    }
    // (a1u) §28.6 / §28.10 (v0.180, #1972): the UNMARKED sibling of (a1) — a
    // bare-identifier binding whose (possibly INFERRED) type is a class or
    // interface and which is UNANNOTATED, with NO `owned` marker on the
    // initializer: `using var y := x;` / `var y := x;` where the source is
    // interface-typed. The ownership pass (handleLocalDecl, using-var adoption
    // block) treats an unmarked `using var y := x;` over an owned source as an
    // adoption: `y`'s state is Owned+implicitDischarge and `x` is moved-from. An
    // INTERFACE-typed owned source has no disposerFns_ entry (classOfLocal returns
    // the interface symbol), so neither the static class-of-local path nor any
    // existing branch of this classifier matched this shape, and the adopted
    // value LEAKED on the NORMAL path at scope end. Register a single dynamic
    // (vtable-slot-2) dispose here — exactly-once, mirroring (a1) without the
    // marker check. The plain-`var` affine auto-drop path in lowerStmt also
    // routes through this function (registerUsingDisposal), so the same fix
    // covers `var y := x;` over an interface-typed owned source. GATED on the
    // source being OWNED — a borrow local (usingVarSourceIsBorrow, set by
    // handleLocalDecl for any named owned-binding read classified Borrowed) or a
    // non-`owned` parameter (modifier != "owned") is a borrow pin (#1274 /
    // #1285), not an adoption, and the disposal the using-var's real owner
    // registers is the sole one. Without this gate, a `using var c := x;` over a
    // Cell-typed BORROW param would re-register a second dispose and double-free
    // (#1274). A CLASS-typed source returns before this function via
    // classOfLocal's static path, so this fires only for the interface / erased-
    // generic case — no double-registration. // per §28.6 #1972 (mirrors #1962)
    if (!ld->initializerHasOwnedMarker && ld->initializer &&
        !ld->type &&
        dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get())) {
        // Source-must-be-owned gate: skip borrow pins.
        bool sourceIsOwned = false;
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                ld->initializer.get())) {
            if (auto* sym = ctx_.exprSymbol(*id)) {
                if (auto* ps = dynamic_cast<sema::ParameterSymbol*>(sym)) {
                    // §28.8: a parameter with the `owned` modifier carries an
                    // obligation; a borrow parameter (no modifier) does not.
                    sourceIsOwned = (ps->modifier == "owned");
                } else {
                    // Local source — handleLocalDecl sets usingVarSourceIsBorrow
                    // whenever the source's tracked state is Borrowed (#1285);
                    // absent or false ⇒ source is Owned and the using-var
                    // adopts. (Fields / statics aren't bare-id sources here.)
                    sourceIsOwned = !ld->usingVarSourceIsBorrow;
                }
            }
        }
        if (sourceIsOwned) {
            const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
            if (isClassOrInterfaceRef(initTy) ||
                isClassOrInterfaceRef(resolveTypeParamRef(initTy)))
                return true;
        }
    }
    // (a2) §28.3 arm-meet (v0.184, #1661): an inferred `using var x := new T()
    // if c else Make();` (both arms fresh owned producers) — an owned-meet
    // if/case initializer. classOfLocal captures no class for an untyped
    // conditional/case initializer (it is neither a NewExpr nor a type
    // annotation), so without this it fell through every branch and leaked.
    // Exactly one arm runs and yields a +1 the caller owns; dispose it once
    // dynamically at scope end. The shared arm-meet predicate is the SAME one
    // the ownership pass consults (producerState), so a borrowed-meet (which
    // pins, usingVarSourceIsBorrow) and a mixed set (rejected in sema) never
    // reach here. A typed owned-meet is disposed by classOfLocal earlier and
    // never reaches this function. // per §28.3
    if (ld->initializer &&
        (dynamic_cast<const ast::ConditionalExpr*>(ld->initializer.get()) ||
         dynamic_cast<const ast::CaseExpr*>(ld->initializer.get())) &&
        common::conditionalCaseArmMeetIsOwned(
            *ld->initializer, ctx_,
            [this](const sema::TypeRef* t) { return resolveTypeParamRef(t); })) {
        const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
        if (isClassOrInterfaceRef(initTy) ||
            isClassOrInterfaceRef(resolveTypeParamRef(initTy)))
            return true;
    }
    // (b) An inferred using var whose initializer is a call returning `owned T`
    // (T a class/interface). §28.10: a borrow return (no `owned`) assumes NO
    // disposal — so only the `owned`-return case registers here. A `new`/
    // class-annotation initializer was already handled by classOfLocal; an
    // interface-annotation by (a). This case covers `using var x := Make();`
    // where `Make(): owned IShape` / `owned Square` and x has no annotation.
    if (!ld->type) {
        // (b0) #910 / §30.5 Pattern B: `using var c := await <expr>`. Awaiting an
        // OwningTask<T> yields an owned T (§30.5); the CallExpr branch below does
        // not match the `await` UnaryExpr, so the owned result leaked. A `using
        // var` of a non-owned value is a sema error, so a class/interface await
        // result here is owned and must be disposed at scope end (synchronously,
        // per the `using` form — `await using` handles its own async disposal).
        if (auto* un = dynamic_cast<const ast::UnaryExpr*>(
                ld->initializer.get())) {
            if (un->op == "await") {
                const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
                if (isClassOrInterfaceRef(initTy) ||
                    isClassOrInterfaceRef(resolveTypeParamRef(initTy)))
                    return true;
            }
        }
        // (b0e) fix #1987 / §17.4 / §28.3 / §28.10: a `using var c := producer()!`
        // — the postfix null-forgiving `!` on a FRESH PRODUCER (a `new T(...)!` or
        // an `owned`-returning call `Make()!`). The `!` on a temporary (NOT a
        // place) carries the +1 ownership through (§17.4: a null-aware operator on
        // a fresh temporary neither borrows from nor disposes a named place; the
        // #1983 producer_bang test pins the field-store sibling), so the using-var
        // ADOPTS the producer's +1 and must dispose at scope end. PostfixBangExpr
        // is invisible to the CallExpr/NewExpr/(b1)/(b2) branches below (they key
        // off those AST shapes directly), so without this the disposal was never
        // registered and the producer leaked (#1987: 16B class block, ASan/LSan).
        // Peel the `!` and recognize the inner producer via the SAME shared
        // discriminant the sibling leak fixes (#1934/#2204) and (b0c)'s `??` RHS
        // consult (isFreshOwnedClassProducer — covers `new T()!` and the
        // `owned`-returning call `Make()!`; the exotic (b2u)/(b2)/(b0b) shapes
        // seldom carry a `!` and are out of this fix's scope). A PLACE `E!` (a
        // bare-id / field read) is a §17.4 borrow — #1983 rejects a place `E!`
        // into an owned sink, and a `using var c := x!` over a tracked borrow is a
        // §28.10 borrow-pin the ownership pass flags usingVarSourceIsBorrow
        // (registerUsingDisposal early-returns before this function is reached),
        // so the peel is gated on isFreshOwnedClassProducer and never enables a
        // double-free of a place. Dispose dynamically through the object's own
        // vtable (the concrete class may differ from the inferred type, as for
        // (b1) below). // per §17.4, §28.3, §28.10, #1987
        if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(
                ld->initializer.get())) {
            // The call of a function value whose return slot is `owned` is such a
            // producer too, as in (b1f) below.
            const auto* invoked =
                dynamic_cast<const ast::CallExpr*>(pb->operand.get());
            const sema::TypeRef* invokedTy =
                invoked && invoked->callee ? ctx_.exprType(*invoked->callee)
                                           : nullptr;
            if (pb->operand &&
                (isFreshOwnedClassProducer(pb->operand.get()) ||
                 (invokedTy && invokedTy->kind == sema::TypeRef::Kind::Function &&
                  invokedTy->funcReturnOwned))) {
                const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
                if (isClassOrInterfaceRef(initTy) ||
                    isClassOrInterfaceRef(resolveTypeParamRef(initTy)))
                    return true;
            }
        }
        // (b0b) #911 / §25: a user-defined binary operator whose `operator OP`
        // returns `owned T` — `using var c := a + b`. The initializer is a
        // BinaryExpr, not a CallExpr, so the call branch below missed it and the
        // owned operator result leaked. Sema sets the BinaryExpr's exprSymbol to
        // the operator MethodSymbol; its OperatorDecl carries returnOwned.
        if (dynamic_cast<const ast::BinaryExpr*>(ld->initializer.get())) {
            if (auto* ms = dynamic_cast<sema::MethodSymbol*>(
                    ctx_.exprSymbol(*ld->initializer))) {
                // fix #3189 (family M2 of umbrella #3152): both-sources marker
                // read, `ms->isOperator` standing in for the old decl-kind
                // cast. Measured: `using var c := a + b` over an IMPORTED
                // `operator +(): owned Cell` left the result AND the
                // intermediate live (live count 2) where the single-module
                // twin returned to 0.
                const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
                if (ms->isOperator && sema::methodReturnsOwned(*ms, ctx_) &&
                    (isClassOrInterfaceRef(initTy) ||
                     isClassOrInterfaceRef(resolveTypeParamRef(initTy))))
                    return true;
            }
        }
        // (b0c) #1029 / §28.3: built-in `??` (NullCoalescing) with a fresh
        // owned-class RHS — mirrors producerState/unwindOwnedLocalClass. The
        // BinaryExpr has no sema MethodSymbol (built-in `??`) so (b0b) missed it.
        // Gated on isFreshOwnedClassProducer(RHS) so a borrow-RHS `??` (no owned
        // result) never registers a disposal. // per §28.3
        if (auto* be = dynamic_cast<const ast::BinaryExpr*>(
                ld->initializer.get())) {
            if (be->op == "??" && be->right &&
                isFreshOwnedClassProducer(be->right.get())) {
                const sema::TypeRef* initTy = ctx_.exprType(*ld->initializer);
                if (isClassOrInterfaceRef(initTy) ||
                    isClassOrInterfaceRef(resolveTypeParamRef(initTy)))
                    return true;
            }
        }
        if (auto* call = dynamic_cast<const ast::CallExpr*>(
                ld->initializer.get())) {
            if (call->callee) {
                // (b1) User method with returnOwned: the MethodSymbol exists and
                // its MethodDecl declares `owned` on the return.
                // §28.10 / #707: for imported methods ms->decl is null (the
                // ModuleLoader attaches no AST MethodDecl); the owned-return
                // flag lives in SemaContext::importedReturnOwned_.  Fall back
                // to that when md is absent — but ONLY when importedReturnOwned
                // is true (a borrow return must NOT be disposed).
                auto* ms = dynamic_cast<sema::MethodSymbol*>(
                    ctx_.exprSymbol(*call->callee));
                if (ms) {
                    // fix #3189 (family M2 of umbrella #3152): the
                    // hand-rolled both-sources disjunction is now
                    // `sema::methodReturnsOwned` — the same decision, in one
                    // place. `md` stays live below for the #1499 static-factory
                    // body scan, which genuinely needs the AST node.
                    // SEAM-ACCESSOR: local-path cast; the imported case is
                    // handled via sema::methodReturnsOwned just below
                    // (same #3189 pattern as `Emitter::lowerLocalDecl`); `md` is
                    // only used
                    // later for a LOCAL-only concern. #3152
                    auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
                    bool isOwned = sema::methodReturnsOwned(*ms, ctx_);
                    // §28.10 / §14.2 (sweep #6): the return type may be a bare
                    // generic type PARAMETER `T` (declaration==null), e.g.
                    // `Make(): owned T` in a generic class. isClassOrInterfaceRef
                    // rejects it, so `using var x := Make()` leaked the owned T.
                    // In the per-instantiation specialization (where this disposal
                    // is registered) the active substitution resolves T to its
                    // concrete type — accept it when that resolves to a class /
                    // interface (a value-typed T resolves to a non-reference and
                    // correctly stays unregistered).
                    const sema::TypeRef* initTy =
                        ctx_.exprType(*ld->initializer);
                    if (isOwned &&
                        (isClassOrInterfaceRef(initTy) ||
                         isClassOrInterfaceRef(resolveTypeParamRef(initTy))))
                        return true;
                    // (b2u) §28.3 "Factory methods and sourceless returns" /
                    // Appendix C.3 (fix #1499): an unannotated STATIC method
                    // whose EVERY return is a fresh owned producer is treated as
                    // OWNED by the caller — so a `using var x := Make();` (or a
                    // plain `var` the ownership pass flagged autoDropAtScopeEnd)
                    // actually disposes at codegen. Mirrors the sema
                    // producerState classification (Ownership.cpp) exactly (same
                    // callee AST, same expr-type map — only the ignored resolver
                    // differs), so sema and codegen never diverge. Without this,
                    // sema would classify the value Owned (auto-drop warning
                    // fires) while codegen registered no disposal — a leak
                    // surviving a sema-only fix. A borrow-returning static
                    // method (`Get() => _shared`) fails the every-return-fresh
                    // check → returns false → `using var r := Get()` disposes
                    // NOTHING (§28.10; the prior fix's double-free regression).
                    if (md && !isOwned &&
                        common::staticFactoryReturnsFreshOwned(
                            *md, initTy, ctx_,
                            [this](const sema::TypeRef* t) {
                                return resolveTypeParamRef(t);
                            }))
                        return true;
                }
                // (b1f) #1290 / §27.1: the callee may be a FUNCTION-TYPED VALUE
                // (a local or field) whose declared return slot carries `owned`
                // — `mk: () -> owned Res; using var x := mk()`. Its callee is an
                // ordinary value, not a MethodSymbol, so (b1) missed it and the
                // owned result leaked even under `using var`. Detect it by the
                // callee's function type's funcReturnOwned flag; register a
                // dynamic dispose when the result is a class/interface (a
                // value-typed owned return has no heap disposal obligation and
                // stays unregistered).
                if (const sema::TypeRef* cty = ctx_.exprType(*call->callee)) {
                    if (cty->kind == sema::TypeRef::Kind::Function &&
                        cty->funcReturnOwned) {
                        const sema::TypeRef* initTy =
                            ctx_.exprType(*ld->initializer);
                        if (isClassOrInterfaceRef(initTy) ||
                            isClassOrInterfaceRef(resolveTypeParamRef(initTy)))
                            return true;
                    }
                }
                // (b2) fix #642/#643: builtin collection Pop* methods (PopLast,
                // PopFirst, PopAt, PopValue) transfer ownership of a class element
                // to the caller (§4.5/§4.7/§4.9).  These are BUILTIN methods —
                // sema never sets an exprSymbol on their MemberAccessExpr callee
                // (ctx_.exprSymbol returns null), so (b1) above misses them.
                // Detect by the method name on the callee MemberAccessExpr when
                // the sema result type is a class/interface with a registered
                // disposer (all local classes + imported public classes are in
                // disposerFns_; the guard catches any gap in e.g. a compiler
                // extension that synthesises a class without the normal
                // declaration pipeline).  The dynamicDispose path in emitDisposals
                // dispatches through vtable slot 2 (Dispose) — declareVtables Pass
                // D installs the compiler-generated `bz$T$Dispose` for EVERY local
                // class (including those with no user destructor), so slot 2 is
                // always non-null for a class that's in disposerFns_.
                // fix #4616 (§28.3 / §14.1 / §14.4, v0.307): resolve the
                // result type through the ACTIVE MONOMORPHIZATION before
                // classifying it. `OwningStack<T>.Pop()` declares `owned T`
                // (stdlib §4.11), so inside a generic body the call's sema
                // type is the placeholder `T` — a `Named` TypeRef with a null
                // `declaration` — which `isClassOrInterfaceRef` rejects and
                // whose `->declaration` is null for the disposer lookup two
                // lines down. This arm was the ONLY one in this classifier
                // that tested the raw `exprType` with no
                // `|| isClassOrInterfaceRef(resolveTypeParamRef(...))`
                // companion (every other arm — (a1), (a1u), (a2), (b0),
                // (b0b), (b0c), (b0d), (b1), (b1f) — already carries one), so
                // a `using var top := l.Pop();` in a generic body registered
                // NO disposal at all and the popped object leaked: measured
                // 0/100 destructor runs against 100/100 for the non-generic
                // `OwningStack<Res>` twin. §3.6 makes the element category a
                // DERIVED property of the type and §14.4 fixes the owning
                // family's class/interface restriction at the INSTANTIATION,
                // so the classification that governs here is the one at the
                // substitution, not at the generic declaration; §14.1's
                // monomorphization is what makes it concrete at the point
                // this disposal is registered. `resolveTypeParamRef` returns
                // its argument unchanged when there is no active substitution
                // (or the head is not a bound parameter), so the concrete
                // path is byte-identical. Same root cause and same shape as
                // fix #4596 in `elementPolicyFor`, a different path: that one
                // governs a collection's ELEMENT slots, this one the
                // `using var` local's own scope-end disposal.
                const sema::TypeRef* eTy =
                    resolveTypeParamRef(ctx_.exprType(*ld->initializer));
                if (isClassOrInterfaceRef(eTy)) {
                    // §2.14 / §4.5 / §4.11 / §29.1 (#550/#642/#746/#1349): the
                    // builtin owned-TRANSFER calls (Pop/Dequeue on owning
                    // stacks/queues, PopLast/PopFirst/PopAt/PopValue,
                    // T.Deserialize, TakeCurrent on owning enumerators) —
                    // recognized by name + owning receiver in the shared
                    // isBuiltinOwnedTransferCall (also used by
                    // unwindOwnedLocalClass for the plain-var forms). A
                    // BORROWING receiver (`Stack<T>.Pop(): T`, stdlib §4.11)
                    // fails this predicate, so resolving the parameter above
                    // cannot widen a borrow into an owned slot.
                    if (isBuiltinOwnedTransferCall(*call)) {
                        // Only register if the element class has a disposer
                        // (vtable slot 2 non-null).  Interface-typed results
                        // always dispatch dynamically and always have a vtable,
                        // so treat them as having a disposer too.
                        if (eTy->declaration) {
                            bool hasDisposer =
                                disposerFns_.find(eTy->declaration) !=
                                disposerFns_.end();
                            bool isIface =
                                eTy->declaration->kind ==
                                ast::TypeDeclKind::Interface;
                            if (hasDisposer || isIface)
                                return true;
                        }
                    }
                }
            }
        }
    }
    // (b0d) §28.3 / #1250: `using var r := t.Result` where `t : OwningTask<T:class>`.
    // The synchronous .Result property on OwningTask<T> extracts the owned T from the
    // task's result buffer and transfers ownership to the caller (§30.3 / §30.5).
    // The initializer is a MemberAccessExpr (not a CallExpr or UnaryExpr await), so
    // cases (b0)/(b1) above missed it; no type annotation, so (a) missed it too.
    // Dispose dynamically through the object's vtable (concrete type may differ from
    // the declared T if T is an interface). This is safe: the alloca is stored with
    // the loaded class pointer in the `result.ok` basic block (established by
    // lowerExpr(tcs.Task.Result) before lowerLocalDecl registers the disposal), and
    // the dynamic dispose null-guards the load — the `result.fault` path bypasses
    // the inner `do` block entirely and never triggers this disposal.
    //
    // fix #8131 (§28.3 / §30.3 / §7.5, v0.355): the SAME read spelled with the
    // null-conditional `?.` (`using var r := t?.Result`) is a DIFFERENT AST node
    // (ast::NullCondMemberExpr), so the MemberAccessExpr test below missed it and
    // the TRANSFERRED result was never discharged at scope end — it leaked
    // (MEASURED: 16 B per read; 1600 B over a 100x loop under ASan/LSan; the
    // `?.` read itself was correct after #7896/#7981, so the leak is the whole
    // defect). §30.3's transfer rule is SPELLING-INDEPENDENT — reading `Result`
    // on a COMPLETED OwningTask in an owned-consuming position transfers
    // ownership exactly like `await`, whichever spelling performs the read — and
    // §7.5 makes the `?.` read yield the NULLABLE of the member type, so the
    // slot holds a null pointer when the receiver is null. The dynamic-dispose
    // path NULL-GUARDS its load, so the disposal is skipped exactly on that
    // path (a null receiver disposes nothing) and fires exactly once otherwise.
    // The `?.` lowering (LlvmBackend_Exprs.cpp, fix #7896/#7981) routes the read
    // through the SAME `.` lowering over a synthetic MemberAccessExpr, so the
    // `bz_task_take_result` drain that keeps the task's own disposal from
    // double-freeing the transferred value runs on this spelling too.
    //
    // fix #8137 (§30.3 / §28.3, v0.355): the READ ITSELF is now the SHARED
    // fact (`common::owningTaskResultReadOwnsClassResult`, the resolver form
    // of the fact whose CLASSIFICATION form the ownership pass's
    // `producerState` consults to classify the read as an OWNED transfer;
    // this arm runs only for a local that pass already stamped, so the
    // resolver decides HOW to dispose, never WHETHER — fix-forward #8137,
    // second round). Before this, codegen and the ownership pass each
    // carried their OWN copy of "is this a `Result` read of an OwningTask whose
    // result is a class?" — and the copies had DIVERGED in EFFECT: the
    // ownership pass classified the read as a BORROW, so a plain
    // `var c := t.Result` was never flagged for auto-drop and this arm (which
    // only runs for a local the ownership pass flagged) never fired for it.
    // One fact, one home: the classification and the disposal registration now
    // read the same predicate and cannot drift.
    // // per §30.3, §28.3, v0.355, #8137
    if (!ld->type &&
        common::owningTaskResultReadOwnsClassResult(
            ld->initializer.get(), ctx_,
            [this](const sema::TypeRef* t) { return resolveTypeParamRef(t); }))
        return true;
    return false;
}


bool Emitter::usingVarOwnsBuiltinException(const ast::LocalDecl* ld) {
    // #405 / §28.10 / §31.1: the `using var` owns a BUILTIN exception object
    // (Exception or a §31.4 subtype). Recognize it from the declared type, a
    // `new <builtin-exception>(...)` initializer, or the initializer's resolved
    // type. A built-in exception is an owned heap class instance; its block must
    // be reclaimed at scope end (dispatch is dynamic, vtable slot 2, CG35-itable).
    if (ld->type && isBuiltinExceptionTypeRef(ctx_.resolvedType(*ld->type)))
        return true;
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
        if (ne->type && isBuiltinExceptionTypeRef(ctx_.resolvedType(*ne->type)))
            return true;
    }
    if (ld->initializer &&
        isBuiltinExceptionTypeRef(ctx_.exprType(*ld->initializer)))
        return true;
    // §38.4 (v0.387): an imported field's type carries the name alone. `move` empties
    // that field too, so the local is the only owner of the value.
    if (ld->initializer && common::producesFreshOwnedValue(*ld->initializer, ctx_) &&
        isBuiltinExceptionHead(ctx_.exprType(*ld->initializer)))
        return true;
    return false;
}


bool Emitter::usingVarIsMovedClassObject(const ast::LocalDecl* ld) {
    // #383 / §28.8.1: `using var u := move <expr>` — the moved value is owned
    // and discharged at scope end, in a destructor body too: the field is empty
    // there as well (§38.4, v0.387).
    // §36.4: `(move h.F)!` and a join whose arms move or mint hand over an owned
    // value as `move h.F` does.
    if (!common::producesFreshOwnedValue(*ld->initializer, ctx_) ||
        movesLocalUnderWrapper(ld->initializer.get(), ctx_))
        return false;
    // The moved value's type is the field/slot element type; require a
    // class/interface object (records and value types free their own storage
    // and never reach the dynamic-dispose path).
    const sema::TypeRef* rt = ctx_.exprType(*ld->initializer);
    if (isClassOrInterfaceRef(rt)) return true;
    // #572 / §28.3 / §14.1: `using var x := move item` where `item` has a
    // generic-type-parameter type (declaration == nullptr, single-part name).
    // The raw TypeRef has no declaration so isClassOrInterfaceRef returns false.
    // Resolve through subst_.semaTypes() to the concrete substituted TypeRef
    // and test it instead.  Ownership has already transferred from `item` to
    // `x` via move (§28.8.1); registering disposal on `x` only, not on `item`,
    // avoids double-dispose.
    if (rt && rt->kind == sema::TypeRef::Kind::Named &&
        rt->declaration == nullptr && !subst_.semaTypes().empty() &&
        rt->astNode && rt->astNode->name &&
        rt->astNode->name->parts.size() == 1) {
        auto it = substSemaFind(rt);
        if (it != subst_.semaTypes().end())
            return isClassOrInterfaceRef(it->second);
    }
    return false;
}


bool Emitter::usingVarIsDrainedOwningElement(const ast::LocalDecl* ld) {
    // #990 / §4.5 / §14.2: `using var _ := item` where `item` is the loop
    // variable of `for var item in coll.Drain()` over an OWNING sequence
    // collection (OwningArray/Stack/Queue/LinkedList).  Such an element is a class
    // object with a vtable by the stdlib invariant (owning collections hold only
    // class elements).  In the GENERIC TEMPLATE body the element's static type is
    // the unresolved type parameter `T` (declaration == null,
    // subst_.semaTypes() empty), so classOfLocal cannot recover a concrete
    // class and the static- disposal path misses it — the drained element would
    // leak.  Recognise this shape and route it to the dynamic (vtable-slot-2)
    // dispose so it discharges exactly once.  The concrete (non-generic) case
    // is already handled by classOfLocal returning the element's declaration
    // before this is reached.
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get());
    if (!id) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc) return false;
    auto* fs = dynamic_cast<const ast::ForStmt*>(loc->decl);
    if (!fs || !fs->iterable) return false;
    // The iterable must be a `.Drain()` call on one of the four owning sequence
    // collections (the same shape lowerOwnedSeqDrainFor accepts).  Excludes the
    // OwningDictionary drain (its loop var is a DrainedEntry, handled separately)
    // and the borrowing collections (which yield borrows, not owned elements).
    auto* ce = dynamic_cast<const ast::CallExpr*>(fs->iterable.get());
    if (!ce) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(ce->callee.get());
    if (!ma || ma->member != "Drain" || !ma->target) return false;
    const sema::TypeRef* ct = ctx_.exprType(*ma->target);
    if (!ct || ct->kind != sema::TypeRef::Kind::Named) return false;
    std::string_view cn;
    if (ct->astNode && ct->astNode->name && !ct->astNode->name->parts.empty())
        cn = ct->headName();
    else if (!ct->importedName.empty())
        cn = ct->importedName;
    return cn == "OwningArray" || cn == "OwningStack" ||
           cn == "OwningQueue" || cn == "OwningLinkedList";
}


const sema::TypeRef* Emitter::collectionTypeOfLocal(const ast::LocalDecl* ld) {
    // #362: recover the local's resolved collection TypeRef (with generic args).
    // Prefer the declared type, then a `new` initializer's type, then the
    // initializer's inferred expression type.
    if (ld->type) {
        if (auto* rt = ctx_.resolvedType(*ld->type))
            if (isCollectionTypeName(rt)) return rt;
    }
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
        if (ne->type) {
            if (auto* rt = ctx_.resolvedType(*ne->type))
                if (isCollectionTypeName(rt)) return rt;
        }
    }
    if (ld->initializer) {
        if (auto* rt = ctx_.exprType(*ld->initializer))
            if (isCollectionTypeName(rt)) return rt;
    }
    return nullptr;
}

// fix #2630 / §28.5 / §28.11 / stdlib §4.3: recover the local's resolved
// list-interface TypeRef (IReadOnlyList<T>/IList<T>/IOwningList<T>) — the
// erased-interface twin of collectionTypeOfLocal. Mirrors its shape: prefer
// declared type, then initializer's expression type. Accepts a declaration-
// less Named TypeRef (the synthesized interface head — see ExprTypecheck.cpp
// `makeBuiltin`), which is exactly what the spec's interface-upcast sites
// (`OwningArray<T>` / `Array<T>` returned as `IReadOnlyList<T>`) produce.
// A USER-DECLARED type implementing one of these interfaces (a `class MyC:
// IReadOnlyList<T>`) is REJECTED here — isListInterfaceName checks
// rt->declaration — so the dynamic-backing path only runs for genuine
// list-interface heads, not user-class instances of them.
const sema::TypeRef* Emitter::listInterfaceTypeOfLocal(const ast::LocalDecl* ld) {
    if (ld->type) {
        if (auto* rt = ctx_.resolvedType(*ld->type))
            if (isListInterfaceName(rt)) return rt;
    }
    if (ld->initializer) {
        if (auto* rt = ctx_.exprType(*ld->initializer)) {
            if (isListInterfaceName(rt)) return rt;
            // §38.4 (v0.387): what `move` took out of an imported field, whose
            // type carries the name without a node.
            const std::string_view head = builtinTypeName(rt);
            if ((head == "IList" || head == "IReadOnlyList" || head == "IOwningList") &&
                common::producesFreshOwnedValue(*ld->initializer, ctx_))
                return rt;
        }
    }
    return nullptr;
}


// fix-forward #9461 / §28.3 / §28.10 / §28.11 (v0.360): the four questions
// `registerUsingDisposal` asks for a COLLECTION binding — the concrete
// array-backed names (`collectionTypeOfLocal`), the LIST interface heads
// (`listInterfaceTypeOfLocal`), the LINKED LIST family (`linkedListTypeOfLocal`)
// and the DICTIONARY family (`dictTypeOfLocal`). A binding that answers one of
// them registers a collection disposal of its own.
//
// The three COLLECTION-INTERFACE heads (ICollection / IReadOnlyCollection /
// IOwningCollection) answer NONE of them: they are the one collection family
// with no disposal of its own — the collection arms do not reach them and the
// value's runtime backing is erased behind the head — so a value held by such
// a binding is disposed by the SOURCE's §28.3.10 cover alone.
//
// The binding-position `move` transfer asks this before it disarms the source's
// cover (see `lowerLocalDecl`): the null is only sound when the destination
// takes the obligation over. per §28.3, §28.11
bool Emitter::bindingTakesCollectionDisposal(const ast::LocalDecl* ld) {
    if (!ld) return false;
    return collectionTypeOfLocal(ld) || listInterfaceTypeOfLocal(ld) ||
           linkedListTypeOfLocal(ld) || dictTypeOfLocal(ld);
}


// #465 / §15.4 / stdlib §4.4–§4.5: materialize a sequence collection literal
// `[e1, …, en]` into a fresh heap collection whose target type is an array-backed
// heap collection (Array<T> / OwningArray<T> / Stack / OwningStack / Queue /
// OwningQueue). Reuses the SAME runtime construction the `new Array<T>()` path
// emits (bz_array_alloc) and the SAME element store the `.Add(...)` path emits
// (bz_array_add) — so a literal-built array is byte-for-byte identical to one
// built by `new` + `.Add`. Textual element order maps to the array's natural
// construction order (§15.4): Array/OwningArray index 0 = first element; Stack
// last element on top; Queue first element at the front — all achieved by adding
// in textual order to the bz_array_t (which append-stores), matching each type's
// runtime Pop/Dequeue contract. Set/OwningSet are NOT handled here (they are
// hash-backed with dedup, allocated via bz_dict_alloc_generic — a separate
// path); this helper returns null for them so the caller can fall back.
llvm::Value* Emitter::materializeHeapCollectionLiteral(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* collTy) {
    // fix #9579 (§28.3's consume table K3.1 / §28.3.4's owned-local-read row
    // / §15.4 / §28.11, v0.360): null the slot of every element an
    // OWNING-family literal's slot CONSUMED, once the collection is
    // materialized.
    //
    // The OWNERSHIP PASS records the consume on the literal itself
    // (`ast::CollectionLiteralExpr::elementsConsumed`, parallel to
    // `elements`): at an owning-collection slot — a marker-free
    // OWNED-CONSUMING position (§28.3's consume table, row K3.1: "store into
    // an `owned` field or owning-collection slot ... | none — the declared
    // slot announces (marker-free) | **moved-from**") — an UNMARKED read of a
    // named owned binding TRANSFERS ownership out of the binding
    // (§28.3.4's owned-local-read row: "In an **owned-consuming position**,
    // the read transfers ownership out of `x`"), and the collection's cascade
    // disposes the element exactly once (§28.11's element-slot policy, the
    // owned column).
    //
    // The binding's slot must be nulled HERE, because the binding's OWN
    // scope-end free is a free of that slot: with the slot still holding the
    // element, the binding's free and the collection's cascade dispose the
    // same object twice (measured: an AddressSanitizer heap-use-after-free in
    // `bz$elemDispose`). With the slot nulled, the binding's free is a no-op
    // and the collection's cascade is the only disposer.
    //
    // THIS WRAPPER is the ONE place the nulling happens, for EVERY position
    // the literal is materialized at — the local declaration, a call argument,
    // a `return`, a field store — because every one of them materializes the
    // literal through this function (or through `materializeHeapDictLiteral`,
    // which has its own wrapper). The ownership pass's record and this
    // nulling are ONE record with two readers, so they cannot disagree.
    //
    // The nulling is `nullOwningLiteralConsumedSlots` — the SAME helper the
    // owning-collection `.Add` / `.Insert` / indexer-set paths use for the
    // same K3.1 consume — so the eligibility rules (a plain `var` owned local
    // or an `owned` parameter) and the nulling mechanics are the same.
    //
    // per §28.3, §28.3.4, §15.4, §28.11, v0.360, #9460, #9579
    llvm::Value* v = materializeHeapCollectionLiteralImpl(cl, collTy);
    if (v) nullOwningLiteralConsumedSlots(cl);
    return v;
}

llvm::Value* Emitter::materializeHeapCollectionLiteralImpl(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* collTy) {
            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!cl || cl->isDict || !collTy) return nullptr;
    noteFnAtObjectLiteral(*cl, collTy);   // #5978: see `fnAtObject_`

    // §15.4 (R39): the empty literal `[]` parses as a NON-dict
    // CollectionLiteralExpr (the empty form is syntactically ambiguous), but
    // with a Dictionary<K,V>/OwningDictionary<K,V> target it must construct an
    // empty dictionary. Delegate to the dict materializer. Without this the
    // ordered-collection path below returns null for a dict target (it is not
    // an isCollectionTypeName), leaving the local/field slot uninitialized — a
    // `using var d: Dictionary<…> := []` then free()s a garbage pointer
    // (SIGABRT). Every empty-`[]` site calls this helper first, so this single
    // delegation also covers field initializers and `return []`.
    if (cl->elements.empty() && cl->keys.empty() && isDictTypeName(collTy))
        return materializeHeapDictLiteral(cl, collTy);

    // fix #2957 (§15.4.1, v0.240): a USER-DEFINED target type that opts into
    // the literal protocol via a static `FromCollectionLiteral` factory —
    // §15.4.1's two recognized signatures (ReadOnlyArraySpan<U> borrowing
    // form, owned OwningArray<U> owning form). Intercepted BEFORE the
    // `!isCollectionTypeName(collTy)` guard below because user types have
    // rt->declaration != null (the #2997 empty-moduleName split: a real
    // declaration means NOT a builtin) so the name-based collection check
    // declines them; without this interception the local-decl / field-init /
    // return / call-argument arms fall through to the inline-array GEP path
    // on a bare-`ptr` slot and the LLVM verifier aborts on the resulting
    // malformed GEP. The materializer emits the static factory call and
    // returns the `owned C<U>` it produces; the four positional arms reuse
    // their existing slot-allocation + disposal-registration logic with no
    // further changes (the result is a bare `ptr`, exactly the shape of a
    // built-in `Array<T>` materialization).
    if (collTy->declaration) {
        if (llvm::Value* userVal = materializeUserTypeCollectionLiteral(cl, collTy))
            return userVal;
        // materializeUserTypeCollectionLiteral returned null → the user type
        // has no recognized `FromCollectionLiteral` signature. Fall through
        // so the inline-array GEP path catches the genuine bug case (the
        // type was admitted by sema's §15.4 closed list but has no
        // recognized lowering). That fall-through ICE is loud, not silent —
        // exactly the failure mode the issue's repro measures, so a future
        // spec gap (e.g. a §15.4.1 third form) is immediately visible.
    }

    // §4.6/§4.7 (#738): LinkedList<T>/OwningLinkedList<T> are bz_llist_t-backed,
    // not bz_array_t — and isCollectionTypeName deliberately EXCLUDES them, so
    // handle the literal here (before that guard) via bz_llist_alloc +
    // bz_llist_add_last, exactly what `new LinkedList<T>()` + `.AddLast(e)` emit.
    // Otherwise the literal fell through to the inline-array GEP path and the
    // LinkedList consumers (.Count, scope-end disposal) misread a bz_array_t* as
    // a bz_llist_t* — a runtime free() of an invalid pointer (empty `[]`) or a
    // malformed element GEP (non-empty).
    if (isLinkedListTypeName(collTy)) {
        const sema::TypeRef* er =
            (!collTy->genericArgs.empty()) ? collTy->genericArgs[0] : nullptr;
        // fix #2686 / §15.4 / §28.9 / §28.11: take the list's +1 on a string
        // element, exactly as the Array/Stack/Queue arm below (`litIsStrArr`)
        // and `.AddFirst`/`.AddLast`/`.AddBefore`/`.AddAfter`
        // (LlvmBackend_Calls3.cpp, `llIsStrElem`) now do. A borrowing
        // `LinkedList<string>` co-owns its elements per §28.11's element-slot
        // table, and the disposal side already released one
        // (buildCollectionTempDisposal / patternAResultCollectionDisposer) — this
        // literal arm was one of the five insert paths that never took it, so a
        // literal in call-argument position (which becomes an owned temp)
        // double-freed the string. OwningLinkedList is excluded (owned element =
        // transfer, Value row in elementPolicyFor); a fresh +1 producer
        // TRANSFERS rather than double-retaining.
        //
        // fix #9107 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate is
        // GONE — §3.6's *Nullable forms* rule reads the element category of a
        // `V?` as `V` (nullability stripped), so a `string?` element is the
        // same §28.11 *runtime-managed reference* row as a `string` one and
        // the list co-owns it exactly like `LinkedList<string>` does.
        //
        // fix-forward #9100 / §3.6 rule 2 / §28.11 (v0.359): the test reads
        // the SUBSTITUTED element type (`slotStringTestElementType` — the
        // linked list is a paired kind), as the list's free does.
        const sema::TypeRef* erStr = slotStringTestElementType(collTy, er);
        bool llitIsStrElem =
            erStr &&
            erStr->kind == sema::TypeRef::Kind::Primitive &&
            erStr->primitive == sema::PrimitiveType::String &&
            !common::isOwningPrefixedName(collTy->headName()) &&
            elementPolicyFor(er, /*owning=*/false).cat ==
                ElementPolicy::Category::RuntimeManaged;
        llvm::Type* elTy = er ? lowerTypeRef(er) : i32();
        int64_t es = collectionElemSize(collTy);
        auto* allocFn = runtime_.declare("bz_llist_alloc", ptrTy(), {i64()});
        llvm::Value* ll =
            builder_.CreateCall(allocFn, {builder_.getInt64(es)}, "clit.ll");
        // fix #6519 (§28.11 / stdlib §4.7, v0.338): the SECOND `bz_llist_alloc`
        // construction site, and the one the array family's #2635 pass had to
        // chase down separately — a stamp living at only one construction site
        // is an invariant nothing enforces. Same pairing rationale as the
        // `new` arm in LlvmBackend_Exprs2.cpp. `owning` is the concrete head
        // test, so a borrowing `LinkedList<T>` literal is never tagged and
        // keeps the calloc-zeroed NULL header.
        stampOwningLlistElemDisposer(ll, er,
                                     common::isOwningPrefixedName(
                                         collTy->headName()));
        // #10583 (§28.9 / §28.11, v0.361): a `LinkedList<Object>` literal pairs
        // the function values it holds (stamped while still empty), exactly as
        // the array-backed `Array<Object>` literal does (lane C).
        emitLlistObjFnStamp(ll, collTy);
        // fix #8533 (§28.5 / §28.11, v0.357): the erased-disposal record.
        stampErasedDisposalRecord(ll, collTy, /*onlyIfUnset=*/false);
        auto* addFn = runtime_.declare("bz_llist_add_last", ptrTy(),
                                       {ptrTy(), ptrTy(), i64()});
        for (const auto& elemPtr : cl->elements) {
            if (!elemPtr) continue;
            llvm::Value* ev = nullptr;
            // fix #2660: shared dispatcher (see the Array branch below) so a
            // nested DICTIONARY element of a LinkedList literal materializes
            // too, not only a nested sequence element. // per §15.4
            if (auto* nested = dynamic_cast<const ast::CollectionLiteralExpr*>(
                    elemPtr.get())) {
                if (er) ev = materializeCollectionLiteralForArg(nested, er);
            }
            // fix #10589 (§15.4 / §5.1, v0.361): at the TARGET element type —
            // a RE-PARSED imported element carries no semantic type, so
            // `lowerExpr` would truncate it before the §5.1 conversion saw
            // it. Same helper as the Array branch below.
            if (!ev) ev = lowerCollectionElementAtTargetType(*elemPtr, er);
            if (!ev) {
                // #1386: ICE — lowerExpr returned null for a LinkedList
                // literal element after nested-literal materialization also failed.
                ctx_.diagnostics().report(
                    Severity::Error, elemPtr->span.begin,
                    "internal: lowerExpr returned null for LinkedList "
                    "collection literal element — #1386");
                continue;
            }
            if (er && isNullableValueTy(er)) {
                llvm::StructType* expected = nullableValueStructTy(er);
                if (expected && ev->getType() != expected)
                    ev = ev->getType()->isPointerTy()
                             ? liftBarePointerToNullableValue(er, ev)  // fix #8298: a token handle is present
                             : wrapNullableValue(er, ev);
            } else if (ev->getType() != elTy) {
                ev = coerceNumericToType(ev, elTy, isUnsignedTargetExpr(*elemPtr));
            }
            if (llitIsStrElem && !isPlusOneStringProducer(elemPtr.get()))
                refs_->emitStringRetain(ev);   // fix #2686
            llvm::AllocaInst* slot = entryAlloca(ev->getType());
            builder_.CreateStore(ev, slot);
            builder_.CreateCall(addFn, {ll, slot, builder_.getInt64(es)});
            // #10583 (§28.9 / §28.11, v0.361): a fresh producer's reference
            // becomes the stamped `LinkedList<Object>` slot's — the array
            // literal's lane-C hand-off, for the node-backed family.
            emitLlistObjFnStoreHandoff(ll, followManaged(ManagedValue{}, ev), collTy, elemPtr.get());
        }
        return ll;
    }

    if (!isCollectionTypeName(collTy)) return nullptr;
    // Dispatch Set/OwningSet to the dedicated hash-backed materializer (they use
    // bz_dict_alloc_generic + bz_dict_set_gen, not the array path below).
    // fix #5328 item 3 (§15.4, v0.313): the previous name lookup read
    // `collTy->astNode` directly, which is null for an IMPORTED formal's TypeRef
    // (the wire carries the name on `importedName` instead). An imported
    // `Set<int>` formal therefore fell through to the array path, the literal
    // was stored as a bz_array_t* with no deduplication, and the callee saw 3
    // elements where the same-module twin (§15.4: "duplicates are collapsed")
    // saw 2. Use builtinTypeName which consults both astNode and importedName.
    std::string_view name = builtinTypeName(collTy);
    if (name == "Set" || name == "OwningSet")
        return materializeHeapSetLiteral(cl, collTy);

    // Element type + byte size, computed exactly as the `new` / `.Add` paths do
    // (collectionElemSize reads genericArgs[0]); both sides agree on the layout.
    const sema::TypeRef* elemRef =
        (!collTy->genericArgs.empty()) ? collTy->genericArgs[0] : nullptr;
    int64_t esz = collectionElemSize(collTy);

    // Allocate the bz_array_t (same call lowerNew emits for `new Array<T>()`).
    // Capacity is sized to the literal length (min 16, matching the default).
    int64_t cap = std::max<int64_t>(16, (int64_t)cl->elements.size());
    auto* allocFn = runtime_.declare("bz_array_alloc", ptrTy(), {i64(), i64()});
    llvm::Value* arr = builder_.CreateCall(
        allocFn, {builder_.getInt64(esz), builder_.getInt64(cap)}, "clit.arr");
    stampBuiltinTypeDesc(arr, collTy);  // fix #6776 (§8.2): the type tag
    // fix #2635 (#2608 residual) / §28.11 / stdlib §4.3: a COLLECTION-LITERAL
    // -constructed owning array is an owning array like any other, but #2608
    // stamped the element disposer only at the `new` arm in lowerNew, so an
    // `OwningArray<Cell>` built here reached an erased list-interface `owned`
    // field with a NULL header disposer and leaked its elements. Confirmed
    // mechanically: `32 byte(s) leaked in 2 allocation(s)`, both frames the
    // literal's enclosing method, with the bz_array_t backing itself correctly
    // freed.
    //
    // LEAK1: the same reasoning applies to BORROWING collection literals with
    // owned elements (class/interface/Shared<T>/Weak<T>). A borrowing
    // `Array<Rec> := [new Rec(), ...]` takes ownership of each class element
    // from its producer (§28.11 element-slot table: borrowing family, class
    // element → co-owned, the collection must dispose at scope-end). Before
    // this fix, only `isOwningPrefixedName` collections were tagged, so the
    // borrowing `Array<Rec>` literal had a NULL header disposer and each
    // `Rec` element leaked. Measured: 3 × 56 B direct leaks at `main`.
    //
    // Fix: always stamp the element disposer, keyed on the element's owning
    // policy. The `owning=true` argument selects ClassOwned for class/interface/
    // Shared<T>/Weak<T> elements (correct disposer thunk) and yields a null
    // disposer for value/RuntimeManaged elements (safe no-op), so this single
    // call is correct for all element categories and all collection families.
    // fix #5173 / §28.11 (v0.315): for a BORROWING collection, only when every
    // element source is a fresh producer. A literal element naming an existing
    // holder (`[c]`) is a borrow that holder still owns; a borrowing
    // collection's Dispose leaves elements untouched (slot table, borrow
    // column), so stamping a class disposer here makes the array a second
    // disposer of a borrowed element. Measured: s15_4_0007
    // (`using var c := new Connection(); var conns: Array<Connection> := [c];`)
    // printed `1`, then SEGV'd disposing `c` twice — exit 139. The owning
    // family is unaffected: it takes `owned` ingress, so its elements are
    // never borrows.
    stampOwningElemDisposer(arr, elemRef, /*owning=*/common::isOwningPrefixedName(name) ||
                                              expr_queries::collectionLiteralElementsAllFresh(cl));
    // #9543 lane C (§28.9 / §8.1, v0.361): an `Array<Object>` literal pairs
    // the function values it holds (stamped while still empty).
    emitSeqObjFnStamp(arr, collTy);

    // fix #5414 (§4.4 / §28.9 / §28.11, v0.315): a non-owning
    // Array<Rec>/Stack<Rec>/Queue<Rec> literal (or interface/Object element)
    // must install the class-element vtable disposer even though
    // stampOwningElemDisposer was a no-op (owning=false for the non-Owning*
    // variants). Per §28.11: class/interface × borrowing → owned slot —
    // the elements ARE owned by the array and must be disposed at scope-end
    // free. The string-element path (litIsStrArr below) is already correct —
    // strings are RuntimeManaged and need no deep disposal; the class-element
    // path was missing. Installing the class-vtable disposer (the same one
    // Owning* uses) closes the leak: 168 B / 3 allocs for the issue's repro.
    // fix #5173 / §28.11 (v0.315): same all-fresh gate as the stamp above —
    // a literal element naming an existing holder is a borrow, and this
    // header disposer would be consulted for it at scope end (s15_4_0007).
    if (expr_queries::collectionLiteralElementsAllFresh(cl)) {
        bool isNonOwningArrayBacked =
            !common::isOwningPrefixedName(name) &&
            (name == "Array" || name == "Stack" || name == "Queue");
        // Mirrors the class/interface / Shared/Weak branch of elementPolicyFor:
        // Shared<T> and Weak<T> have no declaration (compiler-known builtins)
        // and are identified by head name. Regular class/interface types have
        // a declaration.
        auto isSharedOrWeakType = [](const sema::TypeRef* t) -> bool {
            if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
            if (t->declaration) return false;
            if (!t->astNode || !t->astNode->name || t->astNode->name->parts.empty())
                return false;
            auto n = t->headName();
            return n == "Shared" || n == "Weak";
        };
        bool isClassElement =
            elemRef && !elemRef->nullable &&
            (isSharedOrWeakType(elemRef) ||
             (elemRef->kind == sema::TypeRef::Kind::Named &&
              elemRef->declaration &&
              (elemRef->declaration->kind == ast::TypeDeclKind::Class)));
        if (isNonOwningArrayBacked && isClassElement) {
            llvm::Function* d =
                elementPolicyFor(resolveTypeParamRef(elemRef),
                                 /*owningFamily=*/true).disposerThunk;
            if (d) {
                auto* setFn = runtime_.declare("bz_array_set_elem_disposer",
                                                llvm::Type::getVoidTy(llvm_),
                                                {ptrTy(), ptrTy()});
                builder_.CreateCall(setFn, {arr, d});
            }
        }
    }

    // fix #2791 / §8.6 / §15.4 (v0.240): a literal whose element TYPE is
    // Object/interface AND whose every element SOURCE is a boxable value type
    // (§8.6: a record / primitive / enum / inline-array / span / unit / Range
    // / nullable-value source) stores a heap-allocated §8.6 box in every slot
    // (the #2771 fix's `boxForTarget` arm below mints it, rc=1). Without a
    // disposer the box leaks — exactly 24 bytes / element, measured by LSan.
    //
    // §15.4 governs who owns the box:
    //   - OWNING literal (OwningArray<IRank> := [new Pt(3)]): the array fully
    //     owns the box. The element disposer must call bz_box_release per
    //     element at array-dispose time. The existing elementDisposerThunk
    //     routes through the element's vtable Dispose slot, which for a BOX
    //     vtable is a no-op `builtinDisposeFn_`; the thunk then `free(box)`s
    //     the wrapper, which works for rc=1 boxes but bypasses the refcount
    //     (a retained box — by a lambda capture, a field store, or an outer
    //     OwningArray holding a borrowing inner — would be UAF'd) and skips
    //     the bz_obj_identity_hash_forget side-table erase.
    //   - BORROWING literal (Array<IRank> := [new Pt(3)]): the array co-owns
    //     the box exactly like it co-owns Array<string> strings — every
    //     element is the +1 producer's reference, transferred into the array
    //     slot. The element disposer must call bz_box_release per element at
    //     array-dispose time, mirroring stringElementReleaseThunk. Today's
    //     ClassBorrow policy stamps a NULL disposer for an interface-typed
    //     element, so the box leaks — the #2791 defect.
    //
    // Both cases use the same box-release thunk (`boxElementDisposerThunk`):
    // it calls bz_box_release (the runtime refcount path), which is null-safe
    // (already-moved / null slots are no-ops) and respects any other retain
    // of the box. The two cases differ only in WHETHER the header was already
    // stamped — owning has the class-vtable disposer installed above, so this
    // site OVERRIDES it (stamp-then-override is supported: bz_array_set_elem_disposer
    // is idempotent — #2608 noted this for the erased free path); borrowing
    // has a NULL header, so this site INSTALLS it for the first time.
    //
    // Mixed literals (some elements boxed, some class instances) are
    // deliberately NOT covered by this branch: a single void(void*) disposer
    // cannot distinguish a class instance from a box at runtime (they share
    // the same pointer shape; calling bz_box_release on a class instance would
    // treat the vtable word as a refcount and corrupt it). For mixed literals
    // the existing elementDisposerThunk stays correct for the class slots
    // and incidentally frees the rc=1 boxes via its tail `free(obj)` — same
    // bypass as the all-box owning case, the same standing trade.
    bool allBoxesAreBoxable = false;
    if (elemRef && isObjectOrInterfaceTarget(elemRef) && !cl->elements.empty()) {
        allBoxesAreBoxable = true;
        for (const auto& elemPtr2 : cl->elements) {
            if (!elemPtr2) continue;
            const sema::TypeRef* srcTy = ctx_.exprType(*elemPtr2);
            if (!srcTy || (!isBoxableValueType(srcTy) && !isNullableValueTy(srcTy))) {
                allBoxesAreBoxable = false;
                break;
            }
        }
    }
    if (allBoxesAreBoxable) {
        // fix #2791: install the box-release disposer. For an owning literal
        // this overrides the class-vtable disposer stampOwningElemDisposer
        // installed above; for a borrowing literal it sets the (previously
        // NULL) header for the first time, closing the leak.
        llvm::Function* boxDisp = boxElementDisposerThunk();
        auto* setFn = runtime_.declare("bz_array_set_elem_disposer",
                                        llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()});
        builder_.CreateCall(setFn, {arr, boxDisp});
    }

    // fix #9552 (§28.3.11 / §28.9 / §28.11 / §15.4, v0.360): the literal's
    // per-element TAKE gates, HOISTED out of the element loop so the loop's
    // TAKE and the throw edge's GIVE-BACK read the SAME predicate and cannot
    // drift apart (§28.11's element-slot policy is a PAIR).
    //
    // `litIsStrArr` — the STRING half of §28.11's *runtime-managed reference*
    // row: the literal co-owns a +1 per string element, so the collection
    // gives it back at its free.
    //
    // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate is
    // GONE — a `string?` element is the same §28.11 *runtime-managed
    // reference* row as a `string` one (§3.6's *Nullable forms* rule reads
    // the element category of `V?` as `V`, nullability stripped), so a
    // literal-built `Array<string?>` co-owns a +1 per element exactly as
    // `Array<string>` does (transfer a +1 producer, retain anything else)
    // and its scope-end free releases each one (`null` is the null-safe
    // retain/release no-op). The `!nullable` gate was issue #9064 / #8485.
    // fix #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): the literal's
    // retain is the TAKE half of the pair (the local's scope-end free is the
    // release half), so both halves read the SAME element type — the
    // SUBSTITUTED one for the ARRAY family (the kind whose slot lifecycle
    // is paired), the declaration-site one for the kinds whose removal path
    // does not release (the STACK / QUEUE, issue #8453).
    bool litIsStrArr =
        isStringElementSlotPaired(name, elemRef) &&
        elementPolicyFor(elemRef, /*owning=*/false).cat ==
            ElementPolicy::Category::RuntimeManaged &&
        (name == "Array" || name == "Stack" || name == "Queue");
    // fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the FUNCTION-typed twin —
    // a function element is a shared-reference slot (§28.11's *runtime-managed
    // reference* row), so a literal-built `Array<() -> R>` co-owns a +1 per
    // cell (the store "stores the reference"; a fresh producer's reference is
    // transferred, any other value is retained), matching the per-element
    // release its scope-end free issues. The kind gate is the PAIRED one
    // (`Array`) — see `isFunctionSlotPairedCollectionName`.
    // fix-forward #9104: every array-backed head (an `IList<T>` /
    // `FrozenArray<T>.From` literal target included).
    bool litIsFnArr = isFunctionElementSlotPaired(name, elemRef);

    // Store each element in textual order via bz_array_add (same as `.Add`).
    auto* addFn = runtime_.declare("bz_array_add", llvm::Type::getVoidTy(llvm_),
                                   {ptrTy(), ptrTy(), i64()});
    // §15.4 L2170 (#1292): if an element expression throws partway, the
    // already-added owned elements and the partially-filled temporary array must
    // be disposed on the exception path (§28.3), exactly as the scope-end
    // disposal would — "as for an OwningArray<U> literal". Route a throwing
    // element eval through a cleanup that frees `arr` with the element disposer
    // matching this collection's ownership (an owning collection's class elements
    // cascade-dispose; an Array<string> releases its co-owned +1; a value array
    // just frees the backing), then re-raise. Without this the partial owning
    // array (and its elements) leaked. On the NORMAL path `arr` is returned to
    // the caller, which disposes it; the throw path takes this cleanup instead,
    // so there is no double-free. Installed only around the element-eval loop.
    //
    // fix #9552 (§28.3.11 / §28.9 / §28.11 / §15.4, v0.360): the disposer
    // this cleanup passes must be the SCOPE-END's own per-element give-back.
    // It was `elementDisposerArg`, which answers the CLASS row only, so the
    // runtime-managed row (`string` / function) got a NULL disposer and every
    // element the literal had already stored leaked. See the block below.
    llvm::BasicBlock* clitSavedUnwind = unwindTarget_;
    std::size_t clitSavedDepth = unwindScopeDepth_;
    {
        auto* clitSavedInsert = builder_.GetInsertBlock();
        llvm::BasicBlock* clitEnclosing = unwindBB();
        bool clitOwnsElems = common::isOwningPrefixedName(name);
        // fix #2791: the throw-mid-literal cleanup MUST release the boxes it
        // has already stored. For an all-box literal (owning OR borrowing) the
        // boxes in `arr` at the throw site are co-owned by `arr` exactly like
        // the boxes that survive to scope end; passing elementDisposerArg here
        // would use the static-type policy (ClassOwned → vtable disposer for
        // owning, ClassBorrow → NULL for borrowing) and either mis-dispose the
        // boxes (the no-op Dispose + tail-free path) or leak them (the NULL
        // disposer path). The same box-release thunk installed in the header
        // above is the correct per-element disposer here.
        //
        // fix #9552 (§28.3.11 / §28.9 / §28.11 / §15.4, v0.360): and the same
        // is true of §28.11's *RUNTIME-MANAGED REFERENCE* row — the `string`
        // and FUNCTION types. `elementDisposerArg` answers the CLASS row only
        // (`elementPolicyFor` gives a `disposerThunk` for ClassOwned and NULL
        // for every other row), so for a `string` / function element it
        // returned a NULL disposer here and the partially built array's free
        // skipped EVERY element the literal's own insert path had already
        // taken a reference on (`litIsStrArr` → `emitStringRetain`,
        // `litIsFnArr` → `emitFunctionElementSlotRetain`): each such element
        // leaked. The comment above this block claimed "elementDisposerArg
        // mirrors the scope-end choice" — that was true for the class row and
        // FALSE for the runtime-managed row, whose scope-end free issues
        // `bz$strElemRelease` / `bz$fnElemRelease`.
        //
        // MEASURED on the base (r30-c1 @ d24a87262), the issue's repro under
        // `bezelc --sanitize=address` (LeakSanitizer at exit), 200 iterations:
        // "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200
        // allocation(s)" — one 64 B closure cell per throw (and 7690 B in 400
        // allocations for the `string` twin).
        //
        // THE GIVE-BACK IS THE TAKE'S MIRROR, so the throw edge and the normal
        // edge discharge the same reference EXACTLY ONCE each:
        //   * the gates are the literal's OWN insert-path gates (`litIsStrArr`
        //     / `litIsFnArr`), so a kind whose insert path took no reference
        //     gets no release here;
        //   * an element that was NOT yet stored (the one whose evaluation
        //     threw) is not in `arr` and is not released by it;
        //   * the partially built array is freed HERE and is never returned to
        //     the caller, so the caller's scope-end free never sees it — the
        //     array is freed exactly once, and each stored element's reference
        //     is given back exactly once.
        llvm::Function* throwDispFn = nullptr;
        if (allBoxesAreBoxable) {
            throwDispFn = boxElementDisposerThunk();
        } else {
            // The CLASS row (ClassOwned → the vtable disposer; ClassBorrow →
            // NULL) — unchanged.
            throwDispFn =
                elementPolicyFor(elemRef, clitOwnsElems).disposerThunk;
            // The RUNTIME-MANAGED REFERENCE row (string / function) — the
            // per-element release the scope-end free of the same literal
            // issues.
            if (!throwDispFn && litIsFnArr)
                throwDispFn = functionElementReleaseThunk();
            if (!throwDispFn && litIsStrArr)
                throwDispFn = stringElementReleaseThunk();
        }
        llvm::Value* throwDisp =
            throwDispFn ? llvm::cast<llvm::Value>(throwDispFn)
                        : llvm::ConstantPointerNull::get(ptrTy());
        auto* clitCleanup =
            llvm::BasicBlock::Create(llvm_, "clit.elem.cleanup", currentFn_);
        builder_.SetInsertPoint(clitCleanup);
        auto* clitFreeFn = runtime_.declare("bz_array_free",
            llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()});
        builder_.CreateCall(clitFreeFn, {arr, throwDisp});
        builder_.CreateBr(clitEnclosing);
        builder_.SetInsertPoint(clitSavedInsert);
        unwindTarget_ = clitCleanup;
        // fix #9552 (§28.3 / §28.3.11 / §28.9 / §28.10, v0.360): the unwind
        // SCOPE is NOT narrowed here.
        //
        // The cleanup block above is a NESTED unwind handler: it frees the
        // partially built array and then re-raises into the ENCLOSING handler
        // (`clitEnclosing`). It is NOT a scope-establishment point — nothing is
        // pushed on `disposeStack_` for it — so it must not change
        // `unwindScopeDepth_`. It used to (`unwindScopeDepth_ =
        // disposeStack_.size()`), which made the pending check inside the
        // element loop dispose NOTHING: `emitUnwindDisposals` discharges the
        // scopes in `[unwindScopeDepth_, disposeStack_.size())`, and the
        // narrowing emptied that range.
        //
        // That broke the try/catch lowering's own invariant (see
        // LlvmBackend_Stmts.cpp, the try lowering, #2892): "control only
        // reaches the catch dispatch by an EXCEPTION leaving the try body, and
        // by then the body scope has already been unwind-disposed AT THE
        // THROW SITE … and popped". With the narrowing it had NOT been, so the
        // try body's locals were never discharged and each one leaked — the
        // `g` / `s` of the issue's borrowed-element spellings.
        //
        // MEASURED on the base (r30-c1 @ d24a87262): `var g := lambda(x: int)
        // => x * 7; var l: Array<(int) -> int> := [g, Boom()];` in a try —
        // "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200
        // allocation(s)"; and the SAME program with the throw NOT inside a
        // literal is clean, so the literal's narrowing is what loses the
        // scope's discharge.
        //
        // THE OTHER NESTED-HANDLER SITES DO NOT NARROW EITHER: the `new`
        // argument cleanup (`newArgUnwindCleanup`, LlvmBackend_Exprs2.cpp) and
        // the #9516 closure-cell arming (`ClosureCellArm`,
        // LlvmBackend_Disposal.cpp) both install `unwindTarget_` and leave
        // `unwindScopeDepth_` alone. This site was the only one that narrowed,
        // and it is the only one that lost a scope's discharge.
        unwindScopeDepth_ = clitSavedDepth;
    }
    for (const auto& elemPtr : cl->elements) {
        if (!elemPtr) continue;
        llvm::Value* ev = nullptr;
        // #465 / §15.4: a NESTED sequence literal element (`Array<Array<int>>`
        // := [[1,2],[3,4]]) — lowerExpr returns null for a CollectionLiteralExpr,
        // so materialize the inner heap collection here (recursively) against the
        // outer element type (genericArgs[0]). The inner array is a fresh owned
        // heap object stored (as a ptr) into the outer's slot, exactly as an
        // `inner` named local added via `.Add(inner)` would be.
        // fix #2660: route through the shared dispatcher rather than
        // materializeHeapCollectionLiteral directly, so a nested DICTIONARY
        // element (`Array<Dictionary<string,int>> := [["a": 1]]`) materializes
        // too — the old `!nested->isDict` guard declined it, leaving it to
        // `lowerExpr` (null) and the #1386 guard below. Same §15.4 gap as the
        // dictionary-value position, one level out.
        if (auto* nested =
                dynamic_cast<const ast::CollectionLiteralExpr*>(elemPtr.get())) {
            if (elemRef) ev = materializeCollectionLiteralForArg(nested, elemRef);
        }
        // fix #10589 (§15.4 / §5.1, v0.361): the element is lowered at the
        // TARGET element type (§15.4: "A collection literal has no standalone
        // type. It is well-typed only in a context that provides the target
        // type"). A LOCAL element already carries the type sema gave it and is
        // lowered exactly as before; a RE-PARSED IMPORTED element carries
        // none, and `lowerExpr` would truncate it to i32/double before the
        // §5.1 conversion below ever saw it (`Array<long> := [5000000000L]`
        // read back 705032704 where the same-module twin read 5000000000).
        if (!ev) ev = lowerCollectionElementAtTargetType(*elemPtr, elemRef);
        if (!ev) {
            // #1386: ICE — lowerExpr returned null for a heap collection
            // literal element after nested-literal materialization also failed.
            ctx_.diagnostics().report(
                Severity::Error, elemPtr->span.begin,
                "internal: lowerExpr returned null for heap collection "
                "literal element — #1386");
            continue;
        }
        // fix #455 parity: a nullable VALUE element (int?/bool?/enum?/record?)
        // may lower to its inner value; lift it to the tagged {hasValue, T}
        // struct the runtime stores (matching esz).
        //
        // fix #10095 (§5.1 / §14.1 / §3.6 rule 2, v0.361): the element type
        // of a MONOMORPHISED body's collection is the DECLARATION's
        // placeholder (`T?`), so `isNullableValueTy(T?)` was FALSE and the
        // element was stored RAW — a bare `i32` — into the slot the nullable
        // carrier occupies ({i8 hasValue; i32 value}, 8 bytes), so the
        // element read back as garbage (`Array<int?>` at `T = int` read 0 for
        // the value 5). §14.1: monomorphization keeps the DECLARATION's
        // spelling; §3.6 rule 2: the element category is fixed at the
        // INSTANTIATION. Resolve the placeholder through the ACTIVE binding
        // FIRST — #568's `nullableTypeParamConcrete`, which KEEPS the `?`
        // (plain `resolveTypeParamRef` drops it, and the carrier needs it).
        // The RESOLVED type is also what `nullableValueStructTy` /
        // `wrapNullableValue` must read: the placeholder names no payload
        // type of its own, so the carrier it asked for was the i32 placeholder
        // struct rather than the instantiated one.
        //
        // fix #10535 (§5.1 / §15.4, v0.361): the §5.1 numeric widening to the
        // target element type is now inside
        // `convertToDeclaredType` — the ONE helper the Set
        // literal path calls too, so the two literal paths cannot drift.
        ev = convertToDeclaredType(ev, elemRef, elemPtr.get());
        // #429 / §4.6 / §28.9: an Array<string> built from a literal co-owns a +1
        // per element, exactly as the `.Add(...)` path does (transfer a +1
        // producer, retain anything else) — so a literal-built array disposed at
        // scope end releases each element symmetrically (no leak, no premature
        // free of a borrowed element).
        // #602 / §28.11 v0.135: derive string-element classification from
        // elementPolicyFor (RuntimeManaged + string primitive + non-owning
        // array-backed collection).
        // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate is
        // GONE — a `string?` element is the same §28.11 *runtime-managed
        // reference* row as a `string` one (§3.6's *Nullable forms* rule reads
        // the element category of `V?` as `V`, nullability stripped), so a
        // literal-built `Array<string?>` co-owns a +1 per element exactly as
        // `Array<string>` does (transfer a +1 producer, retain anything else)
        // and its scope-end free releases each one (`null` is the null-safe
        // retain/release no-op). The `!nullable` gate was issue #9064 / #8485.
        {
            // fix #9552: `litIsStrArr` / `litIsFnArr` are HOISTED above this
            // loop (they are loop-invariant) so the TAKE the loop performs and
            // the GIVE-BACK the throw edge performs read the same predicate.
            if (litIsStrArr && !isPlusOneStringProducer(elemPtr.get()))
                refs_->emitStringRetain(ev);
            // fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the FUNCTION-typed
            // twin — a function element is a shared-reference slot (§28.11's
            // *runtime-managed reference* row), so a literal-built
            // `Array<() -> R>` co-owns a +1 per cell (the store "stores the
            // reference"; a fresh producer's reference is transferred, any
            // other value is retained), matching the per-element release its
            // scope-end free issues. The kind gate is the PAIRED one
            // (`Array`) — see `isFunctionSlotPairedCollectionName`.
            // fix-forward #9104: every array-backed head (an `IList<T>` /
            // `FrozenArray<T>.From` literal target included).
            if (litIsFnArr)
                emitFunctionElementSlotRetain(followManaged(ManagedValue{}, ev), elemPtr.get());
        }
        // fix #2771 (§8.6, §15.4, v0.240): BOX the element against the declared
        // ELEMENT type before storing it. Without this the loop stored the raw
        // value: for `var arr: Array<IRank> := [new Pt(3)]` with `Pt` a record
        // implementing `IRank`, the IR was
        //     %2 = alloca %record.Pt
        //     store %record.Pt %5, ptr %2
        //     call void @bz_array_add(ptr %clit.arr, ptr %2, i64 8)
        // — `esz` is 8 because the declared element type is an INTERFACE (a
        // pointer slot), so `bz_array_add` copied the record's first 8 bytes
        // into a slot every reader treats as an object pointer. `arr[0].Rank()`
        // then dereferenced the field bits as a vtable: SIGSEGV (exit 139),
        // with no collection operation involved at all.
        //
        // §8.6 is the rule this restores: a value type stored where the declared
        // location is Object or an interface is boxed. The same call already
        // guards the assignment path (LlvmBackend_Assign.cpp ~5082) and the
        // property/return paths; the collection-literal element store was the
        // gap. It is keyed on the DECLARED element type (`elemRef`), not on the
        // source, so a class element stays a bare pointer (#399) and a numeric
        // element keeps the `coerceNumericToType` result above — boxForTarget is
        // a no-op unless the target is Object/interface AND the source is a
        // boxable value type.
        //
        // Measured before the fix: boxing into an interface-typed LOCAL worked
        // (`var x: IRank := new Pt(3); x.Rank()` → 3), and boxing into a local
        // and then into the array worked — only the literal-direct-into-array
        // spelling was broken, which is what made this look like a collection
        // defect rather than a §8.6 one.
        if (elemRef) ev = boxForTarget(ev, elemRef, elemPtr.get());
        llvm::AllocaInst* slot = entryAlloca(ev->getType());
        builder_.CreateStore(ev, slot);
        builder_.CreateCall(addFn, {arr, slot, builder_.getInt64(esz)});
        // The array owns the element from here. Where a later element throws, the
        // cleanup above disposes it, so its binding must not (§38.4 K7.4).
        const auto index = static_cast<std::size_t>(&elemPtr - cl->elements.data());
        if (index < cl->elementsConsumed.size() && cl->elementsConsumed[index])
            nullTransferredOwnedLocalSlot(elemPtr.get());
        // #9543 lane C (§28.9, v0.361): a fresh producer's reference becomes
        // the stamped `Array<Object>` slot's.
        emitSeqObjFnStoreHandoff(arr, followManaged(ManagedValue{}, ev), collTy, elemPtr.get());
    }
    // #1292: restore the enclosing unwind target now the element evals are done.
    unwindTarget_ = clitSavedUnwind;
    unwindScopeDepth_ = clitSavedDepth;
    return arr;
}


// #999 / §15.4: materialize a collection literal in CALL-ARGUMENT position into
// a fresh owned heap collection of the parameter's target type. §15.4 admits a
// collection literal "via the parameter type of a method call", so `foo([1,2,3])`
// where foo's parameter is Array<int> must CONSTRUCT the collection from the
// literal — it is not a general expression value (lowerExpr returns null for a
// CollectionLiteralExpr), so the local-decl / return / field-init paths each
// materialize it via a dedicated path; the call-argument path had none, so the
// literal lowered to null/garbage (an empty collection for ordinary methods; a
// dereferenced garbage pointer → crash for the byte-array FFI factories).
//
// This is the single entry the argument path uses. It reuses the EXACT same
// construction machinery the local-decl / field-init paths use (no per-element
// reimplementation): the dictionary literal form routes to
// materializeHeapDictLiteral; every sequence form (Array/OwningArray, Set/OwningSet,
// Stack/Queue and owned, LinkedList/OwningLinkedList) routes to
// materializeHeapCollectionLiteral (which itself dispatches Set and LinkedList).
// Returns a `ptr` to the constructed heap collection, or null when `collTy` is
// not a recognised heap-collection target (caller declines without miscompiling).
llvm::Value* Emitter::lowerReturnCollectionLiteral(
    const ast::CollectionLiteralExpr* cl, const sema::TypeRef* targetTy,
    llvm::AllocaInst** outSlot) {
    if (!cl || !targetTy) return nullptr;
    // fix #11361 round 2 (§37.8, v0.377): `outSlot` receives the
    // ALLOCA the inline-array literal was built in, so a caller that OWNS the
    // aggregate (the comparison's temporary — the one that must give the
    // references it holds back when the comparison is over) can reach the
    // aggregate's SLOTS.  Null for every other target shape (the heap
    // collectors allocate their own storage).
    // §15.3 (#781): a literal whose declared return type is an INLINE array
    // (`[N owned]T?` / `[N]T`) builds the `[N x elem]` aggregate and returns it
    // BY VALUE. The heap materializers below only make a `ptr` (the wrong type
    // for an inline return), so this arm must precede them.
    if (targetTy->kind == sema::TypeRef::Kind::InlineArray && !cl->isDict) {
        auto* aty = llvm::dyn_cast<llvm::ArrayType>(lowerTypeRef(targetTy));
        if (!aty) return nullptr;
        llvm::Type* elemTy = aty->getElementType();
        llvm::AllocaInst* tmp = entryAlloca(aty);
        // fix #11361 round 2 (§37.8, v0.377): hand the aggregate's
        // SLOT STORAGE to the caller that OWNS the aggregate (the
        // comparison's temporary) — it is the one that gives the references
        // the slots hold back when the comparison is over.
        if (outSlot) *outSlot = tmp;
        for (std::size_t i = 0; i < cl->elements.size(); ++i) {
            if (!cl->elements[i]) continue;
            llvm::Value* ev = lowerCollectionElementAtTargetType(
                *cl->elements[i], targetTy->arrayElement);
            ManagedValue evMv = followManaged(ManagedValue{}, ev);  // #9543 step F1
            if (!ev) {
                // fix #3712 (§3.2 / §15.1 / §17.11, v0.286): a UNIT-typed
                // element is not a lowering failure — see
                // lowerCollectionLiteralElementOrUnitNull (#3528's local-decl
                // guard, hoisted).
                ev = lowerCollectionLiteralElementOrUnitNull(*cl->elements[i],
                                                             elemTy);
                if (!ev) {
                    // #1386: ICE — lowerExpr returned null for an inline-array
                    // return element.
                    ctx_.diagnostics().report(
                        Severity::Error, cl->elements[i]->span.begin,
                        "internal: lowerExpr returned null for inline-array "
                        "return element — #1386");
                    continue;
                }
            }
            // fix #10761 (§5.1 / §15.4 / §15.1, v0.361): the ONE element conversion
            // (see lowerLocalDecl's inline-array literal arm, #10620).
            ev = inlineArraySlotValue(ev, targetTy->arrayElement,
                                                 cl->elements[i].get());
            if (ev->getType() != elemTy && ev->getType()->isIntegerTy() &&
                elemTy->isIntegerTy()) {
                unsigned eb = ev->getType()->getIntegerBitWidth();
                unsigned db = elemTy->getIntegerBitWidth();
                ev = db > eb ? builder_.CreateSExt(ev, elemTy)
                             : builder_.CreateTrunc(ev, elemTy);
            }
            // fix #4317 (§15.1 / §8.6, v0.298): box a value-typed (record)
            // element into its box representation before the store — the
            // derivation is at the IndexExpr arm in lowerStmt.
            ev = boxForTarget(ev, targetTy->arrayElement,
                              cl->elements[i].get());
            // fix #10776 (§15.1 / §28.9, v0.362): an inline `[N]F` element keeps
            // the reference it is given, as the local-decl arm does: the
            // returned array outlives the statement temp that minted it.
            if (protoUniformFn() && elemTy == ptrTy() && cl->elements[i] &&
                isFnValuedExpr(*cl->elements[i]))
                protoRecordAdopt(followManaged(evMv, ev), cl->elements[i].get());
            llvm::Value* gep = builder_.CreateGEP(
                aty, tmp,
                {builder_.getInt32(0), builder_.getInt32((int)i)});
            // fix #10215 (§15.4 / §15.1 / §7.2 / §3.3, v0.361): a NULLABLE
            // element type makes the slot the §7.2 tagged `{i8 hasValue, T}`
            // struct (`int?` → `{i8, i32}`), but the element was stored RAW —
            // the raw payload's low byte landed in the `hasValue` byte and the
            // 4-byte payload was left uninitialised, so the read-back was
            // stack garbage (measured `e0=32764`, `e0=31710`; the low half of
            // a stack address).
            //
            // The EXPLICIT-ARGUMENT arm of `buildOrderedArgs` (#1382) and the
            // static-field / local-decl inline-array initializers already
            // route the element through `coerceToNullableSlot`; this arm was
            // the ONLY spelling of "build an inline array from a literal" that
            // did not, so the two drifted (#2924's four-way-mirror finding).
            // Reuse the SAME helper rather than a parallel conversion: it
            // returns `v` unchanged unless the destination slot IS the tagged
            // struct, so every non-nullable element type is byte-identical.
            builder_.CreateStore(coerceToNullableSlot(elemTy, ev), gep);
        }
        return builder_.CreateLoad(aty, tmp, "ret.inlarr");
    }
    // §15.4 heap-collection targets: the routing of an argument's literal, so
    // that `[]` against a dictionary makes an empty dictionary here too.
    return materializeCollectionLiteralForArg(cl, targetTy);
}

llvm::Value* Emitter::materializeCollectionLiteralForArg(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* collTy) {
    if (!cl || !collTy) return nullptr;
    // Dictionary literal `[k: v, …]` (or empty `[]` with a dict target).
    if (cl->isDict || isDictTypeName(collTy))
        return materializeHeapDictLiteral(cl, collTy);
    // Every sequence-literal form (Array/OwningArray/Set/OwningSet/Stack/Queue and
    // owned forms, LinkedList/OwningLinkedList). materializeHeapCollectionLiteral
    // routes Set→materializeHeapSetLiteral and LinkedList internally; on a miss
    // it falls through to materializeUserTypeCollectionLiteral, which handles
    // the §15.4.1 user-type opt-in (`FromCollectionLiteral` static factory).
    return materializeHeapCollectionLiteral(cl, collTy);
}

// fix #11531 / #11532 (§15.4 / §15.1 / §22.5 / §22.7 / §22.8 / §22.10,
// v0.377): lower a COLLECTION LITERAL at a TARGET TYPE — the ONE
// construction every argument position shares.
//
// §15.4: "A collection literal has no standalone type. It is well-typed only
// in a context that provides the target type" — and the target type at an
// argument position is the PARAMETER's type (§22.5 / §22.6), at a `base(...)`
// / `this(...)` chain the chained-to constructor's formal type (§12.8 /
// §22.7), at the §22.10 inheritance clause's base call the base
// constructor's formal type (§22.10 / §22.8 step 1), and at a §22.8 step 0
// positional slot the parameter's declared type (§22.10).
//
// The INLINE-ARRAY target is a §15.1 VALUE type and is built IN PLACE
// (`lowerInlineArrayLiteralAt`); the heap-collection targets are built by
// `materializeCollectionLiteralForArg` (a fresh owned production, §36.4).
//
// Returns null when the target type is not a collection-literal target (§15.4
// admits only the types it lists), or when the literal could not be built at
// it — the caller then declines, as it does for any other unlowerable
// expression.
llvm::Value* Emitter::lowerCollectionLiteralAtTarget(
        const ast::CollectionLiteralExpr* cl,
        const sema::TypeRef* targetTy,
        llvm::Type* aggTy) {
    if (!cl || !targetTy) return nullptr;
    // §15.4: the dictionary literal form `[k: v, …]` targets only the
    // built-in Dictionary families, so an inline-array target takes the
    // SEQUENCE form only.
    if (targetTy->kind == sema::TypeRef::Kind::InlineArray && !cl->isDict)
        return lowerInlineArrayLiteralAt(cl, targetTy, aggTy);
    return materializeCollectionLiteralForArg(cl, targetTy);
}

// fix #10554 / #10559 (§22.5 / §15.4 / §15.1 / §28.3, v0.361): the ONE
// materialization of a COLLECTION LITERAL against an IMPORTED formal's
// declared type — the shared body of the §22.5 METHOD-parameter default
// (#10554) and the §22.5 EXPLICIT-CONSTRUCTOR-parameter default (#10559).
//
// §15.4: "A collection literal has no standalone type. It is well-typed only
// in a context that provides the target type" — and the formal's declared type
// IS that target type, on BOTH sides of the module boundary. So the importing
// compilation lowers the re-parsed literal exactly as the defining module
// lowered its own literal: the same `materializeCollectionLiteralForArg` the
// same-module twin's EXPLICIT argument goes through, and the same §28.3
// ownership rules the same-module twin's omitted-default fill applies.
//
// §22.5 "Evaluation timing" makes the default a FRESH materialization per
// call, and §28.3 makes it a fresh owned production on the CALLER's side of
// the call: a plain (borrowing) formal leaves the caller owning it — the
// scope-end disposal the explicit-argument arm registers (#999) and the
// primary-constructor default path registers (#7046). An `owned` formal takes
// ownership (§22.3 / §28.8) and the callee discharges it, so there is no
// caller-side disposal; an INLINE-array target is a §15.1 VALUE type with no
// allocation to release, so it has none either (fix #10214).
llvm::Value* Emitter::importedCollectionLiteralForFormal(
        const ast::CollectionLiteralExpr* lit,
        const sema::TypeRef* formalTy,
        std::string_view formalMod) {
    if (!lit || !formalTy) return nullptr;
    llvm::Value* v = nullptr;
    // fix #5328 item 2 / §15.4 / §15.1: an INLINE-ARRAY formal `[N]T`
    // receiving a literal `[e1, …, eN]`. `materializeCollectionLiteralForArg`
    // handles the HEAP collections; for an inline array it returns null —
    // but §15.4 explicitly lists inline arrays as admissible targets, so the
    // aggregate is built IN PLACE, exactly as the same-module twin's
    // explicit-argument arm does (`buildOrderedArgs`) and as the imported
    // callee's own explicit-argument arm does (#5328).
    if (formalTy->kind == sema::TypeRef::Kind::InlineArray && !lit->isDict) {
        if (auto* aty = llvm::dyn_cast<llvm::ArrayType>(
                lowerTypeRef(formalTy))) {
            llvm::AllocaInst* slot = entryAlloca(aty);
            // The aggregate is zeroed FIRST: §15.4 requires the literal to
            // carry EXACTLY N elements, but sema checks that only at the
            // local-declaration position, so a SHORTER literal can still reach
            // here — its tail then holds the zero default, exactly as the
            // explicit-argument arm's zeroed slot holds it (#1382).
            builder_.CreateStore(
                llvm::ConstantAggregateZero::get(aty), slot);
            llvm::Type* elemTy = aty->getElementType();
            // The loop is bounded by the declared extent, so an OVER-long
            // literal cannot write past the aggregate (the explicit-argument
            // arm's own bound, #1382).
            for (std::size_t k = 0;
                 k < lit->elements.size() && k < aty->getNumElements(); ++k) {
                if (!lit->elements[k]) continue;
                // fix #10589 (§15.4 / §5.1, v0.361): the element is lowered
                // at the formal's ELEMENT type (§15.4: the target type is the
                // context that types the literal). A RE-PARSED imported
                // element carries no semantic type, so `lowerExpr` would
                // truncate it to i32/double before the conversion below ever
                // saw it (`[2]long := [5000000000L, 1L]` read back 705032704
                // where the same-module twin read 5000000000).
                llvm::Value* ev = lowerCollectionElementAtTargetType(
                    *lit->elements[k], formalTy->arrayElement);
                if (!ev) continue;
                // fix #10761 (§5.1 / §15.4 / §15.1, v0.361): the ONE element conversion
                // (see lowerLocalDecl's inline-array literal arm, #10620).
                ev = inlineArraySlotValue(ev, formalTy->arrayElement,
                                                     lit->elements[k].get());
                if (ev->getType() != elemTy &&
                    ev->getType()->isIntegerTy() && elemTy->isIntegerTy()) {
                    unsigned eb = ev->getType()->getIntegerBitWidth();
                    unsigned db = elemTy->getIntegerBitWidth();
                    ev = db > eb ? builder_.CreateSExt(ev, elemTy)
                                 : builder_.CreateTrunc(ev, elemTy);
                }
                // §15.1: an element of NULLABLE-VALUE type (`[3]int?`)
                // occupies the tagged `{hasValue, T}` slot, so the element is
                // wrapped into it — the EXPLICIT-argument arm's own conversion
                // (#1382), which is also the one the shared "materialize
                // against this target type" helper does NOT do (#10215).
                builder_.CreateStore(
                    coerceToNullableSlot(elemTy, ev),
                    builder_.CreateGEP(aty, slot,
                                       {builder_.getInt32(0),
                                        builder_.getInt32(
                                            static_cast<unsigned>(k))}));
            }
            v = inlineArrayLiteralLeaving(
                lit, builder_.CreateLoad(aty, slot), formalTy);
        }
    }
    // The HEAP-collection family (§15.4): the SAME materializer the
    // same-module twin's explicit argument goes through, so the imported and
    // the same-module calls produce the same collection.
    if (!v) v = materializeCollectionLiteralForArg(lit, formalTy);
    if (!v) return nullptr;
    if (formalMod != "owned" &&
        formalTy->kind != sema::TypeRef::Kind::InlineArray &&
        !disposeStack_.empty()) {
        llvm::AllocaInst* slot = allocCleanupSlot();
        builder_.CreateStore(v, slot);
        disposeStack_.back().push_back(
            buildCollectionTempDisposal(slot, formalTy));
    }
    return v;
}


// fix #2957 (§15.4.1, v0.240): materialize a sequence literal `[e1, …, en]`
// against a USER-DEFINED target type C<U> that opts into the literal protocol by
// declaring a static `FromCollectionLiteral` factory (§15.4.1). The protocol
// has two recognized signatures:
//   * BORROWING form — `FromCollectionLiteral(elements: ReadOnlyArraySpan<U>):
//     owned C<U>` for a C<U> whose elements are borrows.
//   * OWNING    form — `FromCollectionLiteral(elements: owned
//     OwningArray<U>): owned C<U>` for a C<U> that owns its elements
//     (`U: class`).
// Pre-fix: codegen had NO arm for a user-defined FCL target. Sema admitted the
// literal (§15.4's closed-list gate added by #2914 explicitly opts in to
// user-defined FCL types), the local-decl arm fell through to the inline-array
// GEP path, and `GEP ptr, ptr %0, i32 0, i32 0` (a 2-index GEP into a single
// `ptr` slot) tripped the LLVM verifier with "Invalid indices for GEP pointer
// type!" — every local-decl / field-init / call-arg / return position
// containing a `var x: C<U> := [e1, …, en]` aborted codegen. The call-argument
// arm had the same defect via `materializeCollectionLiteralForArg` (which is
// just a thin wrapper around the heap materializer).
//
// Fix: detect the user type + static `FromCollectionLiteral` and emit the
// call ourselves. For the BORROWING form we allocate an `[N x U]` buffer in
// the function's entry block, store the lowered element values into it
// (lifetime encloses only the call — §15.4.1 "Lowering" Borrowing form), and
// build the ReadOnlyArraySpan<U> value via buildArraySpan (the {ptr, i32, i32}
// bz.arrayspan struct). For the OWNING form we delegate to
// materializeHeapCollectionLiteral on a synthesized `OwningArray<U>` TypeRef,
// so the resulting `bz_array_t*` has the standard class-element disposer
// header stamped and the standard exception-path unwind cleanup (the
// #1292/#2771 partial-fill-throw safety the built-in literal arm owns).
//
// The static call's signature: `owned C<U>` return → a bare `ptr` (a
// heap-object pointer), no receiver argument (it's static). `methodFns_[ms]`
// is populated by `declareFunctions()`, which runs before any
// method body is lowered, so the LLVM function pointer is already available.
//
// Returns null when `collTy` is not a user-defined FCL target or the signature
// is unrecognised, so callers (materializeHeapCollectionLiteral and the
// four positional arms) fall through to the next dispatch option without
// miscompiling.
//
// // per §15.4.1
llvm::Value* Emitter::materializeUserTypeCollectionLiteral(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* collTy) {
    if (!cl || !collTy) return nullptr;
    // §15.4.1 is sequence-only — the dict-literal form has no user-extensible
    // dispatch today (rationale §18 deferred). Decline cleanly.
    if (cl->isDict) return nullptr;
    // Must be a user-defined type (has a sema::TypeSymbol declaration), NOT a
    // built-in collection head (those have rt->declaration == null by
    // builtinClassSym convention — ExprTypecheck_Calls.cpp #2997's empty-
    // moduleName split). The builtin path is handled by
    // materializeHeapCollectionLiteral; reaching here with a builtin is the
    // "unrecognized target" case.
    if (collTy->kind != sema::TypeRef::Kind::Named) return nullptr;
    if (!collTy->declaration) return nullptr;

    // Walk the user type's members for a PUBLIC STATIC method named exactly
    // `FromCollectionLiteral` (§15.4.1: name-based recognition). The walk
    // mirrors the sema-side gate and §15.4.1's "the method must be public,
    // must be static, must be declared
    // directly on the collection type" rule. Multiple matches decline — the
    // sema side already rejects declaring both forms, so anything reaching
    // here should be exactly one.
    const sema::TypeSymbol* targetType = collTy->declaration;
    sema::MethodSymbol* fclMs = nullptr;
    for (const sema::Symbol* m : targetType->members) {
        const auto* ms = dynamic_cast<const sema::MethodSymbol*>(m);
        if (!ms || ms->name != "FromCollectionLiteral") continue;
        if (ms->params.empty()) continue;
        bool isStatic = false;
        for (auto mod : ms->modifiers)
            if (mod == "static") { isStatic = true; break; }
        if (!isStatic) continue;
        fclMs = const_cast<sema::MethodSymbol*>(ms);
        break;
    }
    if (!fclMs) return nullptr;
    // LLVM function pointer for the static factory. declareFunctions
    // populates methodFns_ before any method body is lowered, so this is
    // always present for a user-declared method. As a defense-in-depth, if the
    // method's LLVM function is missing (e.g. a future ordering change to
    // declareFunctions), declare it from the AST decl's signature and emit the
    // call — the body-emission loop iterates `methodFns_` and will fill it in
    // before linking, so the forward-declared name resolves cleanly.
    llvm::Function* fclFn = nullptr;
    auto mfit = methodFns_.find(fclMs);
    if (mfit != methodFns_.end()) {
        fclFn = mfit->second;
    } else {
        // §15.4.1: a user type's static `FromCollectionLiteral` is declared on
        // the type itself (no receiver). Use methodFnType to derive the LLVM
        // function signature from the AST MethodDecl (the same path
        // methodFns_-miss fallbacks in Calls2's dispatch use for an
        // imported method, mirrored here for local-method late declaration).
        if (llvm::FunctionType* fty = methodFnType(fclMs)) {
            std::string fnName = functionName(fclMs);
            if (auto* existing = module_->getFunction(fnName)) {
                fclFn = existing;
            } else {
                fclFn = llvm::Function::Create(
                    fty, llvm::Function::ExternalLinkage,
                    fnName, module_.get());
                methodFns_[fclMs] = fclFn;
            }
        }
    }
    if (!fclFn) return nullptr;

    // Identify the form from the (sole) parameter's resolved type.
    //   * ReadOnlyArraySpan<U> → BORROWING form (fix #3857, §15.4.1, v0.272:
    //     renamed from `ReadOnlySpan<U>`, which is no longer recognized —
    //     sema rejects it at the declaration, so it never reaches codegen.)
    //   * OwningArray<U>     → OWNING form (the spec requires `U: class`,
    //                          but sema owns that check — we accept any U
    //                          and let dispose semantics in the runtime
    //                          header disposer be the source of truth).
    //   * anything else      → unrecognised signature, decline.
    auto* param = dynamic_cast<sema::ParameterSymbol*>(fclMs->params.front());
    if (!param) return nullptr;
    // fix #10780 (§14.1 / §2.8.3 rule 4 / §15.4.1, v0.361): an IMPORTED
    // GENERIC target's factory is compiled in the DEPENDENCY, at that module's
    // own `int` placeholder (§2.8.3 rule 4's cross-module instantiation), so
    // the exporter's copy reads the carrier's elements at the placeholder's
    // width and builds a placeholder-shaped collection. There is no importer-
    // side instantiation of it to call: `buildSpecializedMethodFn` below can
    // only monomorphize a body it has an AST for, and an imported method has
    // none — the specialization it mints is an EMPTY stub.
    //
    // MEASURED (rev-m46's FINDING 1, on this lane's first attempt): with the
    // imported factory recognized, the literal at an imported generic target
    // COMPILED, printed the placeholder's `0` where §15.4.1's answer is
    // `5e+09`, and then SEGFAULTED — a silent wrong answer plus a crash, on a
    // shape the base REFUSED. So the shape is declined here, which restores
    // the base's refusal; sema refuses it too, with a located diagnostic
    // (src/sema/ExprTypecheck_Calls.cpp: `isImportedGenericUserLiteralTarget`),
    // so the malformed IR is never emitted on the positions sema gates. This
    // decline is the backstop for the positions sema does NOT gate — the
    // imported-FORMAL position, whose own gate (#5328's) asks only whether
    // the target is an interface.
    //
    // §2.8.2 clause 2: an implementation unable to carry a body shape in its
    // interface format must "reject the export, or the import, with a
    // diagnostic naming the shape; it must not alter the instantiation's
    // semantics". The house's pattern for this family is the same refusal
    // (#2884's PROPERTY, #2955 / #10603's INDEXER, #10568's dispatched
    // method).
    const bool importedFactory = (param->declType == nullptr);
    if (importedFactory && !sema::genericParamNames(targetType).empty())
        return nullptr;
    // fix #10780 (§2.5 / §15.4.1, v0.361): an IMPORTED factory's parameter
    // carries no syntactic ast::Type (a dependency's source has no AST in this
    // compilation), so its type is the RECONSTRUCTED one the loader carries
    // (`resolvedDeclType` — ModuleLoader.cpp:723). Reading only `declType`
    // left every IMPORTED user collection-literal target unrecognized, and
    // the literal then fell through to the inline-array GEP path (malformed IR:
    // "Invalid indices for GEP pointer type!").
    const sema::TypeRef* paramTy = param->declType
                                       ? ctx_.resolvedType(*param->declType)
                                       : param->resolvedDeclType;
    if (!paramTy || paramTy->kind != sema::TypeRef::Kind::Named) return nullptr;
    // §2.5: an IMPORTED type's head name is `importedName` (no AST
    // exists for it); `headName()` reads both shapes (and sees through a type
    // alias), so the recognized-signature test is the same on both sides of a
    // module boundary.
    std::string_view paramName = paramTy->headName();
    if (paramName.empty()) return nullptr;
    // fix #10780 (§15.4.1 / §5.1 / §14.1, v0.361): the TARGET'S OWN type
    // parameters, resolved at the TARGET'S INSTANTIATION (`Bag<double>` →
    // `T` = double) — the same substitution the instance-call path installs
    // for `bag.At(0)` (§14.1's monomorphization). TWO readers:
    //
    //   * the factory's PARAMETER type (`ReadOnlyArraySpan<T>`): the span's
    //     element type and its byte size, and
    //   * the factory BODY (below): the callee's `T` must be the
    //     INSTANTIATED one.
    //
    // At a literal site OUTSIDE the generic body the active monomorphization
    // substitution (`subst_.semaTypes()`) is EMPTY, so `T` was still the
    // PLACEHOLDER: the elements reached the span at their SOURCE width and
    // the callee read them at the PLACEHOLDER's width — a `long` element in
    // a 4-byte slot while the callee's `Array<double>` read 8 bytes
    // (MEASURED on r30-c1: 5000000000 read back as 8.836315602e-314, 4 as 0).
    //
    // The instantiation argument is resolved in the CALLER's scope (§14.1's
    // composition rule — `Bag<U>` inside a `Pair<string>` body resolves `U` →
    // string), so an argument still OPEN (a bare type parameter) binds
    // nothing and the erased template is used, exactly as before.
    std::unordered_map<std::string_view, llvm::Type*> targetSubstLl;
    std::unordered_map<std::string_view, const sema::TypeRef*> targetSubstSema;
    {
        const std::vector<std::string_view> gpNames =
            sema::genericParamNames(targetType);
        if (!gpNames.empty() && gpNames.size() == collTy->genericArgs.size()) {
            for (std::size_t i = 0; i < gpNames.size(); ++i) {
                const sema::TypeRef* a = types_->substitute(
                    collTy->genericArgs[i], subst_.semaTypes());
                if (!a || isBareTypeParamRef(a)) continue;
                targetSubstLl[gpNames[i]] = lowerTypeRef(a);
                targetSubstSema[gpNames[i]] = a;
            }
        }
    }
    if (!targetSubstSema.empty())
        paramTy = types_->substitute(paramTy, targetSubstSema);
    const sema::TypeRef* elemTy = (!paramTy->genericArgs.empty())
                                      ? paramTy->genericArgs[0]
                                      : nullptr;

    llvm::Value* argVal = nullptr;

    // ─── BORROWING form ────────────────────────────────────────────────────
    // Build a heap-allocated bz_array_t<U> as the span's backing storage, fill
    // it with the n element values via bz_array_add, and pass it as the
    // source field of the ReadOnlyArraySpan<U> value. The span's indexer reads
    // through bz_array_len / bz_array_get (the collection indexer in
    // LlvmBackend_Assign.cpp), so the source MUST be a real bz_array_t* — not a raw element
    // buffer; the spec's "the storage for the span may be stack-allocated"
    // allowance is interpreted to mean "the backing is allocated by codegen
    // and released after the call" (consistent with the lifetime rule and
    // with the indexer's runtime contract), not "the backing is a raw memory
    // region the indexer then walks". For an empty literal we still allocate
    // a bz_array_t of Count 0 and pass it through (the indexer handles Length
    // 0 cleanly via the bounds check).
    //
    // The span struct is built via buildArraySpan, the same helper
    // Array<T>.AsReadOnlySpan() and the Span/ReadOnlySpan constructors use —
    // so the receiver's parameter type (a bz.arrayspan-shaped struct) matches
    // the lowered parameter type declared by `declareFunctions()` for the FCL
    // method.
    if (paramName == "ReadOnlyArraySpan") {
        llvm::Type* elemLlvmTy = elemTy ? lowerTypeRef(elemTy) : i32();
        std::size_t n = cl->elements.size();
        int64_t esz = collectionElemSize(paramTy);
        // Allocate the bz_array_t. Capacity = max(16, n) — matches the
        // default the built-in literal arm uses. For n == 0 we still allocate
        // a Count-0 array (the runtime contract needs a real bz_array_t*).
        int64_t cap = std::max<int64_t>(16, (int64_t)n);
        auto* allocFn = runtime_.declare("bz_array_alloc", ptrTy(), {i64(), i64()});
        llvm::Value* arr = builder_.CreateCall(
            allocFn, {builder_.getInt64(esz), builder_.getInt64(cap)},
            "fcl.borrow.arr");
        // Borrowing form — no element disposer (the runtime header disposer
        // is null). Mirrors the literal arm's call when name is "Array" (a
        // borrowing family); the OwningArray stampOwningElemDisposer call
        // happens only in the owning form below.
        if (n > 0) {
            auto* addFn = runtime_.declare("bz_array_add",
                llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy(), i64()});
            for (std::size_t i = 0; i < n; ++i) {
                if (!cl->elements[i]) continue;
                llvm::Value* ev = lowerExpr(*cl->elements[i]);
                if (!ev) {
                    // #1386: ICE — lowerExpr returned null for a user-type
                    // FCL literal element. Same posture as the built-in
                    // literal arms.
                    ctx_.diagnostics().report(
                        Severity::Error,
                        cl->elements[i]->span.begin,
                        "internal: lowerExpr returned null for "
                        "FromCollectionLiteral element — #2957");
                    continue;
                }
                // §8.6: box a value-typed source against an interface/object
                // element type.
                if (elemTy) ev = boxForTarget(ev, elemTy, cl->elements[i].get());
                // fix #10765 (§5.1 / §15.4 / §15.4.1, v0.361): the ONE element
                // conversion, at the factory parameter's element type — a
                // 4-byte int / float element was read as 8 bytes by
                // `bz_array_add` (stack-buffer-overflow) at a `double` span.
                if (elemTy)
                    ev = coerceArrayElementToElementType(
                        ev, elemTy, cl->elements[i].get());
                // §5.1: widen/narrow a numeric element to the declared
                // element type.
                if (ev->getType() != elemLlvmTy) {
                    if (ev->getType()->isIntegerTy() &&
                        elemLlvmTy->isIntegerTy()) {
                        unsigned eb = ev->getType()->getIntegerBitWidth();
                        unsigned db = elemLlvmTy->getIntegerBitWidth();
                        ev = db > eb
                                 ? builder_.CreateSExt(ev, elemLlvmTy)
                                 : builder_.CreateTrunc(ev, elemLlvmTy);
                    }
                }
                llvm::AllocaInst* slot = entryAlloca(ev->getType());
                builder_.CreateStore(ev, slot);
                builder_.CreateCall(addFn, {arr, slot, builder_.getInt64(esz)});
            }
        }
        // Build the ReadOnlyArraySpan<U> value { ptr source=arr, i32 start=0,
        // i32 length=n }. The bz_array_t backing is scope-end-disposed
        // (registered below) — released "after the call returns" per §15.4.1
        // "Lowering" Borrowing form. Scope-end is a sound relaxation: the
        // factory must not retain the span beyond its own execution, so
        // nothing in the callee depends on the backing outliving the call,
        // and the per-call allocation is reclaimed before the enclosing
        // scope exits anyway. The borrowing form owns no elements (a
        // null per-element disposer), so the reclamation is the backing
        // free only.
        llvm::AllocaInst* arrSlot = entryAlloca(ptrTy());
        builder_.CreateStore(arr, arrSlot);
        argVal = buildArraySpan(arr, builder_.getInt32(0),
                                builder_.getInt32(static_cast<unsigned>(n)));
        // Register scope-end disposal of the bz_array_t backing. The
        // `collection` Disposal kind fires bz_array_free(slot, disposer) on
        // BOTH the normal and unwind exits of the enclosing scope — so a
        // throwing FCL factory (an edge case the spec doesn't explicitly
        // cover, but worth doing right) reclaims the backing via the
        // exception path's emitDisposals loop rather than leaking.
        if (!disposeStack_.empty()) {
            Disposal d{arrSlot, nullptr};
            d.collection = true;  // bz_array_free path; elemDisposer = null
                                   // (borrowing form owns no elements)
            disposeStack_.back().push_back(d);
        }
    }
    // ─── OWNING form ───────────────────────────────────────────────────────
    // Build an `owned OwningArray<U>` temporary via the same machinery as a
    // built-in OwningArray literal, then pass it (by value, ownership
    // transfer) into the factory. materializeHeapCollectionLiteral does the
    // bz_array_alloc + bz_array_add + disposer-stamp + partial-fill-throw
    // unwind cleanup the #2771/#2635 spec-correct arm requires, so we
    // delegate rather than reimplement.
    //
    // We synthesise a concrete `OwningArray<U>` TypeRef (the same shape
    // builtinByteArrayTypeRef uses for `Array<byte>`): Named, declaration
    // null (the #2997 empty-moduleName split identifies built-ins; the
    // OwningArray head passes the #1414 stage-3 registry test), astNode
    // `OwningArray`, genericArgs[0] = elemTy.
    else if (paramName == "OwningArray") {
        // The factory's parameter carries an `owned` modifier per the spec
        // example; sema's `modifier == "owned"` path applies, so the
        // materializer does not need to dispose the array after the call
        // (ownership transfers into the callee, exactly like a regular
        // owned-parameter argument). A non-owned parameter is an
        // unrecognized signature for §15.4.1; decline.
        if (param->modifier != "owned") return nullptr;
        // Synthesize a fresh OwningArray<U> TypeRef (no AST — same trick
        // as builtinByteArrayTypeRef / builtinTaskArrayTypeRef).
        sema::TypeRef* ownArrTy = ctx_.makeTypeRef();
        ownArrTy->kind = sema::TypeRef::Kind::Named;
        ownArrTy->declaration = nullptr;
        auto* qn = new ast::QualifiedName;
        qn->parts.push_back("OwningArray");
        auto* t = new ast::Type;
        t->kind = ast::TypeKind::Named;
        t->name.reset(qn);
        ownArrTy->astNode = t;
        if (elemTy) ownArrTy->genericArgs.push_back(
            const_cast<sema::TypeRef*>(elemTy));
        // Materialize the literal as if `using var tmp: OwningArray<U> :=
        // [e1, …]` — returns a `ptr` to the freshly-allocated bz_array_t.
        // The element-policy stamping + exception-path cleanup are
        // inherited unchanged. Ownership transfers into the call below
        // (the parameter is `owned`); no caller-side disposal.
        argVal = materializeHeapCollectionLiteral(cl, ownArrTy);
        if (!argVal) return nullptr;
    }
    else {
        // Unrecognised `FromCollectionLiteral` signature — neither
        // ReadOnlyArraySpan nor OwningArray. §15.4.1 lists exactly two;
        // anything else is a programmer error the sema gate should have
        // caught (and a future fix may reject here with a sourced
        // diagnostic).
        return nullptr;
    }

    if (!argVal) return nullptr;
    // fix #10780 (§15.4.1 / §14.1, v0.361): §15.4.1's lowering says the
    // literal "emits `C<U>.FromCollectionLiteral(thatSpan)`" — the factory is
    // called at the TARGET'S INSTANTIATION, so the callee's `T` is `U`.
    // Called at the ERASED TEMPLATE instead, the callee's `T` was the i32
    // PLACEHOLDER: it read the span at a 4-byte stride while the caller wrote
    // it at the instantiated width, and it built an i32-shaped `Array<T>`
    // (MEASURED on r30-c1: the elements came back as 8.836315602e-314 / 0 —
    // the raw bits of the source literals).
    //
    // §14.1's monomorphization: build the factory's body under the target's
    // instantiation through `buildSpecializedMethodFn` — the ONE
    // generic-method instantiation path (the same one the instance-call path
    // uses for `bag.At(0)`, and the same save/restore discipline).
    llvm::Function* callee = fclFn;
    if (!targetSubstLl.empty()) {
        CallableInfo ci;
        if (callableInfo(fclMs, ci)) {
            auto savedLl = subst_.llvmTypes();
            auto savedSm = subst_.semaTypes();
            subst_.unscopedWrite().llvmTypes = targetSubstLl;
            subst_.unscopedWrite().semaTypes = targetSubstSema;
            llvm::Function* specFn =
                buildSpecializedMethodFn(fclMs, ci, {argVal->getType()});
            subst_.unscopedWrite().llvmTypes = std::move(savedLl);
            subst_.unscopedWrite().semaTypes = std::move(savedSm);
            if (specFn && specFn->arg_size() == 1 &&
                specFn->getArg(0)->getType() == argVal->getType())
                callee = specFn;
        }
    }
    // Emit the static call. fclFn's signature: (paramType) -> owned C<U>
    // (a `ptr`). No receiver argument (it's static); no `this` to bind.
    // The result is an owned `ptr` — exactly the shape lowerLocalDecl /
    // field-init / return / call-arg expect from materializeHeapCollectionLiteral,
    // so the four positional arms reuse their existing slot-allocation +
    // disposal-registration logic with no further changes.
    //
    // The borrowing form's bz_array_t backing is reclaimed via the
    // Disposal entry pushed above — scope-end (normal AND unwind) release
    // per §15.4.1 "Lowering" Borrowing form. No immediate-after-call free
    // is needed; the registration handles both exits.
    return builder_.CreateCall(callee, {argVal}, "fcl.result");
}


// #999 / stdlib §10: build (once) a concrete `Array<byte>` sema::TypeRef for the
// byte-array FFI factory arguments (RawBytes.From / CString.FromBytes). Shaped
// exactly like makeConcreteCollectionResult's Array<byte> (Named, no declaration,
// a static "Array" astNode, genericArgs[0] = byte) so materializeHeapCollection-
// Literal's name/element-size/element-coercion logic produces the same bz_array_t
// a `using var b: Array<byte> := […]` would.
const sema::TypeRef* Emitter::builtinByteArrayTypeRef() {
    static const ast::Type* kArrayAstNode = []() -> ast::Type* {
        auto* qn = new ast::QualifiedName;
        qn->parts.push_back("Array");
        auto* t = new ast::Type;
        t->kind = ast::TypeKind::Named;
        t->name.reset(qn);
        return t;
    }();
    auto* tr = ctx_.makeTypeRef();
    tr->kind = sema::TypeRef::Kind::Named;
    tr->declaration = nullptr;
    tr->astNode = kArrayAstNode;
    tr->genericArgs.push_back(
        ctx_.primitiveTypeRef(sema::PrimitiveType::Byte, /*nullable=*/false));
    return tr;
}

// #1501 / stdlib §6.7 / §30.10: build (once) a concrete
// `Array<Task>` sema::TypeRef for the Task.WhenAny/WhenAll `tasks` argument.
// `Task.WhenAny(tasks: Array<Task>)` and `Task.WhenAll(tasks: Array<Task>)`
// are compiler intrinsics with no MethodDecl params, so — exactly like the
// byte-array FFI factories (#999) — sema never assigns the literal argument
// a target type, and a bare `lowerExpr` on a CollectionLiteralExpr returns
// null (§15.4: a collection literal is not a general expression value). The
// element type is a bare `Task` (Named, no declaration, no generic args) —
// mirrors sema's `makeTaskTypeRef` (ExprTypecheck_Calls.cpp) — since a
// borrowing `Array<Task>` element is an opaque task handle regardless of the
// awaited T; `lowerTypeRef`/`collectionElemSize` resolve it to a bare `ptr`.
const sema::TypeRef* Emitter::builtinTaskArrayTypeRef() {
    static const ast::Type* kArrayAstNode = []() -> ast::Type* {
        auto* qn = new ast::QualifiedName;
        qn->parts.push_back("Array");
        auto* t = new ast::Type;
        t->kind = ast::TypeKind::Named;
        t->name.reset(qn);
        return t;
    }();
    static const ast::Type* kTaskAstNode = []() -> ast::Type* {
        auto* qn = new ast::QualifiedName;
        qn->parts.push_back("Task");
        auto* t = new ast::Type;
        t->kind = ast::TypeKind::Named;
        t->name.reset(qn);
        return t;
    }();
    auto* elem = ctx_.makeTypeRef();
    elem->kind = sema::TypeRef::Kind::Named;
    elem->declaration = nullptr;
    elem->astNode = kTaskAstNode;
    auto* tr = ctx_.makeTypeRef();
    tr->kind = sema::TypeRef::Kind::Named;
    tr->declaration = nullptr;
    tr->astNode = kArrayAstNode;
    tr->genericArgs.push_back(elem);
    return tr;
}

// #1501 / stdlib §6.7 / §30.10: lower the `tasks` argument of
// Task.WhenAny/WhenAll. When the argument is an inline collection literal
// `[t1, t2, …]` (the natural "select" idiom pairing WhenAny with per-branch
// Receive tasks), materialize it into an owned `Array<Task>` temporary via the
// same construction machinery a `using var tasks: Array<Task> := […]` local
// uses. Returns {value, isLiteralTemp}: the caller (WhenAny/WhenAll lowering)
// must free a literal temp SYNCHRONOUSLY, immediately after the runtime call
// that consumes it — NOT via scope-end disposeStack_ registration, and NOT
// via a spilled `using var`-style local. Reason: bz_task_when_any/bz_task_
// when_all read every element out of the array synchronously (bz_array_get in
// their loop) before returning and never retain the array pointer, so the
// temp has no use beyond that one call — but an intervening `await` (the
// aggregate is essentially always awaited next) can genuinely suspend the
// enclosing async state machine, and collectSuspendLocals (LlvmBackend_
// Iterators.cpp) only scans AST-level `LocalDeclStmt`s to decide which
// allocas get a frame field spilled/restored across a suspend/resume
// boundary (LlvmBackend_Async.cpp emitAwaitSuspend). A synthetic temp with no
// LocalDeclStmt is invisible to that pass, so a deferred (scope-end) free
// read back an uninitialized/reused native stack slot from the FRESH stack
// frame of the resumed continuation — bz_array_free on garbage, observed as a
// flaky `free(): invalid pointer` abort. Freeing immediately, before any
// suspend point can occur, sidesteps the hazard entirely. A non-literal
// argument (an existing `Array<Task>` local or expression, unaffected by any
// of this — its own `using var`/registerUnwindOwnedLocal disposal already
// correctly spills/restores) is plain lowerExpr, isLiteralTemp=false.
std::pair<llvm::Value*, bool> Emitter::lowerTaskArrayArg(
        const ast::Expr& argExpr) {
    if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(&argExpr)) {
        llvm::Value* arr =
            materializeCollectionLiteralForArg(cl, builtinTaskArrayTypeRef());
        return {arr, arr != nullptr};
    }
    return {lowerExpr(argExpr), false};
}

// #1501: free a literal temp `Array<Task>` built by lowerTaskArrayArg,
// synchronously, right after the runtime call that borrowed it — see
// lowerTaskArrayArg's comment for why this must NOT be a deferred
// (scope-end) disposal. The array holds borrowed (non-owning) Task element
// pointers (bare `Task`'s ElementPolicy is Value/no-disposer — see
// builtinTaskArrayTypeRef), so freeing it never touches the individual tasks.
void Emitter::freeTaskArrayArgTemp(llvm::Value* arr) {
    auto* freeFn = runtime_.declare("bz_array_free", llvm::Type::getVoidTy(llvm_),
                                    {ptrTy(), ptrTy()});
    builder_.CreateCall(freeFn,
        {arr, llvm::ConstantPointerNull::get(ptrTy())});
}


// #999 / stdlib §10 / §15.4: lower the single `Array<byte>` BORROW argument of a
// byte-array FFI factory (RawBytes.From / CString.FromBytes). These intrinsic
// sites have a dedicated call-lowering path (not buildOrderedArgs) that lowered
// the argument via lowerExpr — which returns null for a CollectionLiteralExpr, so
// `RawBytes.From([10,20])` dereferenced a garbage pointer and crashed (#999). The
// factory copies the bytes (stdlib §10: independent buffer) and only borrows the
// source, so materialize the literal into an owned Array<byte> temporary and
// register its scope-end disposal (disposed exactly once on the normal AND unwind
// paths). A non-literal argument: lower via lowerExpr and — for a plain `var`
// (non-using) local — register its scope-end collection disposal exactly once
// (#998 / §28.3), since the non-using lowerStmt path calls only
// registerUnwindOwnedLocal, which skips collection types.
llvm::Value* Emitter::lowerByteArrayFactoryArg(const ast::Expr& argExpr) {
    if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(&argExpr)) {
        const sema::TypeRef* byteArr = builtinByteArrayTypeRef();
        llvm::Value* coll = materializeCollectionLiteralForArg(cl, byteArr);
        if (!coll) return nullptr;
        llvm::AllocaInst* slot = entryAlloca(coll->getType());
        builder_.CreateStore(coll, slot);
        if (!disposeStack_.empty())
            disposeStack_.back().push_back(
                buildCollectionTempDisposal(slot, byteArr));
        return coll;
    }
    // #998 / §28.3: when the argument is a plain `var` (non-using) local of
    // collection type (e.g. `var b: Array<byte>`), no scope-end disposal is
    // registered at declaration time — the non-using lowerStmt path calls only
    // registerUnwindOwnedLocal, which skips collections (§28.3 covers
    // class instances, not collection builtins). Register the caller's array for
    // scope-end disposal here, on the NORMAL AND UNWIND paths, so the factory
    // merely borrows the bytes while the caller disposes exactly once at scope end.
    //
    // Guards:
    //   isUsing — a `using var b` already has disposal from registerUsingDisposal;
    //             skip to prevent double-free.
    //   alreadyReg — if the same local is passed to multiple FFI calls in the same
    //             scope (e.g. RawBytes.From(b); RawBytes.From(b)), only register
    //             disposal once to prevent double-free at scope exit.
    //   scope depth — register in the scope where the local was declared
    //             (declScopeDepth_), not necessarily the innermost scope; this is
    //             correct whether the call is in the same or a nested scope.
    //   owning frame — fix #4526, below: only when the local is THIS frame's.
    if (!disposeStack_.empty()) {
        if (sema::Symbol* rawSym = ctx_.exprSymbol(argExpr)) {
            if (auto* loc = dynamic_cast<sema::LocalSymbol*>(rawSym)) {
                // fix #4526 (§27.5 / §28.3 / §28.9, v0.306): and only when the
                // local belongs to the frame being lowered. `locals_.find`
                // below LOOKS like that check and is not: inside a lambda body
                // `locals_` also holds the CAPTURED decls (the restored
                // cell-backed slots), so a captured `Array<byte>` passed to
                // this factory took the depth `declScopeDepth_` recorded for
                // the DECLARING method and indexed the lambda's own,
                // freshly-cleared `disposeStack_` with it — registering the
                // CALLER's array for disposal at the LAMBDA's scope end.
                // Measured on origin/main (6c05b4cf): after one call to
                // `f` in `var b := new Array<byte>(4, byte(7)); var f :=
                // lambda(): int => do using var rb := RawBytes.From(b); …`,
                // `b.Count` reads 0, a second `RawBytes.From(b)` copies
                // nothing, and `b[0]` raises IndexOutOfRangeException.
                //
                // Falling back to this body's innermost scope would be no
                // better — the array is not this frame's to dispose at ANY of
                // its scopes — so the right answer is to register nothing and
                // leave the local to its own frame. `declScopeDepthFromOtherFn`
                // asks exactly that and nothing more: a local with NO recorded
                // depth keeps the pre-existing innermost-scope fallback, which
                // #998's own shape relies on.
                if (loc->decl && declScopeDepthFromOtherFn(loc->decl))
                    return lowerExpr(argExpr);
                if (!loc->isUsing && loc->decl) {
                    auto slotIt = locals_.find(loc->decl);
                    if (slotIt != locals_.end()) {
                        llvm::AllocaInst* argSlot = slotIt->second;
                        // Determine the scope in which this local was declared.
                        // fix #4526: through the single accessor, which returns
                        // an index only for a depth THIS body recorded — the
                        // cross-frame case already returned above, so the only
                        // remaining decline is "never recorded", whose
                        // innermost-scope fallback is the pre-existing one.
                        std::size_t depth = disposeStack_.size() - 1;
                        std::size_t declIdx = 0;
                        if (declScopeDisposeIndex(loc->decl, declIdx))
                            depth = declIdx;
                        // Check if already registered (guard against double-registration).
                        bool alreadyReg = false;
                        for (const auto& d : disposeStack_[depth])
                            if (d.slot == argSlot &&
                                    (d.collection || d.dict || d.linkedList)) {
                                alreadyReg = true;
                                break;
                            }
                        if (!alreadyReg) {
                            const sema::TypeRef* byteArr = builtinByteArrayTypeRef();
                            disposeStack_[depth].push_back(
                                buildCollectionTempDisposal(argSlot, byteArr));
                        }
                    }
                }
            }
        }
    }
    return lowerExpr(argExpr);
}


// #999 / §15.4 / §28.3: build the scope-end Disposal entry for an owned temporary
// heap collection materialized for a BORROW call-argument. The temp is an owned
// local: the callee borrows it for the call duration, then it is disposed exactly
// once at scope exit on the normal AND unwind paths (disposeStack_ fires on both).
// The selection mirrors the `using var` collection / linked-list / dict
// registration in lowerLocalDecl (LlvmBackend_Setup.cpp ~6281–6430): the right
// runtime free (bz_array_free / bz_llist_free / bz_dict_free) and the right
// per-element disposer (class/interface owning thunk, owning Shared/Weak release,
// or a borrowing-string +1 release). `slot` is an alloca holding the collection
// pointer. NOT called for an `owned` parameter — ownership transfers into the
// callee, so the caller registers no disposal (§28.3).
Emitter::Disposal Emitter::buildCollectionTempDisposal(
        llvm::Value* slot, const sema::TypeRef* collTy) {
    // `slot` is null for the one caller that wants the POLICY alone
    // (stampErasedDisposalRecord, fix #8533), which never emits the Disposal.
    auto* alloca = llvm::cast_or_null<llvm::AllocaInst>(slot);
    // fix #10831 (§15.1 / §15.4 / §28.3, v0.363): an INLINE-ARRAY target
    // `[N]T` is a §15.1 VALUE type — an aggregate of N elements, not a heap
    // collection — so it has NO backing to release. The same-module twin
    // registers no disposal for an inline-array literal at all (the
    // explicit-argument arm in `buildOrderedArgs`, LlvmBackend_Assign.cpp, and
    // the `formalTy->kind != InlineArray` guard on the default-value path in
    // the same file — "it is materialized now, but as an aggregate, not as an
    // owned heap object", fix #10214), so the classifier must agree: an
    // inline-array target gets NO free.
    //
    // THE DEFECT (MEASURED on r30-c1 @ 56532d8a9, a REAL two-module build —
    // `bezelc -c lib.bzl` then `bezelc --import lib.o app.bzl`). The library
    //
    //     public static method Inl(a: [3]int): int
    //
    // called as `L.Inl([1, 2, 3])` — the IMPORTED channel's literal arm
    // materializes the aggregate correctly (the callee read it and printed
    // `7`) and then registers the scope-end disposal through THIS classifier.
    // The classifier read an inline-array target as an array-backed heap
    // collection, so the scope exit emitted `bz_array_free` on the slot
    // holding the `[3 x i32]` AGGREGATE:
    //
    //   AddressSanitizer: SEGV on unknown address 0x000200000011
    //     #0 bz_array_drop_all_str_dict_keys(void*, bool) bezel_runtime_collections.cpp:457
    //     #1 bz_array_free bezel_runtime_collections.cpp:1455
    //
    // — the aggregate's bytes read as a `bz_array_t*` (exit 139, the value
    // already printed). An INERT disposal is the right answer: the slot holds
    // a value, and a value has nothing to free.
    if (collTy && collTy->kind == sema::TypeRef::Kind::InlineArray) {
        Disposal d{alloca, nullptr};
        return d;
    }
    // fix #2957 (§15.4.1, v0.240): a USER-DEFINED class type (a FCL factory's
    // `owned C<U>` result) — dispose via the class's vtable slot-2 Dispose,
    // NOT via bz_array_free (the previous fall-through treated every
    // collection target as an array, so a `Consume([…])` call-arg whose
    // parameter is a user class would free the Bag pointer as if it were a
    // bz_array_t* → UAF / SEGFAULT, observed as the call-arg-pos #2957 SEGV).
    // The `cls`-set Disposal entry is the same shape `registerUsingDisposal`
    // uses for a `using var x: C := …` and dispatches through `cls`'s
    // disposerFns_ (the class's Dispose method). Mirrors the FCL result
    // being an `owned C<U>` in the four positional arms.
    if (collTy->declaration &&
        (collTy->declaration->kind == ast::TypeDeclKind::Class ||
         collTy->declaration->kind == ast::TypeDeclKind::Interface)) {
        Disposal d{alloca, collTy->declaration};
        d.dynamicDispose = true;  // emit vtable slot-2 dispatch (any class)
        return d;
    }
    if (vtablelessBuiltinReleaseIsKnown(builtinTypeName(collTy)) ||
        isBuiltinExceptionHead(collTy) || builtinTypeName(collTy) == "Shared") {
        Disposal d{alloca, nullptr};
        d.dynamicDispose = isBuiltinExceptionHead(collTy);
        d.sharedHandle = builtinTypeName(collTy) == "Shared";
        if (!d.dynamicDispose && !d.sharedHandle)
            d.vtablelessBuiltin = std::string(builtinTypeName(collTy));
        return d;
    }
    // fix #5328 item 4 (§15.4 / §28.3, v0.313): the previous `isOwning`
    // check read `collTy->astNode` directly, which is null for an IMPORTED
    // formal's TypeRef (the name lives on `importedName`). An imported
    // `borrow OwningArray<Box>` formal therefore had `isOwning = false`, the
    // borrowed-element policy was applied instead of the owning one, and each
    // `new Box()` element leaked (400 allocations / 200 calls under ASan).
    // Use builtinTypeName which consults both astNode and importedName.
    const bool isOwning =
        common::isOwningPrefixedName(builtinTypeName(collTy)) ||
        builtinTypeName(collTy) == "IOwningCollection" ||
        builtinTypeName(collTy) == "IOwningList";
    auto isStrElem = [&](const sema::TypeRef* el, bool owning) {
        if (!el || el->nullable) return false;
        ElementPolicy p = elementPolicyFor(el, owning);
        return p.cat == ElementPolicy::Category::RuntimeManaged &&
               el->kind == sema::TypeRef::Kind::Primitive &&
               el->primitive == sema::PrimitiveType::String;
    };
    // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): the same test with the
    // `!nullable` gate GONE — a `string?` element is the same §28.11
    // *runtime-managed reference* row as a `string` one (§3.6's *Nullable forms*
    // rule reads the element category of `V?` as `V`, nullability stripped), so
    // the collection co-owns a +1 per element and releases it at its free
    // (`null` is the null-safe retain/release no-op). Used ONLY where the
    // matching per-element RETAIN is also in place: the array-backed family
    // (`arrIsStringElem` in LlvmBackend_Calls.cpp, `litIsStrArr` in
    // materializeHeapCollectionLiteral), the borrowing dictionary's value
    // (`dictIsStringValue`, #8207) and — since #9107 — the LINKED LIST
    // (`llIsStrElem` in LlvmBackend_Calls3.cpp, `llitIsStrElem` in
    // materializeHeapCollectionLiteral, the source constructor's
    // `ctorRetainStr` in LlvmBackend_Exprs2.cpp). The dict-backed-SET arm
    // keeps the `!nullable` gate above — its per-element retain is still
    // `!nullable`-gated, so releasing a `string?` there would be an unpaired
    // release (the double-free direction).
    // fix #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): the RESOLVING form of
    // the string-element test, for the kinds whose slot reference the
    // collection gives back ITSELF (the ARRAY family) — the
    // free must read the SAME element type the insert read, and §3.6's rule 2
    // evaluates the element category at each instantiation, after substituting
    // the type arguments (§14.1's monomorphization keeps the DECLARATION's
    // spelling, so inside a monomorphized generic body the collection's
    // `genericArgs[0]` is still the placeholder type parameter `T`).
    // The `!nullable`-gated `isStrElem` above stays the LINKED-LIST's and the
    // DICTIONARY's test — their per-element retain is `!nullable`-gated too.
    auto isStrElemResolved = [&](const sema::TypeRef* el, bool owning) {
        if (!el) return false;
        ElementPolicy p = elementPolicyFor(el, owning);
        return p.cat == ElementPolicy::Category::RuntimeManaged &&
               isStringElementSlotPaired(collTy, el);
    };

    // LinkedList / OwningLinkedList → bz_llist_free.
    if (isLinkedListTypeName(collTy)) {
        Disposal d{alloca, nullptr};
        d.linkedList = true;
        const sema::TypeRef* el =
            (!collTy->genericArgs.empty()) ? collTy->genericArgs[0] : nullptr;
        d.collectionElemDisposer = elementPolicyFor(el, isOwning).disposerThunk;
        // fix #9107 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate is
        // GONE — `isStrElemResolved` is the same test #9064 uses for the
        // array-backed family: a `string?` element is the same §28.11
        // *runtime-managed reference* row as a `string` one (§3.6's *Nullable
        // forms* rule reads the element category of `V?` as `V`, nullability
        // stripped), so the linked list co-owns a +1 per element — taken at
        // insert by `llIsStrElem` / `llitIsStrElem` / the source constructor's
        // `ctorRetainStr` — and gives it back here.
        // (fix-forward #9100, v0.359: the linked list is now a PAIRED kind, so
        // `isStrElemResolved` reads the SUBSTITUTED element type here, as
        // every linked-list insert does — `isSlotReferencePairedCollectionName`.)
        if (!d.collectionElemDisposer && isStrElemResolved(el, /*owning=*/false))
            d.collectionElemDisposer = stringElementReleaseThunk();
        return d;
    }

    // Dictionary / OwningDictionary → bz_dict_free.
    if (isDictTypeName(collTy)) {
        Disposal d{alloca, nullptr};
        d.dict = true;
        const sema::TypeRef* vTy =
            (collTy->genericArgs.size() > 1) ? collTy->genericArgs[1] : nullptr;
        d.dictValueDisposer = elementPolicyFor(vTy, isOwning).disposerThunk;
        if (!d.dictValueDisposer)
            d.dictValueDisposer = dictValueBoxFreer(collTy);
        if (!d.dictValueDisposer && !isOwning && isStrElem(vTy, /*owning=*/false))
            d.dictValueDisposer = stringElementReleaseThunk();
        // #9543 lane A (§28.9 / §28.11, v0.361; stdlib §4.8, §4.17): a
        // borrowing dictionary's function VALUE slot is paired — every store
        // took a reference of the slot's own — so the free gives each back.
        if (!d.dictValueDisposer && !isOwning && isDictFnValueSlotPaired(collTy))
            d.dictValueDisposer = fnSlotReleaseThunk(FnSlotSink::DictionaryValue);
        return d;
    }

    // #1012 / §4.10: a dict-backed Set/OwningSet (a generic-dict-eligible element —
    // record, non-nullable primitive/enum, or string) frees via bz_dict_free (the
    // struct AND its entries), not bz_array_free — the latter leaks the bz_dict
    // struct. String elements are KEYS released via dictStringKeys before the free;
    // value-type/record/enum keys carry no per-element obligation. A class/
    // interface/nullable element is NOT dict-eligible (genericBackingType returns
    // null) → that Set is array-backed and falls through to bz_array_free below.
    const sema::TypeRef* el =
        (!collTy->genericArgs.empty()) ? collTy->genericArgs[0] : nullptr;
    // fix #5328 item 4 (§15.4 / §28.3, v0.313): same importedName-vs-astNode
    // issue as the isOwning fix above — use builtinTypeName here too.
    //
    // fix-forward #6776 (§28.3 / §28.8 / stdlib §4.18, v0.340): `SortedSet`
    // joins the set-family test. `SortedSet<T>` is hash-backed at construction
    // for every generic-dict-eligible `T` (the same `genericBackingType` gate),
    // exactly as `Set<T>` is, and the two explicit-Dispose arms in this file
    // (the `isSetFamilyHead` / `isSetName` tests near `freeIsDict`) already
    // name all three heads. This builder did not, so every one of its twelve
    // callers — the §28.8 owned-parameter auto-drop (`registerUnwindOwnedParam`),
    // the async-frame capture release (#6368), the temp-receiver and
    // literal-argument disposals — freed a `SortedSet<int>` / `SortedSet<string>`
    // table through `bz_array_free`. Before #6776 moved `bz_array_t`'s fields
    // that only leaked the table (the dict prefix aliased the old array header);
    // now it reads `data` off the dict's `capacity` word. MEASURED on 78d28fd2,
    // ASan armed, 100 iterations: `method Sink(owned v: SortedSet<int>)` called
    // as `Sink(move x)` → SEGV in bz_array_free from the callee's scope end;
    // `SortedSet<string>` the same (pre-#6776: rc 134). The `Set<T>` twin was
    // already routed here and is clean on the same binary, so the head test
    // was the whole defect.
    std::string_view setName = builtinTypeName(collTy);
    bool isSetName = (setName == "Set" || setName == "OwningSet" ||
                      setName == "SortedSet");
    bool setDictBacked = isSetName &&
        genericBackingType(collTy, 0, /*isSet=*/true, nullptr) != nullptr;
    if (setDictBacked) {
        Disposal d{alloca, nullptr};
        d.dict = true;
        if (isStringElementSlotPaired(collTy, el)) d.dictStringKeys = true;
        return d;
    }

    // Array-backed: Array/OwningArray/Set/OwningSet/Stack/Queue and owned forms
    // → bz_array_free with the per-element disposer.
    Disposal d{alloca, nullptr};
    d.collection = true;
    d.collectionElemDisposer = elementPolicyFor(el, isOwning).disposerThunk;
    // fix #10123 (stdlib §4.9 / §28.11 / §28.5, v0.363): an OWNING
    // collection whose ELEMENTS are §4.9 `DrainedEntry<K, V>` structs owns
    // every entry, and the entry is LOWERED as the by-value `{K, V}` struct —
    // so the ordinary element disposer (a VALUE row, no vtable) and
    // `bz_array_free`'s STRIDE-8 element walk cannot serve it. The
    // collection's free runs the entry walk itself, at the element's own
    // stride.
    markDrainedEntryElementCollection(d, el, isOwning);
    // fix #9064 / §3.6 / §28.11 (v0.359): the ARRAY-backed family takes a +1
    // per string element (the `arrIsStringElem` retain in
    // LlvmBackend_Calls.cpp and the `litIsStrArr` retain in
    // materializeHeapCollectionLiteral), so its free gives one back per slot
    // — a `string?` element included (the same §28.11 *runtime-managed
    // reference* row as `string`; null is the null-safe retain/release
    // no-op).
    // fix #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): the ARRAY family's
    // free gives the slot's reference back, so it must read the SAME element
    // type the insert read — the SUBSTITUTED one (§3.6's rule 2 evaluates the
    // element category at each instantiation, after substituting the type
    // arguments; §14.1's monomorphization keeps the DECLARATION's spelling, so
    // inside a monomorphized generic body the collection's `genericArgs[0]` is
    // still the placeholder type parameter `T`). The other array-backed kinds
    // keep the declaration-site reading: their removal path does not give the
    // slot's reference back (the STACK / QUEUE, issue #8453).
    if (!d.collectionElemDisposer &&
        isStrElemResolved(el, /*owning=*/false))
        d.collectionElemDisposer = stringElementReleaseThunk();
    // §36.7 (v0.387) #2615: behind `ICollection<T>`, `IReadOnlyCollection<T>` and
    // `IOwningCollection<T>` the kind of the collection is known at run time only.
    // An `ICollection` of functions is an array or a list; a stack and a queue,
    // whose slots do not count a function, implement the read-only interface alone.
    d.collIfaceRuntimeKind = isCollectionInterfaceName(collTy);
    if (!d.collectionElemDisposer && builtinTypeName(collTy) == "ICollection" &&
        isFunctionElementSlotPaired(std::string_view("Array"), el))
        d.collectionElemDisposer = functionElementReleaseThunk();
    return d;
}


// fix #1070 / #1069 / stdlib §4.10 / §15.4: materialize a `Set<C>`/`OwningSet<C>`
// sequence literal whose element is a CLASS or INTERFACE — the array-backed set.
//
// genericBackingType declines every class element, so such a set is NOT hash-
// backed: `new Set<C>()` / `new OwningSet<C>()` fall through lowerNew to
// bz_array_alloc, and `.Add` dedup-appends into that bz_array_t with a linear
// §8.3-equality scan (#837). This builds the SAME object from a literal, reusing
// the same allocation (bz_array_alloc) and the same per-element insertion
// (emitArrayBackedSetInsert — shared with `.Add`/`.UnionWith`), so a literal-
// built class-element set is bit-for-bit what `new` + `.Add` builds and every
// read (`Count` → bz_array_len, `Contains`/`in` → the linear scan, `for`-in →
// lowerArrayFor, scope-end disposal → bz_array_free with the element disposer)
// already agrees with it.
//
// §4.10 dedup: duplicates are collapsed, the FIRST textual occurrence retained;
// for `OwningSet<T>` "each later duplicate's owned element is disposed at
// construction" — emitArrayBackedSetInsert's dup branch calls the per-element
// disposer, which elementPolicyFor yields only for the owning family (a
// borrowing `Set<C>` holds borrows and disposes nothing).
//
// §15.4 L2170 (#1292): if an element expression THROWS partway, the elements
// already inserted and the partially-filled backing must be disposed on the
// unwind edge, exactly as the scope-end disposal would — mirrored from
// materializeHeapCollectionLiteral. The disposed-on-dup element is not in the
// array, so no slot is freed twice.
//
// Returns null (caller's safe no-op) when the element is neither dict-backed nor
// a class/interface — a shape sema has already diagnosed.
llvm::Value* Emitter::materializeArrayBackedSetLiteral(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* setTy) {
    if (!cl || cl->isDict || !setTy) return nullptr;
    noteFnAtObjectLiteral(*cl, setTy);   // #5978: see `fnAtObject_`
    if (!collectionElemIsClass(setTy, 0)) return nullptr;
    const sema::TypeRef* elemRef =
        (!setTy->genericArgs.empty()) ? setTy->genericArgs[0] : nullptr;
    if (!elemRef) return nullptr;
    // fix-forward #6776 (§2.5, v0.340): `headName()` with no astNode gate. An
    // IMPORTED formal's `OwningSet<T>` (astNode-less, head in `importedName`,
    // the #5328 shape routed here by builtinTypeName) must read as owning too.
    std::string_view name = setTy->headName();
    bool owning = common::isOwningPrefixedName(name);
    llvm::Function* dupDisposer =
        elementPolicyFor(elemRef, owning).disposerThunk;
    int64_t esz = collectionElemSize(setTy);

    // --- 1. Allocate the bz_array_t backing (same call lowerNew emits). ---
    int64_t cap = std::max<int64_t>(16, (int64_t)cl->elements.size());
    auto* allocFn = runtime_.declare("bz_array_alloc", ptrTy(), {i64(), i64()});
    llvm::Value* arr = builder_.CreateCall(
        allocFn, {builder_.getInt64(esz), builder_.getInt64(cap)}, "slit.arr");
    stampBuiltinTypeDesc(arr, setTy);  // fix #6776 (§8.2): the type tag
    // fix #2635 (#2608 residual): the array-backed `OwningSet<T>` literal is
    // the second construction site that skipped the stamp. Tagged here for
    // CONSISTENCY of the invariant "an owning bz_array_t is always tagged at
    // construction", not because a leak is reachable through it today: per
    // #401 only Array/OwningArray implement the read-only list interfaces, so
    // a set's header disposer is never read by bz_array_free_dynamic. NOT
    // separately probed — same status as the OwningStack/OwningQueue/OwningSet
    // tags #2608 records as inferred. `owning` is the concrete head test.
    stampOwningElemDisposer(arr, elemRef, owning);
    // #9543 lane C (§28.9 / §8.1, v0.361): a `Set<Object>` literal pairs the
    // function values it holds (stamped while still empty).
    emitSeqObjFnStamp(arr, setTy);

    // --- 2. #1292 / §15.4 L2170: unwind cleanup around the element evals. ---
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    std::size_t savedDepth = unwindScopeDepth_;
    {
        auto* savedInsert = builder_.GetInsertBlock();
        llvm::BasicBlock* enclosing = unwindBB();
        auto* cleanup =
            llvm::BasicBlock::Create(llvm_, "slit.elem.cleanup", currentFn_);
        builder_.SetInsertPoint(cleanup);
        auto* freeFn = runtime_.declare("bz_array_free",
            llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()});
        builder_.CreateCall(freeFn, {arr, elementDisposerArg(elemRef, owning)});
        builder_.CreateBr(enclosing);
        builder_.SetInsertPoint(savedInsert);
        unwindTarget_ = cleanup;
        unwindScopeDepth_ = disposeStack_.size();
    }

    // --- 3. Insert each element in textual order (§4.10 dedup). ------------
    for (const auto& elemPtr : cl->elements) {
        if (!elemPtr) continue;
        // fix #10589 (§15.4 / §5.1, v0.361): at the TARGET element type — a
        // RE-PARSED imported element carries no semantic type, so
        // `lowerExpr` would truncate it before the §5.1 conversion saw it.
        llvm::Value* ev = lowerCollectionElementAtTargetType(*elemPtr, elemRef);
        if (!ev) {
            // #1386: ICE — lowerExpr returned null for a Set/OwningSet literal
            // element; the expression kind is not yet handled.
            ctx_.diagnostics().report(
                Severity::Error, elemPtr->span.begin,
                "internal: lowerExpr returned null for Set/OwningSet "
                "literal element — #1386");
            continue;
        }
        // fix #9277 (§3.6 clause (c) / §8.4 / stdlib §4.10, v0.359): the
        // element is a CLASS / INTERFACE one here (the literal materializer
        // is reached only for that shape), so the equality dispatch keeps the
        // class reading (`elemIsClass` true) and the slot takes no +1 (a
        // class slot is a borrow whose ownership transfers on insert).
        if (!emitArrayBackedSetInsert(arr, ev, elemRef, dupDisposer, esz,
                                       /*elemIsClass=*/true,
                                       /*appendRetain=*/nullptr)) {
            // emitRemoveElementEquality could not build the comparison — the
            // same internal-failure path the .Add handler propagates.
            ctx_.diagnostics().report(
                Severity::Error, elemPtr->span.begin,
                "internal: could not build element equality for a "
                "Set/OwningSet literal element — #1070");
            break;
        }
        // #9543 lane C (§28.9, v0.361): a fresh producer's reference becomes
        // the stamped `Set<Object>` slot's.
        emitSeqObjFnStoreHandoff(arr, followManaged(ManagedValue{}, ev), setTy, elemPtr.get());
    }
    unwindTarget_ = savedUnwind;
    unwindScopeDepth_ = savedDepth;
    return arr;
}


// #559 / stdlib §4.10: materialize a Set<T>/OwningSet<T> sequence literal
// `[e1, e2, …]` into a freshly-allocated Set<T>.
//
// Strategy: reuse EXACTLY the same allocation and per-element insertion codegen
// as the working `new Set<T>()` + `.Add(e)` paths (lowerNew + the Set branch
// of tryLowerCollectionInstanceCall) so the resulting object is bit-for-bit
// identical to one built with explicit Add calls.
//
//   1. Allocate via bz_dict_alloc_generic (same as lowerNew Set<T> branch) —
//      parameterised by key byte-size + hash/eq trampolines for T.
//   2. For each element in textual order: lower the sub-expression, spill it to
//      a stack slot, and call bz_dict_set_gen with sentinel value 1 — mirroring
//      the Set.Add branch of tryLowerCollectionInstanceCall.  Duplicate keys are
//      silently collapsed (the dict stores the first occurrence; a subsequent
//      bz_dict_set_gen on an equal key is a no-op), giving the dedup semantics
//      §4.10 / stdlib §4.10 requires.
//
// #429 / §28.9 ownership: for Set<string>, each element is co-owned (retained
// at insert); a +1 producer is transferred, a borrow/literal is retained —
// exactly as Set.Add handles it in tryLowerCollectionInstanceCall.
//
// Returns a `ptr` to the bz_dict_t (hash-backed element) or to the bz_array_t
// (class/interface element — the #1070 array-backed branch below).  Returns
// null when `setTy` is not a Set/OwningSet TypeRef with a recognised element
// type (caller then falls through to the inline-array path, which is incorrect
// for Sets — but the lowerLocalDecl guard already prevents reaching this
// function for non-Set targets, so null here means "unrecognized element",
// which is a sema error).
llvm::Value* Emitter::materializeHeapSetLiteral(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* setTy) {
            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!cl || cl->isDict || !setTy) return nullptr;
    noteFnAtObjectLiteral(*cl, setTy);   // #5978: see `fnAtObject_`
    // Require a known element type; genericBackingType returns non-null for every
    // element type the generic-dict runtime supports (all primitives, enums,
    // records, strings — §4.10 / isSet=true path).
    uint64_t ksz = 0;
    const sema::TypeRef* elemTy =
        genericBackingType(setTy, 0, /*isSet=*/true, &ksz);
    // fix #1070 / #1069 / stdlib §4.10 / §15.4: a CLASS-or-interface element has
    // NO generic-dict backing (genericBackingType declines every class), so
    // `new Set<C>()` / `new OwningSet<C>()` allocate a bz_array_t and `.Add`
    // dedup-appends into it (#837). Note `OwningSet<T>` REQUIRES `where T: class`
    // (stdlib §4.10), so this is the only backing a valid OwningSet ever has.
    // The literal form used to return null here, and the caller's #559
    // "materialization failed; safe no-op" guard then silently skipped the whole
    // declaration — the local's slot was never created, so `Count` read 0,
    // `Contains` was false and `for`-in failed to lower at all ("not yet
    // implemented: codegen for this for statement"), with no diagnostic.
    if (!elemTy) return materializeArrayBackedSetLiteral(cl, setTy);

    // --- 1. Allocate the backing hash table (same call as lowerNew Set<T>). ---
    llvm::Function* hashT = buildValueHashTrampoline(elemTy);
    llvm::Function* eqT   = buildValueEqTrampoline(elemTy);
    auto* allocFn = runtime_.declare("bz_dict_alloc_generic", ptrTy(),
                                     {i64(), ptrTy(), ptrTy()});
    llvm::Value* tbl = builder_.CreateCall(
        allocFn, {builder_.getInt64((int64_t)ksz), hashT, eqT}, "slit.tbl");
    // fix #8533 (§28.5 / §28.11, v0.357): the erased-disposal record.
    stampErasedDisposalRecord(tbl, setTy, /*onlyIfUnset=*/false);

    // Sentinel non-null value stored for present elements (same as Set.Add).
    llvm::Value* sentinel = builder_.CreateIntToPtr(builder_.getInt64(1), ptrTy());

    bool elemIsRecord = hashKeyRecordOfRef(elemTy) != nullptr;
    // #429 / §28.9: Set<string> co-owns a +1 per element.
    // #602 / §28.11 v0.135: derive string-element classification from
    // elementPolicyFor (RuntimeManaged + string primitive + non-owning Set).
    bool isStrSet = !elemTy->nullable &&
        elemTy->kind == sema::TypeRef::Kind::Primitive &&
        elemTy->primitive == sema::PrimitiveType::String &&
        elementPolicyFor(elemTy, /*owning=*/false).cat ==
            ElementPolicy::Category::RuntimeManaged;

    auto* setFn = runtime_.declare("bz_dict_set_gen", llvm::Type::getVoidTy(llvm_),
                                   {ptrTy(), ptrTy(), ptrTy()});

    // --- 2. Insert each element in textual order (duplicates collapsed). -----
    for (const auto& elemPtr : cl->elements) {
        if (!elemPtr) continue;
        // fix #10589 (§15.4 / §5.1, v0.361): at the TARGET element type — a
        // RE-PARSED imported element carries no semantic type, so
        // `lowerExpr` would truncate it before the §5.1 conversion saw it.
        llvm::Value* ev = lowerCollectionElementAtTargetType(*elemPtr, elemTy);
        if (!ev) {
            // #1386: ICE — lowerExpr returned null for a Set/OwningSet
            // literal element; the expression kind is not yet handled.
            ctx_.diagnostics().report(
                Severity::Error, elemPtr->span.begin,
                "internal: lowerExpr returned null for Set/OwningSet "
                "literal element — #1386");
            continue;
        }
        // fix #10535 (§5.1 / §15.4, v0.361): the element must be CONVERTED to
        // the target element type before it is stored — §5.1's implicit
        // numeric conversion, applied per element exactly as the
        // Array/Stack/Queue literal path applies it.
        //
        // Without it the element kept its SOURCE width: a `Set<long> :=
        // [1, 2]` stored the 4-byte `int` element in the 8-byte key slot the
        // §8.3 hash trampoline reads (MEASURED: an AddressSanitizer
        // stack-buffer-overflow in `bz$valkey$hash` — "READ of size 8"), and
        // a `Set<double> := [1, 2]` hashed the int BITS as a double, so the
        // element read back as 5e-324 instead of 1.
        //
        // `elemTy` is the RESOLVED element type (genericBackingType resolves
        // the type parameter of a monomorphized body, §14.1) — the SAME type
        // the hash / equality trampolines above were built from, so the
        // stored slot's width and the trampoline's read width agree.
        ev = convertToDeclaredType(ev, elemTy, elemPtr.get());
        // #429 / §28.9: retain the string element before inserting — the set
        // takes an INDEPENDENT +1.  A +1 producer is transferred (no retain);
        // a borrow / literal / identifier is retained.
        if (isStrSet && !isPlusOneStringProducer(elemPtr.get()))
            refs_->emitStringRetain(ev);
        // Spill to a stack slot and pass its byte address to the generic runtime
        // (mirrors the elemPtr lambda in the Set.Add branch of
        // tryLowerCollectionInstanceCall).
        llvm::Value* keyPtr;
        if (elemIsRecord && ev->getType()->isPointerTy()) {
            keyPtr = ev;  // record already spilled to an address
        } else {
            llvm::AllocaInst* slot = entryAlloca(ev->getType());
            builder_.CreateStore(ev, slot);
            keyPtr = slot;
        }
        builder_.CreateCall(setFn, {tbl, keyPtr, sentinel});
    }
    return tbl;
}


// #534 / stdlib §4.8: materialize a dictionary literal `["k1":v1, "k2":v2, …]`
// into a freshly-allocated Dictionary<K,V> (or OwningDictionary<K,V>).
//
// Strategy: reuse EXACTLY the same allocation and per-entry insertion codegen
// as the working `new Dictionary<K,V>()` + `.Add(k, v)` paths (lowerNew +
// tryLowerCollectionInstanceCall), so the resulting object is bit-for-bit
// identical to one built with explicit Add calls.
//
//   1. Allocate via bz_dict_alloc (string keys) or bz_dict_alloc_generic
//      (generic keys) — mirroring lowerNew's Dictionary branch.
//   2. For each (key, value) pair: lower both sub-expressions, encode the value
//      via the same inttoptr/box logic, then call bz_dict_set_str or
//      bz_dict_set_gen — mirroring the .Add(k, v) branch.
//
// Returns a `ptr` to the bz_dict_t.  Returns null when `dictTy` is not a
// recognized Dictionary/OwningDictionary TypeRef.
llvm::Value* Emitter::materializeHeapDictLiteral(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* dictTy) {
    // fix #9579 (§28.3's consume table K3.1 / §28.3.4's owned-local-read row
    // / §15.4 / §28.11, v0.360): the DICTIONARY twin of
    // `materializeHeapCollectionLiteral`'s wrapper — null the slot of every
    // element an OWNING-family literal's slot CONSUMED, once the dictionary
    // is materialized. An owning dictionary owns its VALUES, not its KEYS
    // (stdlib §4.9), so only the value positions are consumed — the
    // ownership pass records exactly those.
    llvm::Value* v = materializeHeapDictLiteralImpl(cl, dictTy);
    if (v) nullOwningLiteralConsumedSlots(cl);
    return v;
}

llvm::Value* Emitter::materializeHeapDictLiteralImpl(
        const ast::CollectionLiteralExpr* cl, const sema::TypeRef* dictTy) {
            LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!cl || !dictTy) return nullptr;
    noteFnAtObjectLiteral(*cl, dictTy);   // #5978: see `fnAtObject_`
    if (!isDictTypeName(dictTy)) return nullptr;
    // §15.4 (R39): the empty literal `[]` parses with isDict=false; with a
    // Dictionary target it still constructs an empty dictionary (the populate
    // loop below is then a no-op). A NON-empty non-dict literal is a list, not
    // a dict — reject it so a list literal never lands on a dict target.
    bool emptyLiteral = cl->keys.empty() && cl->elements.empty();
    if (!cl->isDict && !emptyLiteral) return nullptr;
    if (cl->keys.size() != cl->elements.size()) return nullptr;  // malformed AST

    // Key type analysis (mirrors lowerNew Dictionary branch and .Add branch).
    // genericBackingType returns non-null for every non-string key (int/long/
    // bool/char/enum/record/float): use the generic-key runtime.  Null → string.
    const sema::TypeRef* keyTy =
        genericBackingType(dictTy, 0, /*isSet=*/false, nullptr);
    bool keyIsRecord = keyTy && hashKeyRecordOfRef(keyTy) != nullptr;

    // Value type analysis (only valTy is needed now; encodeVal boxes all structs).
    const sema::TypeRef* valTy =
        (dictTy->genericArgs.size() > 1) ? dictTy->genericArgs[1] : nullptr;

    // fix #2682 / #602 / #429 / §15.4 / §28.9 / §28.11: a borrowing
    // Dictionary<K,string> (or SortedDictionary<K,string>) CO-OWNS a +1 per
    // stored string value — every release site says so (registerUsingDisposal's
    // dictionary branch and buildCollectionTempDisposal both install
    // stringElementReleaseThunk, and .Clear/.Remove/indexer-overwrite pass it to
    // the disposing runtime entries). The insert side took that +1 on `.Add(k,v)`
    // (LlvmBackend_Calls.cpp, `dictIsStringValue` guard) and on `d[k] := s`
    // (LlvmBackend_Assign.cpp, `isStrVal` guard) — but NOT here, so a literal-
    // built dictionary released a +1 it never took. One such dictionary survived
    // by accident (it consumed the initializing local's +1); TWO dictionaries
    // sharing one runtime-built string double-freed it (ASan SEGV in
    // bz_string_release under bz_dict_free; `free(): invalid pointer` without
    // ASan). A string LITERAL hid the defect completely: it folds to an
    // RC-sentinel on which bz_string_release is a no-op.
    //
    // The predicate is a verbatim mirror of `.Add`'s `dictIsStringValue`, so the
    // literal path and the `.Add` path now agree element-for-element:
    // OwningDictionary is excluded (its value parameter is `owned` — transfer,
    // and no release site installs the thunk for it), `string?` is excluded, and
    // a fresh +1 producer TRANSFERS rather than double-retaining
    // (isPlusOneStringProducer), exactly as the Array/Stack/Queue element arm of
    // materializeHeapCollectionLiteral and materializeHeapSetLiteral already do.
    bool dictValIsOwning =
        dictTy->astNode && dictTy->astNode->name &&
        !dictTy->astNode->name->parts.empty() &&
        common::isOwningPrefixedName(dictTy->headName());
    bool dictIsStringValue =
        !dictValIsOwning && valTy &&
        valTy->kind == sema::TypeRef::Kind::Primitive &&
        valTy->primitive == sema::PrimitiveType::String &&
        elementPolicyFor(valTy, /*owning=*/false).cat ==
            ElementPolicy::Category::RuntimeManaged;
    // #9543 lane A (§28.9 / §28.11, v0.361; stdlib §4.8): a borrowing
    // dictionary literal whose value type is a function type pairs its value
    // slot, as `Add` does.
    const bool dictFnValuePaired =
        !dictValIsOwning && isDictFnValueSlotPaired(dictTy);

    // --- 1. Allocate the backing hash table (same as lowerNew Dictionary). ---
    llvm::Value* dict = nullptr;
    if (keyTy) {
        // Generic-key table: parameterised by key byte-size + hash/eq trampolines.
        uint64_t ksz = 0;
        genericBackingType(dictTy, 0, /*isSet=*/false, &ksz);
        llvm::Function* hashT = buildValueHashTrampoline(keyTy);
        llvm::Function* eqT   = buildValueEqTrampoline(keyTy);
        // fix #3831 (§15.4, v0.294): a #3488 comment here used to retarget a
        // literal-built `SortedDictionary`'s hash/eq trampolines to its
        // `CompareTo`-identity, mirroring `lowerNew`'s allocation. But §15.4's
        // dictionary-literal form admits only `Dictionary<K, V>`/
        // `OwningDictionary<K, V>` — a closed two-name list that never
        // included `SortedDictionary<K, V>` — and sema now rejects a
        // `SortedDictionary` literal target before codegen is reached
        // (`isCollectionLiteralAdmissibleTarget` /
        // `isCollectionLiteralEmptyAdmissibleTarget`, ExprTypecheck_Calls.cpp),
        // so `dictTy->headName() == "SortedDictionary"` can no longer hold at
        // this call site; the retarget was also the path that leaked the
        // backing table (#3517 item 1). `lowerNew`'s own retarget
        // (`Emitter::storePrimaryCtorPositionalArgs` in LlvmBackend_Exprs2.cpp)
        // is untouched — `new
        // SortedDictionary<K, V>()` remains legal and unaffected.
        auto* allocFn = runtime_.declare("bz_dict_alloc_generic", ptrTy(),
                                         {i64(), ptrTy(), ptrTy()});
        dict = builder_.CreateCall(allocFn,
            {builder_.getInt64((int64_t)ksz), hashT, eqT}, "dlit.tbl");
    } else {
        // String-key fast-path table.
        auto* allocFn = runtime_.declare("bz_dict_alloc", ptrTy(), {});
        dict = builder_.CreateCall(allocFn, {}, "dlit.tbl");
    }
    if (!dict) return nullptr;
    // fix #8533 (§28.5 / §28.11, v0.357): the erased-disposal record.
    stampErasedDisposalRecord(dict, dictTy, /*onlyIfUnset=*/false);

    // --- 2. Insert each (key, value) pair (same as .Add(k, v)). -----------

    // Encode a scalar/float/ptr/record value into the void* slot the runtime
    // stores (mirrors the encodeValue lambda in tryLowerCollectionInstanceCall).
    // fix #5084 (stdlib §4.8 / §5.1 "Nullable conversions", v0.307): promote a
    // nullable-VALUE-typed entry (`v` a bare scalar or a `ptr null`) to its
    // tagged `{i8,T}` struct via the SAME shared lift
    // `lowerCollectionIndexerSet`'s `encodeValue` uses
    // (`convertToDeclaredType`, LlvmBackend_Layout.cpp) BEFORE the
    // struct-boxing decision below, so a dict LITERAL entry against a
    // `V?` value type is never boxed/stored as a raw, untagged value —
    // previously this lambda had no such promotion at all: a literal `null`
    // value passed a bare `ptr null` straight through (issue #5084 Bug A,
    // MEASURED SEGV on the first read of the stored key), and a literal
    // non-null scalar (`["k": 99]` against `Dictionary<K, long?>`) was
    // likewise stored as a raw inttoptr'd `99` rather than a boxed
    // `{i8=1,i64=99}` — MEASURED to be the actual root cause of Bug B's
    // `free(): invalid pointer` abort on a later `d["k"] := null;` overwrite
    // (the disposing setter free()s the bogus untagged `99` "box").
    auto encodeVal = [&](llvm::Value* v,
                          const ast::Expr* elemExpr) -> llvm::Value* {
        // fix #10128 (§15.4 / §5.1 / §14.1 / §3.6 rule 2, v0.361): the
        // dictionary's VALUE type inside a MONOMORPHIZED generic body is the
        // DECLARATION's placeholder (`T?`), so `isNullableValueTy(T?)` was
        // FALSE and the value was stored RAW — a bare `i32`, inttoptr'd into
        // the slot the tagged `{i8 hasValue; i32 value}` carrier occupies —
        // so the read back dereferenced that bogus pointer and SEGV'd
        // (MEASURED: `SEGV on unknown address 0x000000000009` — the value 9
        // inttoptr'd; the same shape as #10095's Array<T?> element half).
        //
        // §15.4: the value sub-expression of a `key: value` entry is "the
        // value (type `V`)", and §5.1's nullable conversion lifts `T` to
        // `T?`. At the INSTANTIATION (`T = int`) `V` IS `int?`, so the value
        // must be lifted to the carrier there; §14.1 fixes the member's
        // shape at the instantiation, not at the generic declaration.
        //
        // Resolve the placeholder through the ACTIVE binding FIRST — #568's
        // `nullableTypeParamConcrete`, which KEEPS the `?` (plain
        // `resolveTypeParamRef` drops it, and the carrier needs it). The
        // RESOLVED type is also what `nullableValueStructTy` /
        // `wrapNullableValue` must read: the placeholder names no payload
        // type of its own, so the carrier it asked for was the i32
        // placeholder struct rather than the instantiated one.
        //
        // Only the CARRIER decision reads the resolved type: `dictIsStringValue`
        // above keeps the declared placeholder, because that predicate is the
        // retain/release pairing of the string-value slot and it is decided on
        // the DECLARED V (see `dictValueTyEff`'s own note for the same
        // reason on the disposal side).
        sema::TypeRef concreteValTy;
        const sema::TypeRef* carrierValTy = valTy;
        if (valTy && valTy->nullable && !isNullableValueTy(valTy)) {
            if (nullableTypeParamConcrete(valTy, concreteValTy))
                carrierValTy = &concreteValTy;
        }
        // Converted to V (§5.1) before the boxing decision below: the
        // conversion may produce a struct (`int` → `decimal`, `T` → `T?`).
        v = convertToDeclaredType(v, carrierValTy, elemExpr);
        // fix #685: any struct-typed value (record, nullable, or primitive struct
        // e.g. decimal) must be heap-boxed — too wide for the scalar inttoptr slot.
        if (v->getType()->isStructTy()) {
            uint64_t vsz = module_->getDataLayout().getTypeAllocSize(v->getType());
            auto* mallocFn = runtime_.declare("malloc", ptrTy(), {i64()});
            llvm::Value* box =
                builder_.CreateCall(mallocFn, {builder_.getInt64((int64_t)vsz)});
            builder_.CreateStore(v, box);
            return box;
        }
        if (v->getType()->isPointerTy()) return v;
        // Scalar / float: widen to i64 then inttoptr so the value is
        // self-contained (no shared-alloca aliasing across loop iterations).
        llvm::Value* asI64 = v;
        if (v->getType()->isFloatingPointTy()) {
            if (v->getType()->isDoubleTy())
                asI64 = builder_.CreateBitCast(v, i64());
            else
                asI64 = builder_.CreateZExt(builder_.CreateBitCast(v, i32()), i64());
        } else if (!v->getType()->isIntegerTy(64)) {
            asI64 = builder_.CreateZExt(v, i64());
        }
        return builder_.CreateIntToPtr(asI64, ptrTy());
    };

    // Spill a generic key to a stack slot and return its byte pointer
    // (mirrors the genKeyPtr lambda in tryLowerCollectionInstanceCall).
    auto spillKey = [&](llvm::Value* k,
                        const ast::Expr* keyExpr = nullptr) -> llvm::Value* {
        // fix #6541 (§5.1, v0.338): same §5.1 widening materialisation as
        // genKeyPtr / elemPtr — a `[7: v]` literal over `Dictionary<long, V>`
        // is the store-side twin of the `ContainsKey(7)` lookup side.
        if (keyExpr)
            k = coerceDictKeyToKeyType(k, keyTy, keyExpr);
        if (keyIsRecord && k->getType()->isPointerTy())
            return k;  // record is already spilled to an address
        llvm::AllocaInst* slot = entryAlloca(k->getType());
        builder_.CreateStore(k, slot);
        return slot;
    };

    for (std::size_t i = 0; i < cl->keys.size(); ++i) {
        if (!cl->keys[i] || !cl->elements[i]) continue;
        // fix #10589 (§15.4 / §5.1, v0.361): the KEY and the VALUE are
        // lowered at the dictionary's TARGET slot types (§15.4: the literal's
        // target type is the context that types it). A RE-PARSED imported
        // element carries no semantic type, so `lowerExpr` would truncate it
        // to i32/double before the §5.1 conversion ever saw it
        // (`Dictionary<string, long> := ["a": 5000000000L]` read back
        // 705032704 where the same-module twin read 5000000000).
        llvm::Value* k = lowerCollectionElementAtTargetType(*cl->keys[i], keyTy);
        // #9543 step F1: the key with its cleanup's handle, read before the
        // value's lowering replaces the result register.
        const ManagedValue kMv = followManaged(ManagedValue{}, k);
        // fix #2660 / §15.4: a NESTED collection literal in dictionary VALUE
        // position — §15.4's own motivating examples, `Dictionary<string,
        // Array<int>> := ["primes": [2,3,5,7]]` and `Dictionary<string,
        // Dictionary<string,int>> := ["server": ["port": 8080]]`. `lowerExpr`
        // returns null for a CollectionLiteralExpr (it is not a general
        // expression value — it needs a target type), so the value fell
        // straight into the #1386 internal-error guard below and the whole
        // program failed to compile. Materialize the inner heap collection
        // here against the outer's VALUE type (genericArgs[1]), exactly as the
        // sequence-literal materializer already does for a nested sequence
        // element (#465, materializeHeapCollectionLiteral). The shared
        // dispatcher is used rather than a per-shape reimplementation so the
        // inner node is bit-for-bit what `new` + `.Add` (or a named local of
        // the same literal) builds: it routes a dict literal to this same
        // function recursively and every sequence form to
        // materializeHeapCollectionLiteral.
        llvm::Value* v = nullptr;
        if (auto* nestedVal = dynamic_cast<const ast::CollectionLiteralExpr*>(
                cl->elements[i].get())) {
            if (valTy) v = materializeCollectionLiteralForArg(nestedVal, valTy);
        }
        if (!v) v = lowerCollectionElementAtTargetType(*cl->elements[i], valTy);
        const ManagedValue vMv = followManaged(ManagedValue{}, v);
        if (!k || !v) {
            // #1386: ICE — lowerExpr returned null for a dict literal key or
            // value; the expression kind is not yet handled by codegen.
            ctx_.diagnostics().report(
                Severity::Error,
                (!k && cl->keys[i]) ? cl->keys[i]->span.begin
                                    : cl->elements[i]->span.begin,
                "internal: lowerExpr returned null for dictionary literal "
                "key or value — #1386");
            continue;
        }
        // fix #2682: take the dictionary's +1 BEFORE encoding (v is still the raw
        // bz_string*; encodeVal returns a pointer value unchanged). Mirrors the
        // retain-before-encode ordering of the `.Add(k,v)` lowering.
        if (dictIsStringValue && !isPlusOneStringProducer(cl->elements[i].get()))
            refs_->emitStringRetain(v);
        // #9543 lane A: each value takes a reference of the slot's own.
        if (dictFnValuePaired) emitDictFnValueTake(managedAs(vMv, v), cl->elements[i].get());
        llvm::Value* vPtr = encodeVal(v, cl->elements[i].get());
        if (keyTy) {
            auto* fn = runtime_.declare("bz_dict_set_gen", llvm::Type::getVoidTy(llvm_),
                                        {ptrTy(), ptrTy(), ptrTy()});
            builder_.CreateCall(fn, {dict, spillKey(k, cl->keys[i].get()), vPtr});
        } else {
            // String key: extract data/len from the bz_string struct.
            // fix #6540 (§8.4 / §3.6, v0.338): a `[key: value]` literal over
            // `Dictionary<string?, V>` admits a `null` key, so this encoder
            // takes the same absent-key substitution as every named member.
            llvm::Value* kk = dictStringKeyOperand(k);
            llvm::Value* kd = loadStringData(kk);
            llvm::Value* kl = loadStringLen(kk);
            llvm::Value* kw = loadStringWidth(kk);   // fix #4499 (§4.6/§8.3)
            auto* fn = runtime_.declare("bz_dict_set_str", llvm::Type::getVoidTy(llvm_),
                                        {ptrTy(), ptrTy(), i64(), i8(), ptrTy()});
            builder_.CreateCall(fn, {dict, kd, kl, kw, vPtr});
            // fix #3703 / §28.9: same escaping-value story as .Add(k,v) and
            // the indexer-set — bz_dict_set_str copies kd/kl's BYTES
            // (strndup), never retaining `k` (the bz_string*) itself. A
            // dict-literal key like `[$"k{i}": v]` that is a fresh +1
            // producer is never referenced again, so release it here, right
            // after the sole use of its buffer.
            if (isPlusOneStringProducer(cl->keys[i].get()))
                refs_->emitStringRelease(k);
        }
        // #9543 lane C (§28.9 / §8.1, v0.361): an `Object` value / key
        // column of the (stamped) table.
        emitDictObjFnStoreHandoff(dict, managedAs(vMv, v), dictTy, cl->elements[i].get(),
                                  false);
        if (keyTy)
            emitDictObjFnStoreHandoff(dict, managedAs(kMv, k), dictTy, cl->keys[i].get(), true);
    }
    return dict;
}


// per §4.6/§4.7: recover a local's LinkedList<T>/OwningLinkedList<T> TypeRef.
const sema::TypeRef* Emitter::linkedListTypeOfLocal(const ast::LocalDecl* ld) {
    if (ld->type) {
        if (auto* rt = ctx_.resolvedType(*ld->type))
            if (isLinkedListTypeName(rt)) return rt;
    }
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
        if (ne->type) {
            if (auto* rt = ctx_.resolvedType(*ne->type))
                if (isLinkedListTypeName(rt)) return rt;
        }
    }
    if (ld->initializer) {
        if (auto* rt = ctx_.exprType(*ld->initializer))
            if (isLinkedListTypeName(rt)) return rt;
    }
    return nullptr;
}


const sema::TypeRef* Emitter::dictTypeOfLocal(const ast::LocalDecl* ld) {
    // #394: recover a local's resolved Dictionary/OwningDictionary TypeRef (with
    // generic args). Mirrors collectionTypeOfLocal but recognizes the dict
    // family (which isCollectionTypeName deliberately excludes — dicts are
    // hash-backed and freed via bz_dict_free, not bz_array_free).
    if (ld->type) {
        if (auto* rt = ctx_.resolvedType(*ld->type))
            if (isDictTypeName(rt)) return rt;
    }
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
        if (ne->type) {
            if (auto* rt = ctx_.resolvedType(*ne->type))
                if (isDictTypeName(rt)) return rt;
        }
    }
    if (ld->initializer) {
        if (auto* rt = ctx_.exprType(*ld->initializer))
            if (isDictTypeName(rt)) return rt;
    }
    return nullptr;
}


// stdlib §6.7 / §30.5: true when `rt` is the BUILT-IN Task / Task<T> or
// OwningTask<T> — a builtin runtime-managed async task type with no user
// TypeDecl. Freed via bz_task_free.
//
// fix #11467 (§2.3 / §2.7 rule 2 / §30.3, v0.377): the ONE predicate, shared
// with sema (`sema::builtinTaskFamilyHeadName`, src/sema/BuiltinTaskFamily.hpp)
// — the two sides must agree, because one ADMITS a program and the other
// LOWERS it. §2.3's Task-family row is Shadowable=Yes, so a USER class named
// `Task` is an ordinary type: the previous read ("the declaration has no
// user `decl`") also held for an IMPORTED user class (ModuleLoader never
// assigns `Symbol::decl` across the boundary, #3141), so `L.Task<T>` was
// taken for the runtime task — the `Result` read blocked forever and the
// scope-end disposal freed a user class instance as a task frame.
bool Emitter::isTaskTypeName(const sema::TypeRef* rt) {
    return !sema::builtinTaskFamilyHeadName(rt).empty();
}

// stdlib §6.7 / §30.5: recover the Task/Task<T>/OwningTask<T> TypeRef for a
// local's initializer or declared type. Prefers the inferred expression type
// (which is set for static calls like `Task.FromResult(42)`, `Task.Delay(10)`)
// over the declared type (rarely annotated explicitly for task locals). Returns
// null if the local does not hold a task.
const sema::TypeRef* Emitter::taskTypeOfLocal(const ast::LocalDecl* ld) {
    // Prefer the inferred expression type from the initializer — Task.FromResult,
    // Task.Delay, Task.WhenAll, Task.WhenAny, and async-method calls all set
    // the type on the initializer expression.
    if (ld->initializer) {
        if (auto* rt = ctx_.exprType(*ld->initializer))
            if (isTaskTypeName(rt)) return rt;
    }
    // Fall back to the declared type annotation.
    if (ld->type) {
        if (auto* rt = ctx_.resolvedType(*ld->type))
            if (isTaskTypeName(rt)) return rt;
    }
    return nullptr;
}

// fix #3125 (§29.8 / §30.1 / §30.5, v0.254): the PARAMETER shape-accessor of
// the task-type family. See the declaration comment in LlvmBackend_impl.hpp for
// why this asks `isTaskTypeName` rather than re-deriving the classification:
// the guard it feeds (emitOwnedParamCaptureDispose) must not be able to drift
// from `unwindOwnedLocalClass`'s "Task / Task<T> — disposed via bz_task_free,
// not class vtable dispatch" exclusion above, and asking one function is the
// only way to make that structural. `paramTypeOf` is the established resolution
// order for a ParameterSymbol's declared type (prefer resolvedDeclType, else
// resolve declType) — the same one the closure-capture release loop uses.
const sema::TypeRef* Emitter::taskFamilyTypeFromParam(sema::Symbol* p) {
    const sema::TypeRef* pt = paramTypeOf(p);
    return isTaskTypeName(pt) ? pt : nullptr;
}

// §30.15 (v0.179, #1524): recognise `ld`'s initializer as a no-arg `Receive()`
// call on a `Channel<T>` receiver — the exact same syntactic shape
// tryLowerChannelAndDomainCall matches when lowering the call
// (LlvmBackend_Calls3.cpp: `mname == "Receive" && call.args.empty()` on a
// receiver whose builtinTypeName is "Channel"). Re-checked here (rather than
// threaded through as codegen state) because disposal registration runs in a
// separate pass over the LocalDecl, with only the AST/type info available.
bool Emitter::isChannelReceiveInitializer(const ast::LocalDecl* ld) {
    if (!ld->initializer) return false;
    auto* call = dynamic_cast<const ast::CallExpr*>(ld->initializer.get());
    if (!call || !call->callee || !call->args.empty()) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || !ma->target || ma->member != "Receive") return false;
    auto* recvTy = ctx_.exprType(*ma->target);
    return recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
           builtinTypeName(recvTy) == "Channel";
}

// §28.3 v0.190 SB-01 (#1786 / #1870): a task-typed local that merely BORROWS
// the frame — its initializer is a bare-identifier ALIAS of another task
// binding (`var t2 := t;`), or a READ of task-typed STORAGE: a field/property
// access (`obj.taskField`, incl. the null-conditional `obj?.taskField`) or an
// indexer read (`arr[i]`) — does NOT own the task frame. Under "calls mint,
// storage lends" the OWNER is the mint CALL that produced the frame; it
// disposes it exactly once. Registering a scope-end `d.task` for such a borrow
// too would delete the SAME `bz_task_t*` a second time — a double-free / UAF
// that corrupts async continuation state (symptom: a hang; ASan traps no report
// before it). Mirrors producerState (src/ownership/Ownership.cpp): only a
// CallExpr on the task-family-mint path returns Owned — a MemberAccessExpr /
// NullCondMemberExpr / IndexExpr / IdentifierExpr never reaches that block and
// stays Borrowed ("storage lends"). Recognised syntactically here (this pass
// walks the LocalDecl with only AST/type info), the same way
// isChannelReceiveInitializer above matches its shape. // per §28.3 v0.190
// SB-01 (storage lends)
bool Emitter::taskLocalInitializerIsBorrowSource(const ast::LocalDecl* ld) {
    const ast::Expr* init = ld->initializer.get();
    if (!init) return false;
    // fix #7808 (§17.8, §28.3, v0.357): peel the null-forgiving `!` before the
    // shape test. §17.8: "The null-forgiving operator preserves ownership ...
    // if `x` is borrowed, `x!` is borrowed with the same source." So
    // `var t := h.F!;` over an `owned F: Task?` field is the same storage-read
    // borrow as `var t := h.F;`. Without the peel the PostfixBangExpr looked
    // like a mint, a second `d.task` was registered for the field's frame, and
    // the local's scope end and the holder's owned-field disposal both
    // disposed one bz_task_t* (MEASURED: hang after the first iteration). A
    // mint under `!` (`Producer()!`) still peels to a CallExpr and stays a
    // mint. // per §17.8, §28.3
    while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(init)) {
        if (!pb->operand) break;
        init = pb->operand.get();
    }
    return dynamic_cast<const ast::IdentifierExpr*>(init) != nullptr ||
           dynamic_cast<const ast::MemberAccessExpr*>(init) != nullptr ||
           dynamic_cast<const ast::NullCondMemberExpr*>(init) != nullptr ||
           dynamic_cast<const ast::IndexExpr*>(init) != nullptr;
}


// fix #3096 follow-up (§28.3 v0.190 SB-01 "calls mint, storage lends" + §28.10
// borrow pins, v0.252): THE owns-the-frame predicate for a task-typed local —
// "does this body hold the disposal obligation for this `bz_task_t*`?".
//
// It exists because that question had two answers written in two places, and
// they had already drifted. The `d.task` scope-end disposal is registered by
// two sites — registerUsingDisposal's task arm (a `using var`) and lowerStmt's
// LocalDecl arm (a plain `var`) — and each carried its own spelling of the
// test: the plain-`var` site the SB-01 pair below, the `using var` site an
// early `if (ld->usingVarSourceIsBorrow) return;` at the top of
// registerUsingDisposal. #3096 then added a THIRD reader
// (chainedReturnOwnedTaskSource, which moves that obligation into the outer
// task's chained slot) and matched only the first spelling, so a §28.10 BORROW
// PIN — `using var t2 := task;`, or a task-typed field read — looked owned to
// it while registering no disposal at all: the chain handed the outer task's
// teardown a frame the body never owned, a double free of the `bz_task_t*` plus
// a second cascade through the #1503 result disposer (measured: a
// heap-use-after-free on the local-alias spelling, a hang on the field-read
// one).
//
// Every one of those three sites now asks THIS function, so "the disposal moved
// and the disposal registered are selected by one expression" is structural
// rather than a claim about two expressions that happen to agree.
//
// The two arms mirror the ownership pass's own localIsOwnedObligation
// (Ownership_Checks.cpp): a `using var` owns iff its source is not a borrow
// pin (#1285); a plain `var` owns iff its initializer MINTS the frame rather
// than reading it out of storage (SB-01, plus the ownership pass's recorded
// verdict for the two exotic call shapes producerState classifies Borrowed).
// // per §28.3 v0.190 SB-01, §28.10, §30.5
bool Emitter::taskLocalOwnsFrame(const ast::LocalDecl* ld) {
    if (!ld || !taskTypeOfLocal(ld)) return false;
    // fix #7387 / §28.10 (v0.345): the same borrow authority the disposal
    // registration reads. A `using var` whose right-hand side is a PLAIN
    // PARAMETER is a §28.10 borrow-pin — the caller keeps the frame's
    // obligation — so this local owns no frame, exactly as the ownership
    // pass's own pin says for every other borrow shape.
    if (ld->isUsing)
        return !ld->usingVarSourceIsBorrow &&
               !usingVarRhsIsPlainParameterBorrow(ld) &&
               // fix #6194 / §30.11 (v0.345): a `using var` over a stored-task
               // source's `Task` property is a borrow of the SOURCE's storage
               // — the source owns the task and disposes it exactly once, at
               // its own disposal — so this local owns no frame either. The
               // same authority the disposal registration reads.
               !usingVarRhsIsStoredTaskPropertyBorrow(ld);
    return !taskLocalInitializerIsBorrowSource(ld) && !ld->initializerCallIsBorrow;
}


// fix #7387 / §28.10 (v0.345): is this `using var` binding's RIGHT-HAND SIDE
// an unmarked read of a PLAIN (non-`owned`) PARAMETER?
//
// §28.10, "`using var` initialized from a borrow" (v0.345): "When the
// right-hand side of a `using var` declaration is a borrow rather than an
// owned value (... an unmarked read of a **borrow-state** named binding (a
// plain parameter, a borrowing alias or loop variable, a captured owned
// binding inside a closure) ...), the `using var` does **not** assume a
// disposal obligation (derives: K2 — no obligation can be assumed from a
// borrow): at scope end, no `Dispose()` is called, because the value is not
// owned by this scope."
//
// §28.3's K1 makes this an OWNERSHIP CLASSIFICATION question, and the
// classification of a PARAMETER is decided by its modifier: a plain parameter
// is a BORROW of the caller's value (§28.3: "a parameter is a borrow of the
// caller's value"), an `owned` parameter is an OWNED TRANSFER, and an `out
// owned` parameter is an owned recipient. So only the plain parameter is a
// borrow, and the CALLER keeps the disposal obligation.
//
// The OWNERSHIP PASS's `usingVarSourceIsBorrow` flag does not cover this
// shape (its bare-identifier arm recognizes a tracked local and an `owned`
// parameter — #3253 — but not a plain parameter), so the answer is computed
// here, in the codegen, from the SAME facts the flag is computed from. This
// is the ONE authority for the question, so the disposal registration
// (`registerUsingDisposal`) and this predicate cannot disagree — the
// #3419 "duplicated classification predicates" shape.
//
// NOT IN SCOPE HERE (each has its own authority, and each is left exactly as
// it was):
//   * an `owned` parameter — the ownership pass's own #3253 pin covers it;
//   * a tracked local — the ownership pass's #1285/#2071 pin covers it;
//   * a `ref` parameter — `ref` is not an ownership transfer either, so it is
//     a borrow; the modifier test below declines only `owned` / `out owned`,
//     so a `ref` parameter IS reported as a borrow here;
//   * a field read, an indexer access, a borrow-returning call — the
//     ownership pass's positive recognition (#2128/#2137) covers them.
bool Emitter::usingVarRhsIsPlainParameterBorrow(const ast::LocalDecl* ld) const {
    if (!ld || !ld->initializer) return false;
    // Only the BARE-IDENTIFIER spelling is a borrow of a named binding. A
    // member access, an indexer, a call and the rest are the ownership pass's
    // shapes, and the plain-`var` twin of each is handled there.
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get());
    if (!id) return false;
    if (id->name == "this" || id->name == "base") return false;
    auto* ps = dynamic_cast<sema::ParameterSymbol*>(ctx_.exprSymbol(*id));
    if (!ps) return false;
    // §22.3 / §28.3: `owned` is an OWNED TRANSFER and `out owned` is an owned
    // recipient; both are OWNED, not BORROWED. Everything else — a plain
    // parameter, a `ref` parameter — is a borrow of the caller's value.
    return ps->modifier != "owned" && ps->modifier != "out owned";
}


// fix #6194 / §30.11 / §28.10 (v0.345): is this `using var` binding's
// RIGHT-HAND SIDE a read of a STORED-TASK SOURCE's `Task` property?
//
// §30.11 (v0.345), "Task-object ownership", verbatim: "The **source owns the
// task object** its `Task` property exposes. A read of the property is a
// **borrow** of the task, sourced at the source object's location — the same
// receiver-sourced notion as an owned-field read (§28.6) — and is admitted
// wherever §30.5 admits a task borrow with that source: for the canonical
// `using var tcs` shape, the borrow is bounded by `tcs`'s scope, so
// `return await tcs.Task;` inside the scope (every example below) is
// well-formed ... **there is no first-read ownership transfer.**" And:
// "For either kind, a **never-awaited** task is disposed exactly once, by the
// source at source disposal."
//
// So the read is a BORROW of the source's storage, and §28.10's "`using var`
// initialized from a borrow" makes the binding a BORROW-PIN: "the `using var`
// does **not** assume a disposal obligation (derives: K2 — no obligation can
// be assumed from a borrow): at scope end, no `Dispose()` is called, because
// the value is not owned by this scope." The SOURCE keeps the obligation and
// disposes the task exactly once, at its own disposal.
//
// The OWNERSHIP PASS's `usingVarSourceIsBorrow` flag does not cover this
// shape: it positively recognizes a field read, an indexer access, a
// borrow-returning call and the bare-id shapes — "Builtin/interface-
// dispatched property reads and calls (no resolved body) remain adopting" —
// and the `Task` property of a `TaskCompletionSource` /
// `OwningTaskCompletionSource` is a builtin property read. So the answer is
// computed here, in the codegen, from the SAME facts the disposal
// registration reads. This is the ONE authority for the question, so the
// disposal registration (`registerUsingDisposal`) and `taskLocalOwnsFrame`
// cannot disagree.
//
// NOT IN SCOPE HERE: an ordinary class's own `Task`-named property. The
// receiver's type is the discriminator — §30.11's rule is about the STORED
// TASK of a stored-task SOURCE, and a user class's `Task` property is a
// borrow of that class's own storage by §28.6's ordinary receiver-sourced
// accessor rule, which this predicate deliberately does not re-decide.
bool Emitter::usingVarRhsIsStoredTaskPropertyBorrow(
    const ast::LocalDecl* ld) const {
    if (!ld || !ld->initializer) return false;
    // fix #7423 (§7.5 / §30.11 / §28.10, v0.357): the `?.` SPELLING of the
    // same read. `tcs?.Task` is a NullCondMemberExpr, not a MemberAccessExpr,
    // so the plain spelling's test below never matched it and the `using var`
    // over it was NOT recognised as the §28.10 borrow-pin — it registered a
    // scope-end `d.task` disposal for a task the SOURCE owns, which is the
    // double-free #6194 measured (a use-after-free on the source's own
    // release of the SAME inner task).
    //
    // §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
    // access" — the access IS the property read, so §30.11's rule applies to
    // it unchanged: "The **source owns the task object** its `Task` property
    // exposes. A read of the property is a **borrow** of the task ... there is
    // no first-read ownership transfer." §28.10: over a borrow "the `using
    // var` does **not** assume a disposal obligation ... at scope end, no
    // `Dispose()` is called, because the value is not owned by this scope."
    const ast::Expr* init = ld->initializer.get();
    const ast::Expr* maTarget = nullptr;
    std::string_view maMember;
    if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(init)) {
        maTarget = m->target.get();
        maMember = m->member;
    } else if (auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(init)) {
        maTarget = m->target.get();
        maMember = m->member;
    }
    if (!maTarget || maMember != "Task") return false;
    // The receiver's type is the discriminator: the stored-task sources and
    // nothing else. `builtinTypeName` is the same authority the TCS call
    // lowering (`tryLowerTcsCall`) and the TCS scope-end release
    // (`emitTcsRelease`) read, so the three cannot disagree about what a
    // TaskCompletionSource is.
    std::string_view rcn = builtinTypeName(ctx_.exprType(*maTarget));
    return rcn == "TaskCompletionSource" || rcn == "OwningTaskCompletionSource";
}


const sema::TypeSymbol* Emitter::classOfLocal(const ast::LocalDecl* ld) {
    // A null-initialized local without an annotation: `var b := default(R?);` (§36.4).
    const sema::TypeRef* const ofNull = !ld->type && ld->becomesOwnedViaReassign
                                            ? ctx_.exprType(*ld->initializer)
                                            : nullptr;
    if (ofNull && ofNull->kind == sema::TypeRef::Kind::Named) return ofNull->declaration;
    if (ld->type) {
        if (auto* rt = ctx_.resolvedType(*ld->type)) {
            if (rt->kind == sema::TypeRef::Kind::Named) return rt->declaration;
        }
    }
    if (auto* ne =
            dynamic_cast<const ast::NewExpr*>(ld->initializer.get())) {
        if (ne->type) {
            if (auto* rt = ctx_.resolvedType(*ne->type)) {
                if (rt->kind == sema::TypeRef::Kind::Named) {
                    // Concrete class: return its declaration directly.
                    if (rt->declaration) return rt->declaration;
                    // §28.3 / §14.2: `new T()` where T is a generic type
                    // parameter — declaration is null. Resolve T through the
                    // active instantiation's subst_.semaTypes() to the
                    // concrete class so that registerUsingDisposal can push a
                    // disposal entry. Without this the using-var local is never
                    // disposed (destructor never runs, block leaks). This
                    // mirrors how ownedTypeParamConcreteType resolves type-param
                    // fields for per-instantiation specialized disposers.
                    if (!subst_.semaTypes().empty() && rt->astNode &&
                        rt->astNode->name &&
                        rt->astNode->name->parts.size() == 1) {
                        auto it = substSemaFind(rt);
                        if (it != subst_.semaTypes().end() && it->second &&
                            it->second->kind == sema::TypeRef::Kind::Named)
                            return it->second->declaration;
                    }
                }
            }
        }
    }
    // (Before v0.188 this function also looked through a WithExpr initializer
    // — `using var h := new C() with f := v end` — to find the class for
    // registerUsingDisposal, #747 R43. That was the CLASS object-initializer
    // reading of `with` (former §22.11), which proposal 0037 retired: a
    // class-typed `with` source is now a compile error (§9.5), so a `using`
    // initializer of that shape can no longer reach codegen. Retired with it
    // — #1735.)
    // #639 / §28.11: `using var u := item` where `item` is a drain-loop
    // variable of user class type (an IdentifierExpr with no explicit
    // type annotation). The ownership checker confirms the transfer; here
    // we just need to recover the concrete class from the identifier's
    // sema-resolved exprType so that registerUsingDisposal can push a
    // static disposal entry (destructor runs at scope end).
    if (!ld->type &&
        dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get())) {
        // §28.10 (#1274): a `using var` initialized from a bare identifier that
        // resolves to a BORROW — a non-`owned` parameter — does NOT assume a
        // disposal obligation: the value is owned elsewhere (the caller), which
        // disposes it. Returning the class here would register a SECOND disposal
        // at this scope's end → a double-free (the borrowed object is freed here
        // and again by its real owner). Only an OWNED source transfers ownership
        // to the using var (an `owned`/`out owned` parameter — kept below — a
        // drain-loop element or a moved owned local, which are LocalSymbols and
        // unaffected by this parameter check). The canonical borrow forms
        // (`using var c := obj.f`, `:= methodReturningBorrow()`) are
        // MemberAccess/Call exprs, not bare identifiers, and already return null.
        if (auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                ctx_.exprSymbol(*ld->initializer))) {
            if (ps->modifier != "owned" && ps->modifier != "out owned")
                return nullptr;
        }
        // §28.10 (#1285): the borrow-LOCAL sibling of the parameter check above.
        // A `using var c := b` where `b` is a local that aliases a borrow holds
        // no ownership obligation — the ownership pass flags it; skip disposal
        // so the borrowed value is not freed here and again by its real owner.
        if (ld->usingVarSourceIsBorrow)
            return nullptr;
        if (auto* rt = ctx_.exprType(*ld->initializer)) {
            if (rt->kind == sema::TypeRef::Kind::Named && rt->declaration)
                return rt->declaration;
            // #991 / §28.5 / §14.2: `using var x := item` where `item` is an
            // `owned T` PARAMETER (or local) whose type is a generic type
            // PARAMETER — `rt->declaration` is null (T is not a real user
            // type) and the name is single-part.  The non-generic equivalent
            // (`item: Cell`) resolves to a concrete declaration above and is
            // disposed; the generic case fell through every disposal-
            // registration path and leaked (x never disposed, the #572 fix
            // only covered the `move item` initializer).  A generic method /
            // class body is lowered per-instantiation, so the active
            // substitution resolves T to its concrete class — register a
            // static disposal on that class.  Ownership transferred from the
            // source to x (the UnwindIneligibleWalker marks the consumed
            // source ineligible for its own unwind disposal), so disposing x
            // alone discharges the value exactly once (no double-free).
            if (rt->kind == sema::TypeRef::Kind::Named &&
                rt->declaration == nullptr) {
                const sema::TypeRef* concr = resolveTypeParamRef(rt);
                if (concr && concr != rt &&
                    concr->kind == sema::TypeRef::Kind::Named &&
                    concr->declaration &&
                    concr->declaration->kind == ast::TypeDeclKind::Class)
                    return concr->declaration;
            }
        }
    }
    return nullptr;
}

void Emitter::recordDeclScopeDepth(const void* declNode) {
    declScopeDepth_[declNode]   = disposeStack_.size();
    declScopeDepthFn_[declNode] = currentFn_;
}

// fix #4526 (§27.5 / §28.3 / §28.9, v0.306): the ONE sanctioned way to
// turn a recorded declaration depth into a `disposeStack_` INDEX. #4523
// proved the hazard is reachable rather than theoretical and closed the
// single site it was filed for with an inline conjunct; two siblings
// still indexed by a bare depth. Making the check and the index ONE
// operation is what stops the next site from forgetting it — the index is
// simply not obtainable without the proof.
//
// Returns false, leaving `idxOut` untouched, when no depth was recorded,
// when it was recorded while lowering a DIFFERENT body, or when it is out
// of range for the stack being held right now. Every caller's false
// branch must be the conservative one (register nothing), which costs a
// bounded leak; the alternative reading is a use-after-free.
//
// NOT for depth COMPARISONS. #969's `declaredShallower` test — "does this
// capture's local live in an ENCLOSING scope?" — only compares two
// depths, which `declScopeDepthFn_`'s declaration in the header documents
// as safe as it stands; routing it through here would change its meaning rather
// than tighten it.
bool Emitter::declScopeDisposeIndex(const void* declNode,
                                    std::size_t& idxOut) const {
    auto fnIt = declScopeDepthFn_.find(declNode);
    if (fnIt == declScopeDepthFn_.end() || fnIt->second != currentFn_)
        return false;
    auto it = declScopeDepth_.find(declNode);
    if (it == declScopeDepth_.end()) return false;
    if (it->second < 1 || it->second > disposeStack_.size()) return false;
    idxOut = it->second - 1;
    return true;
}

bool Emitter::declScopeDepthFromOtherFn(const void* declNode) const {
    auto fnIt = declScopeDepthFn_.find(declNode);
    return fnIt != declScopeDepthFn_.end() && fnIt->second != currentFn_;
}

// Create an alloca in the function's entry block (the conventional
// home for locals, so they dominate all uses once control flow lands).
//
// fix #3095 / §4.7 / #1619: the void→placeholder substitution is made HERE,
// structurally, and not only at the two positions known to need it. LLVM
// `void` has no size or alignment, so `CreateAlloca(void)` reaches a
// `DataLayout` `llvm_unreachable` that this libLLVM build compiles to a
// HARDWARE TRAP — `bezelc` dies with SIGILL and no diagnostic, the single
// worst failure mode available. #1619 already made this substitution in
// `lowerLocalDecl`; `bindParameters` had no such guard, so a `()` (or, then,
// `()?`) PARAMETER trapped — a defect that was invisible until someone wrote
// the program, because the guard was a per-site convention rather than a
// property of the operation.
//
// The substitution is only ever CORRECT because `lowerTypeRef` produces
// `void` for exactly one thing — the unit type (its `Kind::Unit` arm; every
// other arm returns a sized type) — and a type with exactly one value
// carries no information, so one inert byte is a faithful slot (§4.7).
// Callers that must also make the caller/callee SIGNATURE agree still use
// `lowerParamType`; this is the backstop that keeps a missed one from being
// a trap.
llvm::AllocaInst* Emitter::entryAlloca(llvm::Type* ty) {
    llvm::BasicBlock& entry = currentFn_->getEntryBlock();
    llvm::IRBuilder<> tmp(&entry, entry.begin());
    ty = unitStorageTy(ty);  // fix #3527: one spelling, asked not re-derived
    return tmp.CreateAlloca(ty);
}

// fix #9009 (§28.3.11, v0.359): ZERO-INITIALISE an EXISTING entry-block
// alloca, IN the entry block, so the zeroing dominates every path —
// including a path that never reached the slot's own store (a sibling
// branch of an `if`, a short-circuited `and`/`or` operand, an unwind out
// of an operand evaluated before the store).
//
// This is #2733's discipline (`allocCleanupSlot`'s commentary: "a slot
// whose disposal is registered on disposeStack_ must be null on such a
// path or the pass frees an undef pointer"), for a slot that holds a
// VALUE (a choice struct) rather than a pointer. The zeroed value is the
// moved-from encoding #4566 uses (tag 0, null payload pointers), which
// every downstream walk skips (the active-case disposal null-guards each
// payload pointer).
//
// The zero store is placed immediately AFTER the alloca (`entryAlloca`
// puts it at the top of the entry block), so it dominates every use of
// the slot: the entry block dominates the whole function.
void Emitter::zeroInitEntrySlot(llvm::AllocaInst* slot) {
    if (!slot) return;
    llvm::BasicBlock* entry = &currentFn_->getEntryBlock();
    // The slot must be an ENTRY-BLOCK alloca (`entryAlloca` puts it
    // there), so a store in the entry block dominates every use of it.
    if (slot->getParent() != entry) return;
    // The zero store goes immediately after the alloca; when the alloca is
    // the last instruction of the block, the store is appended at the end
    // of it — still inside the entry block, and still dominating.
    llvm::Instruction* after = slot->getNextNode();
    llvm::IRBuilder<> tmp(
        entry, after ? llvm::BasicBlock::iterator(after) : entry->end());
    tmp.CreateStore(llvm::Constant::getNullValue(slot->getAllocatedType()),
                    slot);
}

}  // namespace bezel::codegen
