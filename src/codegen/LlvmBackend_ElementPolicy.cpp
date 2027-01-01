#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/TypeInstantiator.hpp"

// #602 / §28.11 v0.134 — element-policy unification, batch 1.
// fix #619 / §28.11 v0.135 — widen class/interface row to include Interface.
// #602 batch 4 — uniform runtime finalization from the policy (the #545 hook).
//
// This translation unit owns the single source of truth for collection-element
// slot behavior: the `ElementPolicy` struct and its factory
// `elementPolicyFor(elemTy, owningFamily)`.  Every field in `ElementPolicy`
// corresponds directly to a column in the §28.11 v0.135 "element slot policy"
// table, and the factory's switch mirrors the table row-for-row with a
// per-row `// per §28.11 v0.135` citation.
//
// Batch 1: factory wired into the EXISTING helpers in LlvmBackend_Setup.cpp as
// thin delegates; no call sites change.
// Batches 2/3: all 82 call sites routed through the policy directly; old helpers
// (owningCollectionElemDisposer, owningDictValueDisposer, isStringElementSet,
// isStringValueDict, stringElementReleaseDisposer) deleted.
// fix #619: the batch-1 delegates had Class-only pre-checks that blocked
// interface element types from reaching the factory.  Those pre-checks are
// removed; collectionElemIsClass widened to Class|Interface.
// Batch 4 (#545 hook): elementDisposerArg() added (LlvmBackend_impl.hpp) —
// the single site that maps (elemTy, owningFamily) → llvm::Value* for every
// runtime dispose_elem parameter. bz_channel_new migrated onto it; Assign.cpp
// OwningDictionary move-out gate migrated from collectionElemIsClass to
// elementPolicyFor; isStringElementArray deleted (inlined into
// emitArrayRetainStringsIfStringArray which now calls elementPolicyFor directly).

namespace bezel::codegen {

// -------------------------------------------------------------------------
// elementPolicyFor — the §28.11 v0.135 table in code
// -------------------------------------------------------------------------
//
// Parameters
//   elemTy      — the resolved sema type of ONE element (genericArgs[0] for
//                 most collections; genericArgs[1] for an OwningDictionary
//                 value slot).  Null or Error → Value category (no policy).
//   owningFamily — true iff the containing collection is in the OWNING family
//                 (name prefixed "Owning", per the stdlib §4 naming convention).
//
// The table from §28.11 v0.134:
//
//  Element category                  | Borrowing family | Owning family
//  ──────────────────────────────────┼──────────────────┼──────────────
//  value type (non-move-only)        | copies           | rejected (*)
//  runtime-managed ref (string, fn…) | shared refs      | rejected (*)
//  class / interface type            | borrows          | owned
//  move-only value type              | rejected (*)     | rejected (*)
//
//  (*) sema rejects these combinations at instantiation; the policy for a
//  rejected combination is undefined (callers should not reach it, but we
//  return a safe Value/null policy rather than crashing).
//
// NOTE: "function types" (closures / first-class functions, §27.5 / §28.9)
// are categorised as RuntimeManaged — they are reference types managed by
// the runtime ARC (bz_closure_retain / bz_closure_release), exactly like
// string.  A future batch may split them further if needed; for now they
// share the RuntimeManaged row and the retainRelease=true flag tells callers
// to invoke bz_closure_retain/release rather than bz_string_retain/release
// (the concrete thunk selection remains in the helpers; the category is what
// matters here).
//
// "Boxed values" (§28.9 / §8.6 — a value type stored as an Object/interface
// at runtime via the boxing bridge) are also RuntimeManaged at the slot level:
// they are managed through the bz_box refcount.  In practice, an element type
// that arrived here as a Named TypeRef wrapping a record is handled by the
// VALUE arm (records are value types); a boxed record arriving as an
// Object-typed slot would be Named/Class, handled by the CLASS arm.  The
// boxing-for-dicts path is separate (valueBoxFreeThunk) and not touched here.

Emitter::ElementPolicy Emitter::elementPolicyFor(const sema::TypeRef* elemTy,
                                                  bool owningFamily) {
    // fix #4596 / §28.11 / §14.1 / §14.4 (v0.306): inside a MONOMORPHIZED
    // generic body the collection's `genericArgs[0]` is still the placeholder
    // type parameter (`T`), a Named TypeRef with a null `declaration`. Every
    // arm below is a declaration- or builtin-name test, so an unresolved `T`
    // fell past all of them into the Value row (null disposer) — and §28.11's
    // element-slot table is keyed on the element type's *element category*,
    // which §14.4 fixes at the INSTANTIATION, not at the generic declaration.
    // The consequence was that `using var l := new OwningLinkedList<T>();
    // l.AddLast(owned x);` inside `Inner<T>.Make` emitted
    // `bz_llist_free(l, NULL)` — the §28.11 "Dispose() of the collection /
    // owned slots: disposes every live element" row was skipped and the
    // transferred element leaked (issue #4596: 8,000 B / 500 allocations at
    // 500 iterations, for OwningLinkedList<T> and OwningArray<T> alike).
    //
    // Resolving here rather than at each of the ~80 call sites is deliberate:
    // this factory is the single source of truth for element-slot behaviour
    // (see the file header), and the per-site fix has already been paid for
    // once — `stampOwningElemDisposer` carries #816's local
    // `elementPolicyFor(resolveTypeParamRef(elemTy), true)`, which fixed only
    // the construction-time header stamp and left every free site behind.
    // Resolving centrally also keeps the INSERT and DISPOSE halves of a
    // co-ownership (`LinkedList<string>`'s retain/release, #2686) reading the
    // same category inside one monomorphization, which a per-site fix would
    // not guarantee. `resolveTypeParamRef` returns its argument unchanged for
    // any non-parameter ref and outside an active substitution, so nothing
    // outside a monomorphized generic body changes.
    elemTy = resolveTypeParamRef(elemTy);

    // ── Row 3: class / interface type ──────────────────────────────────────
    // per §28.11 v0.135: class/interface × owning  → owned (disposer thunk)
    //                    class/interface × borrowing → borrow (no disposer)
    //
    // §28.13 / stdlib §2.16 (#603): Shared<T> and Weak<T> have null declaration
    // (they are compiler-known builtins, not user TypeDecls). They are ref-counted
    // heap pointers that behave like class instances in collection slots: an
    // OwningArray<Shared<T>> OWNS its handles (releases on remove/clear/free) and
    // a borrowing Array<Shared<T>> just borrows them. Detect by astNode name before
    // the declaration check so they fall into the ClassOwned/ClassBorrow arm, not
    // the Value arm (the fall-through after this block).
    auto isSharedOrWeak = [](const sema::TypeRef* t) {
        if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
        if (t->declaration) return false;
        if (!t->astNode || !t->astNode->name || t->astNode->name->parts.empty())
            return false;
        auto n = t->headName();
        return n == "Shared" || n == "Weak";
    };
    // stdlib §5 (#651): IGrouping<TKey, T> elements are bz_grouping_t* pointers
    // produced by GroupBy(...). ToArray(). The producer LINQ path owns each
    // grouping (the source lazy's bz_groupby_free_groups call at dispose, the
    // §28.11 ownership chain), and only an OWNING collection that received
    // them via transfer takes ownership — a borrowing Array<IGrouping> just
    // BORROWS them, mirroring every other class/interface row in this table.
    // Mirrors the Subscription row below: gated on `owningFamily`. Before
    // #4308 the IGrouping arm unconditionally returned ClassOwned with the
    // groupingFreeThunk disposer, so even a borrowing Array<IGrouping> tried
    // to dispose each element at scope-end — a double-free against the lazy's
    // own bz_groupby_free_groups at its dispose, measured as a SEGV inside the
    // inner bz_array_free's `free(arr->data)` because the second free hits a
    // grouping whose `elements` field was already recycled (ASan: SEGV on a
    // near-NULL address — the freed chunk's recycled payload). Fix: match the
    // class/interface row of §28.11 v0.135 — owning → ClassOwned with the
    // groupingFreeThunk disposer; borrowing → ClassBorrow with a null disposer.
    auto isIGroupingElem = [](const sema::TypeRef* t) {
        if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
        if (t->declaration) return false;
        if (!t->astNode || !t->astNode->name || t->astNode->name->parts.empty())
            return false;
        return t->headName() == "IGrouping";
    };
    if (isIGroupingElem(elemTy)) {
        if (owningFamily) {
            // OwningArray<IGrouping>: the collection OWNS the elements, so
            // dispose each at scope-end / remove / clear. Use the cached
            // groupingFreeThunk() (built once per module, null-checked, same
            // pattern as sharedReleaseThunk).
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                groupingFreeThunk(),
                /*retainRelease=*/false
            };
        }
        // Borrowing Array<IGrouping>: just a borrow; no slot-side disposal
        // (the source owns them and disposes via bz_groupby_free_groups).
        return ElementPolicy{
            ElementPolicy::Category::ClassBorrow,
            ptrTy(),
            /*disposerThunk=*/nullptr,
            /*retainRelease=*/false
        };
    }
    // §2.11 (#838): a Subscription is a runtime-managed handle (bz_subscription_t*,
    // null declaration — a compiler-known builtin like Shared/Weak/IGrouping) that
    // is disposed by bz_subscription_dispose (unsubscribing). An owning collection
    // OWNS its Subscriptions and must dispose each at scope-end / clear / remove;
    // before this it fell through to the Value policy (null disposer) and the
    // subscriptions leaked (the handler kept firing after the collection died). A
    // borrowing collection of Subscriptions just borrows them (no disposal).
    if (isSubscriptionType(elemTy)) {
        if (owningFamily)
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                subscriptionDisposeThunk(),
                /*retainRelease=*/false
            };
        return ElementPolicy{
            ElementPolicy::Category::ClassBorrow,
            ptrTy(),
            /*disposerThunk=*/nullptr,
            /*retainRelease=*/false
        };
    }
    // §28.11 (#868): builtin OWNING-collection element types (OwningArray<R> etc.
    // as elements of an outer collection). These have declaration==nullptr
    // (compiler-known builtins, same as Shared/Weak/IGrouping/Subscription) so
    // they fall past the declaration-based class check below → were silently
    // treated as plain Value → inner collection never freed → leak.
    // Detect by name prefix and route to nestedCollectionDisposerThunk for the
    // owning-family (outer collection owns the inner), or ClassBorrow for the
    // borrowing-family (outer borrows inner — must NOT dispose it, or double-free).
    auto isOwningBuiltinCollection = [](const sema::TypeRef* t) {
        if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
        if (t->declaration) return false;
        if (!t->astNode || !t->astNode->name || t->astNode->name->parts.empty())
            return false;
        std::string_view n = t->headName();
        return n == "OwningArray" || n == "OwningStack" || n == "OwningQueue" ||
               n == "OwningLinkedList" || n == "OwningDictionary" || n == "OwningSet";
    };
    if (isOwningBuiltinCollection(elemTy)) {
        if (owningFamily) {
            // per §28.11, #868: owned slot — the inner collection must be freed
            // via its own runtime free fn + inner element disposer (recursive).
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                nestedCollectionDisposerThunk(elemTy),
                /*retainRelease=*/false
            };
        } else {
            // per §28.11, #868: borrowing outer collection — must NOT dispose the
            // inner collections (they are owned elsewhere); borrow-only slot.
            return ElementPolicy{
                ElementPolicy::Category::ClassBorrow,
                ptrTy(),
                /*disposerThunk=*/nullptr,
                /*retainRelease=*/false
            };
        }
    }

    // fix #4054 / §28.11 / §28.9: the BORROWING family of built-in collection
    // element types (Array<T> / Stack<T> / Queue<T> / LinkedList<T> /
    // FrozenArray<T> / Dictionary<K,V> / SortedDictionary<K,V>) — these have
    // declaration==nullptr (compiler-known builtins, same as the Owning family
    // above) so they fall past the declaration-based class check below →
    // without this arm an OwningArray<Array<int>>'s element was typed as
    // Value (null disposer) and bz_array_free was called with NULL element
    // disposer; the inner bz_array_t header + data buffer leaked per stored
    // element (issue #4054, 96,120 B at 800 iterations). The borrow family
    // does NOT own its elements, so the matching runtime free fn is called
    // with NULL inner disposer (the recursive-element-axis counterpart of
    // nestedCollectionDisposerThunks_'s Owning case).
    //
    // SortedSet / Set have a DYNAMIC backing (genericBackingType is non-null
    // for record/primitive/string T; null for class T), so they fall through
    // here too — but the free fn name is determined solely by the head and
    // matches the static-backing choice for the SHAPES the borrow family
    // admits (only class-typed T for SortedSet/Set; that case is array-backed).
    // The free-fn selection here mirrors nestedCollectionDisposerThunk's
    // (Array/Stack/Queue/FrozenArray → bz_array_free; LinkedList → bz_llist_free;
    // Dictionary/SortedDictionary → bz_dict_free).
    auto isBorrowingBuiltinCollection = [](const sema::TypeRef* t)
        -> std::optional<std::string_view> {
        if (!t || t->kind != sema::TypeRef::Kind::Named) return std::nullopt;
        if (t->declaration) return std::nullopt;
        if (!t->astNode || !t->astNode->name || t->astNode->name->parts.empty())
            return std::nullopt;
        std::string_view n = t->headName();
        // GRID-DEBT: #4054 — the borrow-builtin classification is needed
        // here because the OwningArray disposal cascade (fix #4054) must free a
        // stored element whose TYPE is a borrowing builtin collection via its
        // matching runtime free fn (bz_array_free / bz_llist_free / bz_dict_free)
        // with NULL inner disposer. Will consolidate onto a shared classifier
        // when the borrowing axis gets its own authority predicate.
        if (n == "Array" || n == "Stack" || n == "Queue" ||
            n == "LinkedList" ||
            n == "OwningBuffer" ||  // §4.14: OwningBuffer<T> is OWNING for T (a
                                    // class), but its borrow-family sibling —
                                    // borrowed array buffer — uses the same
                                    // bz_array_t* representation. The free fn
                                    // is the same; the OWNING case is handled
                                    // by isOwningBuiltinCollection above.
            n == "FrozenArray" || n == "Dictionary" || n == "SortedDictionary")
            return n;
        // SortedSet / Set are excluded here — they have dynamic backing.
        return std::nullopt;
    };
    if (auto collName = isBorrowingBuiltinCollection(elemTy)) {
        if (owningFamily) {
            // per §28.11, #4054: owned slot holding a BORROWING collection —
            // the inner must be freed via its matching runtime free fn with
            // a NULL inner disposer (the borrow family does not own its
            // elements; passing the inner's element disposer would double-
            // free values whose real owner is elsewhere).
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                borrowingCollectionDisposerThunk(elemTy, *collName),
                /*retainRelease=*/false
            };
        }
        // per §28.11, #4054: borrowing outer holding a borrowing inner —
        // neither disposes anything; borrow-only slot.
        return ElementPolicy{
            ElementPolicy::Category::ClassBorrow,
            ptrTy(),
            /*disposerThunk=*/nullptr,
            /*retainRelease=*/false
        };
    }

    // fix #6923 (§28.11, stdlib §4.2, v0.340): two more built-in element
    // kinds an OWNING slot must dispose, which the arms above miss because
    // they carry no user TypeDecl and are not in either name list:
    //   * `Set<T>` / `SortedSet<T>` — excluded from the borrowing list for
    //     their dynamic backing; borrowingCollectionDisposerThunk now decides
    //     that backing per type (buildCollectionTempDisposal), so the set
    //     heads route there too;
    //   * a vtable-less built-in class (Mutex, StringBuilder, ...), released
    //     the way its `using var` auto-drop releases it — that arm sits below
    //     the Task-family and TaskCompletionSource arms, which keep their own
    //     thunks.
    // Narrowed to the owning family: the borrowing family's slot is a borrow
    // with no disposal (§28.11), which the Value row below already gives.
    // `builtinTypeName` reads both the syntax-backed and the imported
    // (astNode-less) spelling, and is empty for a user or imported user type.
    if (owningFamily && elemTy && elemTy->kind == sema::TypeRef::Kind::Named) {
        const std::string_view bn = builtinTypeName(elemTy);
        if (bn == "Set" || bn == "SortedSet")
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                borrowingCollectionDisposerThunk(elemTy, bn),
                /*retainRelease=*/false
            };
    }

    // §30.5 / §28.11 (#1889): an owning collection of Task-family values
    // (Task / Task<T> / OwningTask<T>) owns each task frame, and disposing the
    // collection must also dispose the unconsumed class result and the fault
    // object (§30.9) of every element. A task is a builtin class with no user
    // TypeDecl (declaration == nullptr OR declaration->decl == nullptr), so it
    // does not match the declaration-based class arm below, nor any of the
    // other builtin-handle arms above — before this fix it fell through to the
    // Value row (null disposer), and bz_array_free / bz_llist_free /
    // bz_dict_free was called with a NULL disposer; every element's task
    // frame, async frame, and result slot leaked (208 B per element under
    // `bz$App$Make`, the #1889 element-half / #2224 deferred gap).
    //
    // The element thunk (taskElementDisposerThunk) runs the same complete
    // non-blocking task disposal protocol the `using var` task scope-end path
    // and the owned Task-family field path share via emitTaskDisposal —
    // fault-object prelude, per-T result_disposer attach (for OwningTask<T:
    // class>), and bz_task_fire_and_forget[_checked]. The borrowing family
    // retains the existing borrow-only policy: a borrowed task frame is
    // disposed elsewhere (the mint CALL's scope), so the outer collection must
    // NOT fire-and-forget it again — a double fire-and-forget on one
    // bz_task_t* corrupts async continuation state (#3096's symptom). The
    // Task branch is deliberately BEFORE the Shared/Weak / user-class arm so
    // a builtin task TypeRef never falls into the declaration-based test.
    if (elemTy && isTaskTypeName(elemTy)) {
        if (owningFamily) {
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                taskElementDisposerThunk(elemTy),
                /*retainRelease=*/false
            };
        }
        return ElementPolicy{
            ElementPolicy::Category::ClassBorrow,
            ptrTy(),
            /*disposerThunk=*/nullptr,
            /*retainRelease=*/false
        };
    }

    // fix #3685 / §30.5 / §28.11 / §28.3 (v0.287): TaskCompletionSource /
    // TaskCompletionSource<T> / OwningTaskCompletionSource<T> are runtime-
    // managed opaque handles (bz_tcs_t*, no vtable) that own their inner task
    // and (for OwningTaskCompletionSource<T:class>) its produced result. An
    // OWNING slot holding one of them (an OwningArray<TaskCompletionSource<T>>
    // element, OR the result slot of a Pattern A `Task<TaskCompletionSource<T>>`
    // async method whose result was never awaited) MUST release it at slot
    // disposal — the four-step TCS protocol (fault_if_pending, error-obj
    // cleanup, owned_result_dispose keyed by the TCS's own slot, fire-and-
    // forget the inner task, bz_tcs_free the struct).
    //
    // Without this arm these elements had no declaration ⇒ fell through to
    // the Value row (null disposer), and bz_array_free / bz_dict_free /
    // bz_task_fire_and_forget's per-T disposer chain was invoked with a NULL
    // disposer — leaking the bz_tcs_t struct + the inner task frame +
    // produced result (#3685's repro: 24 B bz_tcs_t + 184 B inner bz_task_t +
    // 4 B produced int, one allocation chain per Task<TaskCompletionSource<T>>
    // async call whose task was disposed unconsumed). The TCS branch is
    // deliberately BEFORE the declaration-based class arm so a builtin TCS
    // TypeRef never falls into the declaration-based test. Borrowing family
    // stays ClassBorrow — an outer collection borrows the inner TCS (its real
    // owner is elsewhere), and disposing it again would double-free.
    // per §30.5 / §30.11 / §28.3, v0.287
    if (isTaskCompletionSourceType(elemTy)) {
        if (owningFamily) {
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                tcsElementDisposerThunk(),
                /*retainRelease=*/false
            };
        }
        return ElementPolicy{
            ElementPolicy::Category::ClassBorrow,
            ptrTy(),
            /*disposerThunk=*/nullptr,
            /*retainRelease=*/false
        };
    }

    // fix #6923 (§28.11, v0.340): the vtable-less built-in half of the arm
    // above the Task-family arm (see there).
    if (owningFamily && elemTy && elemTy->kind == sema::TypeRef::Kind::Named) {
        const std::string_view bn = builtinTypeName(elemTy);
        if (!bn.empty() && vtablelessBuiltinReleaseIsKnown(bn))
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                vtablelessBuiltinElementDisposerThunk(elemTy, bn),
                /*retainRelease=*/false
            };
    }

    bool isSharedWeakElem = isSharedOrWeak(elemTy);
    // Distinguish Shared vs Weak for per-element release thunk selection.
    auto isWeakElem = [](const sema::TypeRef* t) {
        if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
        if (t->declaration) return false;
        if (!t->astNode || !t->astNode->name || t->astNode->name->parts.empty())
            return false;
        return t->headName() == "Weak";
    };
    if (isSharedWeakElem ||
        (elemTy && elemTy->kind == sema::TypeRef::Kind::Named &&
         elemTy->declaration &&
         // A built-in value type (`Range<T>`) belongs to row 1 (#10002).
         !elemTy->declaration->isValueBuiltin &&
         (elemTy->declaration->kind == ast::TypeDeclKind::Class ||
          elemTy->declaration->kind == ast::TypeDeclKind::Interface)) ||
        // fix #7987 (§28.11 / §28.1 / §28.3, v0.357): the DECLARATION-LESS
        // built-in interface head `IDisposable` / `IAsyncDisposable` as the
        // ELEMENT type of an owning collection. §28.11's element-slot policy
        // table classifies a "class / interface type" element in the OWNING
        // family as an **owned** slot ("class / interface type | borrows |
        // owned"), and the collection's `Dispose()` "disposes every live
        // element" — so `OwningArray<IDisposable>` OWNS its elements and must
        // dispose each of them.
        //
        // The head carries no user TypeDecl (`kBuiltinInterfaceHeads`,
        // src/common/BuiltinRegistry.cpp), so the declaration-keyed class/­
        // interface row above could not match it and the element fell to the
        // Value row (a null disposer) — `bz_array_free` was called with a NULL
        // element disposer and every element leaked (#7987: 25 600 B / 400
        // allocations for 200 CancellationTokenSources in an
        // `OwningArray<IDisposable>`; the destructor never ran).
        //
        // The discharge is the class-vtable slot-2 dynamic dispatch
        // (`elementDisposerThunk` — the same thunk the user-class row uses):
        // the runtime value of an `IDisposable` slot is a class instance
        // (§8.1 / stdlib §2.10) — a user class OR a stdlib built-in. For a
        // value that opens with a word-0 vtable the thunk's slot-2 call
        // reaches the value's own `Dispose()` and the block is then
        // reclaimed. Every built-in class does since fix #8608 (Channel<T>,
        // ChannelSender<T> and the completion sources were the last; see
        // `isDisposableInterfaceHeadType`).
        //
        // The BORROWING family keeps the borrow row (a null disposer): per
        // §28.11 a borrowing collection's slots are borrows and "are never
        // disposed — nor disposable through the collection", and §15.4's
        // fresh-store rule rejects storing an unbound owned temporary into
        // one. So `Array<IDisposable>` is unchanged by this arm.
        isDisposableInterfaceHeadType(elemTy)) {
        if (owningFamily) {
            // per §28.11 v0.135: owned slot — disposal cascades via vtable
            // for class/interface; via bz_shared_release / bz_weak_release for
            // Shared<T>/Weak<T> handles (which have no vtable).
            llvm::Function* thunk = isSharedWeakElem
                ? (isWeakElem(elemTy) ? weakReleaseThunk() : sharedReleaseThunk())
                : elementDisposerThunk();
            return ElementPolicy{
                ElementPolicy::Category::ClassOwned,
                ptrTy(),
                thunk,
                /*retainRelease=*/false
            };
        } else {
            // per §28.11 v0.135: borrow slot — no element disposal obligation.
            return ElementPolicy{
                ElementPolicy::Category::ClassBorrow,
                ptrTy(),
                /*disposerThunk=*/nullptr,
                /*retainRelease=*/false
            };
        }
    }

    // ── Row 2: runtime-managed reference (string, function types) ──────────
    // per §28.11 v0.134: runtime-managed × borrowing → shared references
    //                    runtime-managed × owning    → rejected at instantiation
    //                    (sema enforces the restriction; we return RuntimeManaged
    //                     for the borrowing case and a safe Value policy for the
    //                     owning case, which should never be reached).
    if (elemTy) {
        bool isString =
            elemTy->kind == sema::TypeRef::Kind::Primitive &&
            elemTy->primitive == sema::PrimitiveType::String;
        bool isFunctionType = elemTy->kind == sema::TypeRef::Kind::Function;
        if (isString || isFunctionType) {
            // per §28.11 v0.134: shared-reference slot — retain/release on
            // insert/remove/free; no disposal (runtime manages lifetime).
            // The owning family cannot have string/function-typed elements
            // (sema rejects at instantiation — §14.4 / §15.2); if somehow
            // reached, fall through to Value (safe no-op policy).
            if (!owningFamily) {
                return ElementPolicy{
                    ElementPolicy::Category::RuntimeManaged,
                    ptrTy(),
                    /*disposerThunk=*/nullptr,
                    /*retainRelease=*/true
                };
            }
            // DIVERGENCE vs §28.11 v0.134: owning family with runtime-managed
            // element type — spec says "rejected at instantiation"; if we reach
            // here the sema gate did not fire (possible in imported/generic
            // contexts not yet fully checked).  Return Value (no-op) rather than
            // crashing; this preserves prior behavior (a null disposer for
            // non-class elements, as in all prior helper implementations) and
            // keeps the suite green.
            return ElementPolicy{
                ElementPolicy::Category::Value,
                ptrTy(),
                nullptr,
                false
            };
        }
    }

    // ── Row 1: value type (non-move-only) ──────────────────────────────────
    // per §28.11 v0.134: value × borrowing → copies (no slot-level bookkeeping
    //                    value × owning   → rejected at instantiation
    //                    (same safe-fallback as above for the owning case)
    //
    // Everything that reaches here — primitives other than string, enums,
    // records, unit, inline arrays, unresolved/Error types — is treated as a
    // plain value.  Records are value types (§9); enums are integer-backed
    // (§10); inline arrays carry their elements by value (§15.1).
    //
    // Row 4 (move-only value type, §15.3): also lands here — rejected at
    // instantiation for BOTH families (§28.11 v0.134); the safe Value policy
    // means callers produce no per-slot disposal, which is the correct no-op.
    //
    // slotTy is nullptr here — value types are embedded/copied inline and
    // their concrete LLVM type varies; callers that need the LLVM type must
    // use lowerTypeRef directly (the helpers this batch delegates through all
    // do so already — they only call elementPolicyFor for the category).
    return ElementPolicy{
        ElementPolicy::Category::Value,
        /*slotTy=*/nullptr,
        /*disposerThunk=*/nullptr,
        /*retainRelease=*/false
    };
}

// fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the FUNCTION-typed half of the
// *runtime-managed reference* row's GIVE-BACK half — the per-element RELEASE
// thunk, the function-typed twin of `stringElementReleaseThunk`.
//
// §28.11 (v0.359, "Collection element ownership")'s element-slot policy table
// puts a FUNCTION type in the *runtime-managed reference* row (with `string`
// and `Type`), whose borrowing-family column reads "shared references": the
// collection owns a reference of its OWN on the element it stores, and the
// operations table gives that reference back when the slot goes away ("Remove
// / RemoveAt: removes the reference"; "Clear(): removes all"; the collection's
// `Dispose()`: "no user-visible work" — the references it holds go back
// invisibly). §28.9 puts a function-typed value in the runtime-managed tier.
//
// `bz_closure_release` is null-safe and runs the cell's envdtor at the last
// drop (the runtime's closure contract, §28.9). Built once with its own
// IRBuilder so the active `builder_` insert point is untouched (mirrors
// `stringElementReleaseThunk` / `elementDisposerThunk`).
llvm::Function* Emitter::functionElementReleaseThunk() {
    if (functionElementReleaseThunk_) return functionElementReleaseThunk_;
    auto* fnTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                         {ptrTy()}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                      "bz$fnElemRelease", module_.get());
    llvm::Argument* c = &*fn->args().begin();
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    llvm::IRBuilder<> b(entry);
    auto* relFn = runtime_.declare("bz_closure_release",
                                   llvm::Type::getVoidTy(llvm_), {ptrTy()});
    b.CreateCall(relFn, {c});   // null-safe in the runtime
    b.CreateRetVoid();
    functionElementReleaseThunk_ = fn;
    return fn;
}

// #9543 (§28.9 / §28.11 / §3.1, v0.361): the GIVE-BACK half of a sink kind
// (LlvmBackend_FnSlotSink.hpp), keyed on what the slot holds.
//
// A function value held at its FUNCTION type is the closure cell's base, and
// its slot gives the reference back through `functionElementReleaseThunk`.
// A function value held at `Object` is the cell's OBJECT VIEW: §3.1 has a
// function type "reach `Object` directly through the inheritance chain", so
// there is no box, and the `Object` slot's occupant is only known at run time.
// That slot gives the reference back through the runtime's
// `bz_obj_fnval_release`, which is already a `void(void*)` callback: it
// releases a function-value occupant (null-safe) and leaves every other
// occupant (a class instance, a string, a box) alone, so a wrong guess is a
// leak, never a release of a non-closure (the rule `emitObjectSlotFnvalOp`
// follows inline). Declaring it emits nothing until a sink installs it.
llvm::Function* Emitter::fnSlotReleaseThunk(FnSlotSink kind) {
    switch (kind) {
    case FnSlotSink::None:
        return nullptr;
    // #9543 lane D (§28.9 / §30.5, v0.361): a `Task<Object>` result is an
    // `Object` slot too, but its give-back is the TASK's own disposer
    // `bz_task_fnval_result_release` (the same occupant test), never
    // `bz_obj_fnval_release`: the runtime recognises that disposer BY IDENTITY
    // (`bz_task_disown_fnval_result`), so a read that may keep the value
    // (`bz_task_await_sync`) can still drop it. Any other thunk would be
    // released at teardown under such a reader (heap-use-after-free).
    case FnSlotSink::TaskResult:
        return runtime_.declare("bz_task_fnval_result_release",
                                llvm::Type::getVoidTy(llvm_), {ptrTy()});
    case FnSlotSink::ObjectSlot:
        return runtime_.declare("bz_obj_fnval_release", llvm::Type::getVoidTy(llvm_),
                                {ptrTy()});
    case FnSlotSink::DictionaryValue:
        // #9543 lane A: the table's give-back is the RUNTIME's
        // (`bz_dict_fnval_release`, bezel_runtime_collections.cpp), because
        // only the table knows whether it has lent a value to a reader that
        // took no reference of its own — see LlvmBackend_FnSlotSink.hpp,
        // *The dictionary value slot*.
        return runtime_.declare("bz_dict_fnval_release", llvm::Type::getVoidTy(llvm_),
                                {ptrTy()});
    case FnSlotSink::ArrayElement:
    case FnSlotSink::QueueElement:
    case FnSlotSink::StackElement:
    case FnSlotSink::LinkedListElement:
    case FnSlotSink::RecordField:
    case FnSlotSink::ChoicePayload:
        return functionElementReleaseThunk();
    }
    return nullptr;
}

// fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the TAKE half of the function
// row — the store into a shared-reference slot takes a reference of the
// collection's OWN (the GIVE-BACK half is `functionElementReleaseThunk`,
// installed wherever the collection gives the slot's reference back).
//
// A +1 PRODUCER's reference is TRANSFERRED into the slot (no retain), exactly
// as the `string` row's `isPlusOneStringProducer` gate does: the producer has
// no other holder, so a retain here would orphan its reference (a leak — the
// shape issue #9104 measured, 64 B per stored closure). Any other value is
// RETAINED: the slot takes a reference of its own and the source keeps its
// own, so the source may die while the collection lives (the
// heap-use-after-free issue #9112 measured).
//
// #9543 (§28.9 / §28.11, v0.361): this is the take of EVERY sink kind whose
// slot holds the function value at its function type
// (LlvmBackend_FnSlotSink.hpp); `emitFunctionElementSlotRetain` is its
// collection-element spelling.
void Emitter::emitFnSlotTake(const ManagedValue& mv, const ast::Expr* arg) {
    (void)arg;
    (void)forward(managedAs(mv, mv.value()));
}


// #9543 lane B (§28.9 / §28.11, v0.361; stdlib §4.6, §4.11): the
// `Queue<F>` / `Stack<F>` / `LinkedList<F>` element slot, paired by a RUNTIME
// stamp (LlvmBackend_FnSlotSink.hpp, `isFnSlotSinkPairedByStamp`). The stamp
// is set where the container is built, while it is still empty; codegen's
// part beyond that is precision only (a missed step leaks, never releases).
bool Emitter::isSeqFnValueSlotPaired(const sema::TypeRef* collTy) const {
    if (!collTy || collTy->kind != sema::TypeRef::Kind::Named ||
        collTy->declaration || collTy->genericArgs.size() != 1)
        return false;
    if (!isFnSlotSinkPairedByStamp(fnSlotSinkForSequenceHead(collTy->headName())))
        return false;
    const sema::TypeRef* el = collTy->genericArgs[0];
    return el && !el->nullable && isFunctionElementSlotType(el);
}

void Emitter::emitSeqFnValueStamp(llvm::Value* coll,
                                  const sema::TypeRef* collTy) {
    if (!coll || !coll->getType()->isPointerTy() ||
        !isSeqFnValueSlotPaired(collTy))
        return;
    const bool llist = collTy->headName() == "LinkedList";
    builder_.CreateCall(
        runtime_.declare(llist ? "bz_llist_fnval_pair" : "bz_seq_fnval_pair",
                         llvm::Type::getVoidTy(llvm_), {ptrTy()}),
        {coll});
}

void Emitter::emitSeqFnValueAdopt(llvm::Value* coll, llvm::Value* v,
                                  const sema::TypeRef* collTy) {
    if (!coll || !v || !coll->getType()->isPointerTy() ||
        !v->getType()->isPointerTy() || !isSeqFnValueSlotPaired(collTy))
        return;
    const bool llist = collTy->headName() == "LinkedList";
    builder_.CreateCall(
        runtime_.declare(llist ? "bz_llist_fnval_adopt" : "bz_seq_fnval_adopt",
                         llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}),
        {coll, v});
}

void Emitter::emitSeqFnValueStoreHandoff(llvm::Value* coll,
                                         const ManagedValue& mv,
                                         const sema::TypeRef* collTy,
                                         const ast::Expr* arg) {
    llvm::Value* v = mv.value();
    if (!arg || !isSeqFnValueSlotPaired(collTy)) return;
    if (forwardIfParked(managedAs(mv, v))) {
        emitSeqFnValueAdopt(coll, v, collTy);
        return;
    }
    // #10006 fix-forward (§28.9 / §28.11 / §30.5, v0.361): `(o as F)!` of a
    // `var o := await <task>` whose read SHARES (`collectSharedObjectAwaitReads`
    // admitted this store): the reader releases its own reference at `o`'s
    // scope end, so the slot's reference is re-counted as one the value always
    // had, the closure local's rule below. Only while the reader holds one: a
    // read that found no reference to share (its slot null) re-counts nothing
    // and the slot keeps the store's extra reference.
    {
        const ast::Expr* x = arg;
        while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(x))
            x = pb->operand.get();
        // The reader's pin slot. The DIRECT spelling names the reader itself
        // (`(o as F)!`); the ALIAS spelling (`var g := o as F; q.Enqueue(g!);`,
        // #10252) names the local the reader was narrowed into, whose reader
        // is recorded per declaration (`sharedObjectAwaitAliasReaders_`).
        auto* tt = dynamic_cast<const ast::TypeTestExpr*>(x);
        auto* oid = (tt && tt->op == "as")
                        ? dynamic_cast<const ast::IdentifierExpr*>(tt->operand.get())
                        : nullptr;
        auto* ols = oid ? dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*oid))
                        : nullptr;
        auto it = ols ? sharedObjectAwaitPinSlots_.find(ols->decl)
                      : sharedObjectAwaitPinSlots_.end();
        if (it == sharedObjectAwaitPinSlots_.end()) {
            // #10252: the alias local's reader.
            auto* aid = dynamic_cast<const ast::IdentifierExpr*>(x);
            auto* als = aid ? dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*aid))
                            : nullptr;
            auto rit = als ? sharedObjectAwaitAliasReaders_.find(als->decl)
                           : sharedObjectAwaitAliasReaders_.end();
            if (rit != sharedObjectAwaitAliasReaders_.end())
                it = sharedObjectAwaitPinSlots_.find(rit->second);
        }
        if (it != sharedObjectAwaitPinSlots_.end()) {
            llvm::AllocaInst* held = it->second;
            if (!held || held->getFunction() != currentFn_ || !coll || !v ||
                !coll->getType()->isPointerTy() || !v->getType()->isPointerTy())
                return;
            llvm::Value* ref = builder_.CreateLoad(ptrTy(), held);
            llvm::Value* nul = llvm::ConstantPointerNull::get(ptrTy());
            llvm::Value* rv = builder_.CreateSelect(
                builder_.CreateICmpEQ(ref, nul), nul, v);
            const bool llist = collTy->headName() == "LinkedList";
            builder_.CreateCall(
                runtime_.declare(llist ? "bz_llist_fnval_relieved"
                                       : "bz_seq_fnval_relieved",
                                 llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}),
                {coll, rv});
            return;
        }
    }
    // A bare closure LOCAL that owns a reference it releases at its scope end
    // (the escape walk relieved it through `isBuiltinArrayFunctionElementStore`'s
    // sequence row, LlvmBackend_Setup.cpp, or it was release-eligible anyway):
    // the slot's reference is re-counted as one the value always had. A local
    // that releases nothing (a `for var f in d` element, an alias) and a
    // parameter (call-bounded, §28.14) keep the store's reference as an extra
    // one, which a give-back releases: re-counting theirs would strand it.
    if (!isOwnedFnLocalRead(arg)) return;
    if (!coll || !v || !coll->getType()->isPointerTy() ||
        !v->getType()->isPointerTy())
        return;
    const bool llist = collTy->headName() == "LinkedList";
    builder_.CreateCall(
        runtime_.declare(llist ? "bz_llist_fnval_relieved" : "bz_seq_fnval_relieved",
                         llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}),
        {coll, v});
}

// #9543 lane C (§28.9 / §8.1 / §28.11, v0.361): the `Array<Object>` /
// `Set<Object>` element slot holding a function value's OBJECT VIEW. The
// slot's static type says nothing about its occupant, so the runtime stamp
// (2) makes every take and give-back test it (`bz_obj_is_fnval`): a function
// value is paired by lane A's rule, every other occupant is left exactly as
// on an unstamped container. A slot ADDRESS handed out untracked
// (`bz_array_ptr_at`) unpairs the container for good, so a write the pairing
// cannot see is never under-counted (a leak at worst).
//
// #10546 (§28.9 / §28.11, v0.361): the `Stack<Object>` / `Queue<Object>`
// element slot is the SAME slot: §28.11's element-slot policy gives every
// collection family one rule for a runtime-managed reference ("shared
// references": the slot stores the reference, `Remove` removes it, the
// collection's `Dispose()` gives it back invisibly), so the FIFO and LIFO
// families join the array-like ones. Their backing is the same `bz_array_t`,
// so the same stamp and the same occupant test apply.
bool Emitter::isSeqObjFnSlotPaired(const sema::TypeRef* collTy) const {
    if (!collTy || collTy->kind != sema::TypeRef::Kind::Named ||
        collTy->declaration || collTy->genericArgs.size() != 1)
        return false;
    const std::string_view head = collTy->headName();
    if (head != "Array" && head != "Set" && head != "Stack" && head != "Queue")
        return false;
    const sema::TypeRef* el = collTy->genericArgs[0];
    return el && el->kind == sema::TypeRef::Kind::Primitive &&
           el->primitive == sema::PrimitiveType::Object;
}

void Emitter::emitSeqObjFnStamp(llvm::Value* coll,
                                const sema::TypeRef* collTy) {
    if (!coll || !coll->getType()->isPointerTy() ||
        !isSeqObjFnSlotPaired(collTy))
        return;
    builder_.CreateCall(runtime_.declare("bz_seq_objfn_pair",
                                         llvm::Type::getVoidTy(llvm_), {ptrTy()}),
                        {coll});
}

// #9543 lane C (§28.9 / §9.6, v0.361): see the declaration. The occupant's
// `Equals` may be user code that keeps its argument, where the slot pairing
// never sees it.
bool Emitter::emitSeqObjFnScanGuard(llvm::Value* coll, llvm::Value* existing,
                                    llvm::Value* item,
                                    const sema::TypeRef* collTy) {
    if (!coll || !existing || !item || !existing->getType()->isPointerTy() ||
        !item->getType()->isPointerTy() || !isSeqObjFnSlotPaired(collTy))
        return false;
    builder_.CreateCall(
        runtime_.declare("bz_seq_objfn_scan_guard", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), ptrTy(), ptrTy(), ptrTy()}),
        {coll, existing, item, vtableTablePtr()});
    return true;
}

// #9543 lane C (§28.9 / §9.6, v0.361): the call-site keep of a scanned
// argument; see the declarations.
llvm::Value* Emitter::emitObjFnScanKeepBegin(const ast::CallExpr& call,
                                             llvm::Value*& seenOut) {
    seenOut = nullptr;
    const ast::Expr* arg = objFnScanKeptLocalArg(call);
    if (!arg) return nullptr;
    llvm::Value* fn = lowerExpr(*arg);
    if (!fn || !fn->getType()->isPointerTy()) return nullptr;
    seenOut = builder_.CreateCall(
        runtime_.declare("bz_objfn_scan_begin", i64(), {ptrTy()}), {fn}, "objscan.seen");
    return fn;
}

void Emitter::emitObjFnScanKeepEnd(const ast::CallExpr& call, llvm::Value* fn,
                                   llvm::Value* seen) {
    const bool guarded = objFnScanGuardedCall_ == &call;
    if (guarded) objFnScanGuardedCall_ = nullptr;
    if (!fn || !seen || !guarded || !builder_.GetInsertBlock()) return;
    builder_.CreateCall(
        runtime_.declare("bz_objfn_scan_end", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), i64()}),
        {fn, seen});
}

// fix #10670 (§28.9 / §28.11, v0.361): the PENDING scan keep — the
// reference of its own the scan keep took for an argument a built-in COMPARES
// against its occupants (`keepFnValueAtObjectScan`). The store's own take
// adopts it (the slot holds it); where the member stores NOTHING the call
// site gives it back after the call.
//
// The keep is taken only for a CALL's argument or for an INDEXER's key: the
// give-back belongs to the call / the indexer that took it
// (`emitObjFnScanKeepGiveBack`), and a position that is neither has no
// give-back to belong to.
//
// fix #10679 (§28.9 / §28.11, v0.361): the built-in dictionary's `[]` KEY
// position is a COMPARED position (#10436's `FnObjSite::compared` table), and
// an indexer read is not a call — so before this the keep was taken and never
// given back (one closure leaked per read).
void Emitter::emitObjFnScanKeepTake(llvm::Value* v) {
    if (!v || !v->getType()->isPointerTy()) return;
    if (objFnCallDepth_ <= 0 && objFnIndexerDepth_ <= 0) return;
    objFnScanKeepTakes_.push_back(v);
    builder_.CreateCall(
        runtime_.declare("bz_objfn_scan_keep_take", llvm::Type::getVoidTy(llvm_),
                         {ptrTy()}),
        {v});
}

// The give-back, after the call: every keep the call took (the values it
// compared) is given back, most recent first. The runtime hands back the
// MOST RECENT keep of each value, so a give-back never takes back another
// call's keep (the nested-call shape: a member call inside another member
// call's argument).
void Emitter::emitObjFnScanKeepGiveBack(std::size_t mark) {
    if (!builder_.GetInsertBlock()) return;
    while (objFnScanKeepTakes_.size() > mark) {
        llvm::Value* v = objFnScanKeepTakes_.back();
        objFnScanKeepTakes_.pop_back();
        builder_.CreateCall(
            runtime_.declare("bz_objfn_scan_keep_end", llvm::Type::getVoidTy(llvm_),
                             {ptrTy()}),
            {v});
    }
}

void Emitter::noteObjFnScanGuarded(const ast::CallExpr& call,
                                   llvm::Value* dict) {
    if (objFnScanKeepCall_ != &call) return;
    // A dictionary's probe is guarded only on a key-stamped table; the
    // runtime counts a scan of any other table as a sighting.
    if (dict && dict->getType()->isPointerTy())
        builder_.CreateCall(
            runtime_.declare("bz_objfn_scan_dict_note", llvm::Type::getVoidTy(llvm_),
                             {ptrTy()}),
            {dict});
    objFnScanGuardedCall_ = &call;
}

void Emitter::emitSeqObjFnStoreHandoff(llvm::Value* coll,
                                       const ManagedValue& mv,
                                       const sema::TypeRef* collTy,
                                       const ast::Expr* arg) {
    llvm::Value* v = mv.value();
    if (!arg || !coll || !v || !coll->getType()->isPointerTy() ||
        !v->getType()->isPointerTy() || !isSeqObjFnSlotPaired(collTy))
        return;
    // Did keepFnValueAtObjectScan take a reference of its own for the bare
    // local `a` (an `Object` scan position it did not exempt)?
    auto objFnScanKeptOwnedLocal = [this](const ast::Expr* a) {
        auto it = fnAtObject_.find(a);
        return it != fnAtObject_.end() && !fnAtObjectKeep_.count(a) &&
               fnAtObjectScan_.count(a) && resolvesToObject(it->second) &&
               !fnLocalReleasedBeforeTheFlip(a) && !fnLocalAlwaysReturned(a);
    };
    const sema::TypeRef* srcTy = ctx_.exprType(*arg);
    if (!srcTy || srcTy->kind != sema::TypeRef::Kind::Function) return;
    if (takeProducerReference(managedAs(mv, v))) {
        // The runtime adopt is occupant-tested and gives nothing back unless
        // the store counted an extra reference.
        builder_.CreateCall(runtime_.declare("bz_seq_fnval_adopt",
                                             llvm::Type::getVoidTy(llvm_),
                                             {ptrTy(), ptrTy()}),
                            {coll, v});
        return;
    }
    // A bare closure LOCAL that releases its own reference at its scope end
    // (the escape walk's relief, `isBuiltinObjectFunctionElementStore` in
    // LlvmBackend_Setup.cpp): as `emitSeqFnValueStoreHandoff`, the slot's
    // reference is re-counted as one the value always had; an unpaired
    // container retains one it never gives back.
    if (!isOwnedFnLocalRead(arg)) return;
    // ...unless the argument's scan keep (keepFnValueAtObjectScan) already
    // took a reference of its own for a local the body reassigns: that
    // reference is the slot's, handed over as a producer's is. Re-counting
    // the store's as well left one reference nothing gave back (#9543 lane
    // G review rev-g45: `a.Add(f); f := Mk(7);` leaked a closure per pass,
    // where the base lowering was clean).
    builder_.CreateCall(runtime_.declare(objFnScanKeptOwnedLocal(arg)
                                             ? "bz_seq_fnval_adopt"
                                             : "bz_seq_fnval_relieved",
                                         llvm::Type::getVoidTy(llvm_),
                                         {ptrTy(), ptrTy()}),
                        {coll, v});
}

// #10583 (§28.9 / §28.11, v0.361): the `Object`-typed element slot of a
// NODE-BACKED list (`LinkedList<Object>`). The array-backed family's pairing
// (lane C's `bz_seq_objfn_pair`, the occupant test `bz_obj_is_fnval`) never
// reaches it: a linked list's payload lives in the NODE, not in an array
// slot, so the pairing has to be built for the node family
// (`bz_llist_objfn_pair`, stamp value 2).
//
// §28.11's element-slot policy gives a runtime-managed reference the same
// rule in every collection family — "shared references": the slot stores the
// reference, the removal removes it, the collection's `Dispose()` gives it
// back invisibly — so the node family answers the same as the array one.
bool Emitter::isLlistObjFnSlotPaired(const sema::TypeRef* collTy) const {
    if (!collTy || collTy->kind != sema::TypeRef::Kind::Named ||
        collTy->declaration || collTy->genericArgs.size() != 1)
        return false;
    if (collTy->headName() != "LinkedList") return false;
    const sema::TypeRef* el = collTy->genericArgs[0];
    return el && el->kind == sema::TypeRef::Kind::Primitive &&
           el->primitive == sema::PrimitiveType::Object;
}

void Emitter::emitLlistObjFnStamp(llvm::Value* coll,
                                   const sema::TypeRef* collTy) {
    if (!coll || !coll->getType()->isPointerTy() ||
        !isLlistObjFnSlotPaired(collTy))
        return;
    builder_.CreateCall(
        runtime_.declare("bz_llist_objfn_pair", llvm::Type::getVoidTy(llvm_),
                         {ptrTy()}),
        {coll});
}

// The hand-off half of a store of `v` (spelled `arg`, a FUNCTION-typed
// source boxed at the `Object` slot) into a stamped linked list: a FRESH
// producer's reference becomes the slot's (`bz_llist_objfn_adopt`), a bare
// closure LOCAL that releases its own at its scope end re-counts the slot's
// reference as one the value always had (`bz_llist_objfn_relieved`).
void Emitter::emitLlistObjFnStoreHandoff(llvm::Value* coll,
                                          const ManagedValue& mv,
                                          const sema::TypeRef* collTy,
                                          const ast::Expr* arg) {
    llvm::Value* v = mv.value();
    if (!arg || !coll || !v || !coll->getType()->isPointerTy() ||
        !v->getType()->isPointerTy() || !isLlistObjFnSlotPaired(collTy))
        return;
    const sema::TypeRef* srcTy = ctx_.exprType(*arg);
    if (!srcTy || srcTy->kind != sema::TypeRef::Kind::Function) return;
    if (takeProducerReference(managedAs(mv, v))) {
        builder_.CreateCall(
            runtime_.declare("bz_llist_objfn_adopt", llvm::Type::getVoidTy(llvm_),
                             {ptrTy(), ptrTy()}),
            {coll, v});
        return;
    }
    // A bare closure LOCAL that releases its own reference at its scope end
    // (the escape walk's relief): the slot's reference is re-counted as one
    // the value always had, so the local may release its own.
    if (!isOwnedFnLocalRead(arg)) return;
    builder_.CreateCall(
        runtime_.declare("bz_llist_objfn_relieved", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), ptrTy()}),
        {coll, v});
}

// #10584 (§28.9 / §28.11, v0.361): is `e` a READ of a PAIRED collection slot
// whose occupant may be a function value — the `Object`-typed VALUE slot of a
// built-in dictionary, the `Object`-typed element slot of the array-backed
// family (the `Array` / `Set` slot lane C pairs) or of a node-backed linked
// list (the slot #10583 pairs)?
//
// §28.11's element-slot policy makes such a slot a shared-reference slot:
// the read is a "reference out" — the reader takes a reference of its own and
// releases it at its scope end, so the slot's reference may go back while the
// reader still holds the value. The reader's own reference is what lets the
// container's free give the slot's reference back (a lent value keeps a
// reference it kept before the slot was paired — a leak, never a
// use-after-free).
//
// The read that is a plain indexer get of the array-backed family is #10546's
// (the `Array` / `Set` slot's reader); the dictionary's `Object`-typed KEY
// slot has no reader of its own (a key is looked up, not read out).
bool Emitter::isObjPairedSlotRead(const ast::Expr* e) const {
    if (!e) return false;
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
        if (!ix->target) return false;
        bool vals = false;
        return isDictObjFnPaired(ctx_.exprType(*ix->target), &vals, nullptr) &&
               vals;
    }
    // The array-backed family's element reads that are not an indexer get:
    // `First` / `Last` / `ElementAt` (and their `*OrNull` twins).
    if (auto* call = dynamic_cast<const ast::CallExpr*>(e)) {
        if (!call->args.empty()) return false;
        auto* ma =
            dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
        if (!ma || !ma->target) return false;
        const std::string_view m = ma->member;
        if (m != "First" && m != "Last" && m != "ElementAt" &&
            m != "FirstOrNull" && m != "LastOrNull" &&
            m != "ElementAtOrNull")
            return false;
        return isSeqObjFnSlotPaired(ctx_.exprType(*ma->target));
    }
    // A linked list's `First` / `Last` PROPERTY (stdlib §4.6: `T?`).
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
        if (!ma->target) return false;
        if (ma->member != "First" && ma->member != "Last") return false;
        return isLlistObjFnSlotPaired(ctx_.exprType(*ma->target));
    }
    return false;
}

// #10584 (§28.9 / §28.11, v0.361): a local bound from a READ of a PAIRED
// collection's `Object`-typed element slot is a COUNTED slot: it takes a
// reference of its own on a function-value occupant (a run-time test, so a
// class instance, a string or a box is left alone) and releases it at its
// scope end (the pin, the #9061 mechanism). The slot's own reference may
// then go back while the reader still holds the value (§28.11's *reference
// out*).
//
// The retain goes through the RUNTIME's occupant test
// (`bz_obj_fnval_retain`), not the inline one: the read's confirmation
// (`confirmFnSlotReadTaken`) must see the reader's own retain through the
// read it confirms, so that the slot's reference goes back by the rule
// instead of as a lent one.
//
// Only a local every use of which keeps nothing past its scope qualifies
// (`dynFnvalMintPinSafe`); a local that may carry the value past its scope
// keeps the base behaviour (the bounded leak, never a release under a live
// reader).
bool Emitter::armObjSlotReadPin(const ast::LocalDecl* ld,
                                const ast::Expr* init, llvm::Value* v) {
    if (!ld || !init || !v || !v->getType()->isPointerTy()) return false;
    if (ld->isUsing || ld->isBindAtomClause) return false;
    if (ld->initializer.get() != init) return false;
    // The local's type: `Object` (the read's own type — the element slot's).
    const sema::TypeRef* it = ctx_.exprType(*init);
    if (!it || it->kind != sema::TypeRef::Kind::Primitive ||
        it->primitive != sema::PrimitiveType::Object)
        return false;
    if (!isObjPairedSlotRead(init)) return false;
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
    // The read the value came from: the slot's reference goes back by the
    // rule now that the reader holds one of its own.
    confirmFnSlotReadTaken(v);
    // The pin: the scope-end release (on the normal and the unwind path).
    llvm::AllocaInst* pin = allocCleanupSlot();
    builder_.CreateStore(v, pin);
    Disposal d{pin, nullptr};
    d.objectFnvalRelease = true;
    disposeStack_.back().push_back(d);
    return true;
}

// #10624 (§28.9 / §28.11, v0.361): the ITERATION read of a paired
// collection's `Object`-typed element slot is a "reference out" too — §28.11's
// element-slot policy names "indexer-get / default iteration" together, and
// the shared-reference column answers both with "reference out": the reader
// takes a reference of its own and releases it at its scope end, so the
// slot's reference may go back while the reader still holds the value.
//
// The iteration read is a different path from the terminal reads #10584
// covers: the linked list's node walk (`bz_llist_node_value_ptr`) and the
// dictionary's `.Values` snapshot (`bz_dict_values_str` / `_gen`) each record
// a LEND — the runtime's hand-out marker. At the container's disposal the
// give-back sees the lent container and WITHHOLDS the reference the value
// always had (§28.9's rule: a lent value keeps, at worst, a reference it
// kept before the slot was paired — a leak, never a use-after-free). So
// every read of a function value out of a paired slot leaked the closure.
//
// The fix has the two halves #10584's terminal-read fix has: the reader takes
// a reference of its own (the occupant-tested `bz_obj_fnval_retain`, so a
// class instance, a string or a box occupant is left alone), and the read
// records NO lend (the `_tracked` twin of the read), so the slot's reference
// goes back by the rule at the container's disposal.
//
// `curSlot` holds the element the reader currently holds: the reference goes
// back when the loop variable is RE-BOUND (§21.4 re-binds it on every
// iteration) and at the loop's end.
void Emitter::armObjSlotIterationRead(llvm::AllocaInst* curSlot,
                                      llvm::Value* elem) {
    if (!curSlot || !elem || !elem->getType()->isPointerTy()) return;
    // The reader's own reference (occupant-tested, through the runtime).
    builder_.CreateCall(
        runtime_.declare("bz_obj_fnval_retain", llvm::Type::getVoidTy(llvm_),
                         {ptrTy()}),
        {elem});
    // The PREVIOUS element's reader-reference goes back: the loop variable is
    // re-bound on every iteration, so the reader no longer holds it. The
    // release comes AFTER the retain above, so a value that appears in two
    // slots is never released below its own reference.
    llvm::Value* prev = builder_.CreateLoad(ptrTy(), curSlot, "obj.iter.prev");
    builder_.CreateCall(
        runtime_.declare("bz_obj_fnval_release", llvm::Type::getVoidTy(llvm_),
                         {ptrTy()}),
        {prev});
    builder_.CreateStore(elem, curSlot);
}

// #10624 (§28.9 / §28.11, v0.361): the reader's own reference goes back at
// the END of the last iteration — the loop variable's scope end. The slot is
// nulled so a second call (there is none today) cannot release it twice.
void Emitter::releaseObjSlotIterationRead(llvm::AllocaInst* curSlot) {
    if (!curSlot) return;
    llvm::Value* cur = builder_.CreateLoad(ptrTy(), curSlot, "obj.iter.last");
    builder_.CreateCall(
        runtime_.declare("bz_obj_fnval_release", llvm::Type::getVoidTy(llvm_),
                         {ptrTy()}),
        {cur});
    builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), curSlot);
}

// #9543 lane C (§28.9 / §8.1, v0.361): the dictionary twin of the
// `Array<Object>` pairing above — an `Object` VALUE or KEY slot of a built-in
// `Dictionary` / `SortedDictionary`. The runtime stamp tests every occupant
// it takes or gives back (`bz_obj_is_fnval`); an `OwningDictionary` keeps
// its own value disposal and is never stamped.
bool Emitter::isDictObjFnPaired(const sema::TypeRef* dictTy, bool* vals,
                                bool* keys) const {
    bool v = false, k = false;
    if (dictTy && dictTy->kind == sema::TypeRef::Kind::Named &&
        !dictTy->declaration && dictTy->genericArgs.size() == 2 &&
        (dictTy->headName() == "Dictionary" ||
         dictTy->headName() == "SortedDictionary")) {
        auto isObj = [](const sema::TypeRef* t) {
            return t && t->kind == sema::TypeRef::Kind::Primitive &&
                   t->primitive == sema::PrimitiveType::Object;
        };
        k = isObj(dictTy->genericArgs[0]) && !dictTy->genericArgs[0]->nullable;
        v = isObj(dictTy->genericArgs[1]);
    }
    if (vals) *vals = v;
    if (keys) *keys = k;
    return v || k;
}

void Emitter::emitDictObjFnStamp(llvm::Value* dict,
                                 const sema::TypeRef* dictTy) {
    bool v = false, k = false;
    if (!dict || !dict->getType()->isPointerTy() ||
        !isDictObjFnPaired(dictTy, &v, &k))
        return;
    builder_.CreateCall(
        runtime_.declare("bz_dict_objfn_pair", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), builder_.getInt32Ty(), builder_.getInt32Ty()}),
        {dict, builder_.getInt32(v ? 1 : 0), builder_.getInt32(k ? 1 : 0)});
}

void Emitter::emitDictObjFnStoreHandoff(llvm::Value* dict,
                                        const ManagedValue& mv,
                                        const sema::TypeRef* dictTy,
                                        const ast::Expr* arg, bool isKey) {
    llvm::Value* v = mv.value();
    bool sv = false, sk = false;
    if (!arg || !dict || !v || !dict->getType()->isPointerTy() ||
        !v->getType()->isPointerTy() || !isDictObjFnPaired(dictTy, &sv, &sk) ||
        !(isKey ? sk : sv))
        return;
    // As in emitSeqObjFnStoreHandoff.
    auto objFnScanKeptOwnedLocal = [this](const ast::Expr* a) {
        auto it = fnAtObject_.find(a);
        return it != fnAtObject_.end() && !fnAtObjectKeep_.count(a) &&
               fnAtObjectScan_.count(a) && resolvesToObject(it->second) &&
               !fnLocalReleasedBeforeTheFlip(a) && !fnLocalAlwaysReturned(a);
    };
    const sema::TypeRef* srcTy = ctx_.exprType(*arg);
    if (!srcTy || srcTy->kind != sema::TypeRef::Kind::Function) return;
    const char* fn = nullptr;
    if (takeProducerReference(managedAs(mv, v))) {
        fn = isKey ? "bz_dict_objfn_adopt_key" : "bz_dict_objfn_adopt_val";
    } else {
        // A bare closure LOCAL, which releases its own reference at its
        // scope end: re-count the slot's.
        if (!isOwnedFnLocalRead(arg)) return;
        // A reference the scan keep already took is the slot's (see
        // emitSeqObjFnStoreHandoff).
        if (objFnScanKeptOwnedLocal(arg))
            fn = isKey ? "bz_dict_objfn_adopt_key" : "bz_dict_objfn_adopt_val";
        else
            fn = isKey ? "bz_dict_objfn_relieved_key"
                       : "bz_dict_objfn_relieved_val";
    }
    builder_.CreateCall(
        runtime_.declare(fn, llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}),
        {dict, v});
}

bool Emitter::isSeqFnMoveOutCall(const ast::Expr* init) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(init);
    if (!call || !call->args.empty()) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || !ma->target) return false;
    const sema::TypeRef* rt = ctx_.exprType(*ma->target);
    if (!isSeqFnValueSlotPaired(rt)) return false;
    const std::string_view head = rt->headName();
    return (head == "Queue" && ma->member == "Dequeue") ||
           (head == "Stack" && ma->member == "Pop");
}

bool Emitter::confirmSeqFnTakeOut(llvm::Value* v) {
    // Only the move-out read the Dequeue / Pop arm noted (its `drop_out`
    // give-back); every other pending read keeps its own consumers' rules.
    if (!v || seqFnDropOutResult_ != v || lastFnSlotLentRead_.result != v)
        return false;
    seqFnDropOutResult_ = nullptr;
    return confirmFnSlotReadTaken(v);
}

bool Emitter::isLlistFnSlotChainCallee(const ast::Expr* callee) const {
    const ast::Expr* e = callee;
    while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e))
        e = pb->operand.get();
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e);
    if (!ma || !ma->target || (ma->member != "First" && ma->member != "Last"))
        return false;
    const sema::TypeRef* rt = ctx_.exprType(*ma->target);
    return isSeqFnValueSlotPaired(rt) && rt->headName() == "LinkedList";
}

static bool isLlistValueRead(const llvm::Instruction& ins) {
    auto* cb = llvm::dyn_cast<llvm::CallInst>(&ins);
    const llvm::Function* f = cb ? cb->getCalledFunction() : nullptr;
    return f && f->getName() == "bz_llist_node_value_ptr";
}

void Emitter::collectLlistValueReads(
        std::unordered_set<const llvm::Instruction*>& out) const {
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || !bb->getParent()) return;
    for (llvm::BasicBlock& b : *bb->getParent())
        for (llvm::Instruction& ins : b)
            if (isLlistValueRead(ins)) out.insert(&ins);
}

llvm::CallInst* Emitter::newLlistValueRead(
        const std::unordered_set<const llvm::Instruction*>& before) const {
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || !bb->getParent()) return nullptr;
    llvm::CallInst* found = nullptr;
    for (llvm::BasicBlock& b : *bb->getParent())
        for (llvm::Instruction& ins : b)
            if (isLlistValueRead(ins) && !before.count(&ins)) {
                if (found) return nullptr;  // more than one: not this shape
                found = llvm::cast<llvm::CallInst>(&ins);
            }
    return found;
}

bool Emitter::protoRecordAdopt(const ManagedValue& mv, const ast::Expr* e) {
    llvm::Value* v = mv.value();
    if (!protoUniformFn() || !v || !e) return false;
    // #10028 (§28.9 / §9.7, v0.361): `e` is a component argument the
    // closure-release walk admitted for a record local it releases at
    // scope end (`recordTakenFnArgs_`), although it is neither a +1
    // producer nor a function-typed local read: a BORROWED read (an
    // element, a field). The component takes a reference of
    // its own here, at the destination, so the source may let its value
    // go while the record still names it; `recordTakenFnArgsDone_` tells
    // the registration that the component does hold +1. Only in the body
    // the walk analysed, and only where a scope is open for the release
    // that pairs it.
    const bool admitted =
        currentFn_ == recordClosureReleaseEligibleFn_ &&
        !disposeStack_.empty() && recordTakenFnArgs_.count(e) != 0;
    if (forwardIfParked(mv)) {
        if (admitted) recordTakenFnArgsDone_.insert(e);
        return true;
    }
    if (!v->getType()->isPointerTy() || !protoFnType(ctx_.exprType(*e)))
        return false;
    // a join of +1 arms (each arm's temp drops its own), or a local that
    // releases its own reference at scope end: the cell is a bare alias
    // that nothing gives back, so it keeps a reference (a leak, never a
    // dangling cell).
    if (isPlusOneClosureProducer(e) || isOwnedFnLocalRead(e)) {
        retainFnValue(mv);
        if (admitted) recordTakenFnArgsDone_.insert(e);
        return true;
    }
    if (admitted) {
        retainFnValue(mv);
        confirmFnSlotReadTaken(v);
        recordTakenFnArgsDone_.insert(e);
        return true;
    }
    return false;
}

// §28.9 (v0.361): an `Object` slot the program names (a parameter, a
// local, a field, a return value) is NOT a counted slot yet: a store from
// `Object` to `Object` takes no reference, so no release can be paired
// with it. A function value converted into one therefore keeps a
// reference that nothing gives back: the statement temp's own, or a new
// one for a local that releases its own at scope end. A bounded leak,
// never a dangling cell. A borrowed source (a field read, a parameter)
// is left alone, as its holder keeps it.
// Returns whether a reference of its OWN was taken (the slot's): fix
// #10670 (§28.9, v0.361) reads the answer to know whether a pending
// scan keep is worth taking.
bool Emitter::keepFnValueAtObjectSlot(const ManagedValue& mv,
                                      const sema::TypeRef* slotTy,
                                      const ast::Expr* e) {
    llvm::Value* v = mv.value();
    if (!protoUniformFn() || !v || !e || !resolvesToObject(slotTy))
        return false;
    e = fnObjectViewSource(e);
    if (!isFnValuedExpr(*e)) return false;
    // A join one of whose arms owns its value (`h.F ?? lambda …`,
    // `n ?? f`) is not that arm's slot: it keeps a reference of its own.
    if (!mv.parked() && fnJoinKeepsItsValue(*e)) {
        if (v->getType()->isPointerTy()) {
            retainFnValue(mv);
            return true;
        }
        return false;
    }
    // The keep forwards a producer's cleanup: the reference is the
    // keep's now, and the `Object` slot the value is then stored in
    // takes it over from the keep (takeProducerReference).
    const bool took = protoRecordAdopt(mv, e);
    if (took && mv.parked()) fnRefsHeldByObjectKeep_.insert(mv.cleanup().id);
    return took;
}

bool Emitter::takeProducerReference(const ManagedValue& mv) {
    if (!mv.parked()) return false;
    if (fnRefsHeldByObjectKeep_.erase(mv.cleanup().id)) return true;
    (void)forward(mv);
    return true;
}

void Emitter::keepFnValueAtObjectFormal(const ManagedValue& mv,
                                        const sema::TypeRef* formalTy,
                                        const ast::Expr* e, const ast::Member* callee,
                                        std::size_t pi) {
    if (!protoUniformFn() || !resolvesToObject(formalTy)) return;
    if (objectFormalBorrowsFnValue(callee, pi)) return;
    keepFnValueAtObjectSlot(mv, formalTy, e);
}

// The same for the `Object` element / key position of a built-in
// collection call that COMPARES its occupants with the argument: with
// `Object` occupants the comparison is a user `Equals` / `GetHashCode`,
// which receives the argument as an `Object` formal and may keep it
// anywhere. A statement temp's reference is therefore not given back
// (a slot that stores it adopts that same reference), and a local keeps
// one unless the pre-#9543 walk released it with this call in place or
// every `return` hands it to the caller.
//
// `giveBack` (fix #10670, §28.9 / §28.11, v0.361): the member STORES
// into a paired built-in slot, so the reference of its own the scan keep
// takes is the SLOT's when the member stores the argument, and the CALL
// SITE gives it back when it stores nothing (a compare-only member, a
// `TryAdd` on a present element or key, a duplicate `Add`). A member that
// dispatches the value or hands it to a USER collection
// (`fnObjSiteGivesBack`) does NOT get the give-back: there the caller's
// reference is what keeps the value alive.
void Emitter::keepFnValueAtObjectScan(const ManagedValue& mv,
                                      const sema::TypeRef* slotTy,
                                      const ast::Expr* e, bool giveBack) {
    llvm::Value* v = mv.value();
    if (!protoUniformFn() || !v || !e || !resolvesToObject(slotTy)) return;
    e = fnObjectViewSource(e);
    if (!isFnValuedExpr(*e)) return;
    if (isOwnedFnLocalRead(e) &&
        (fnLocalReleasedBeforeTheFlip(e) || fnLocalAlwaysReturned(e)))
        return;
    // fix #10670 (§28.9 / §28.11, v0.361): the reference of its own the
    // scan keep takes is the SLOT's when the member STORES the argument
    // (the store's own take adopts it); where nothing is stored — a
    // compare-only member, a `TryAdd` on a present element or key, a
    // duplicate `Add` — no store adopts it, and the CALL SITE gives it
    // back after the call (`emitObjFnScanKeepGiveBack`, the runtime's
    // `bz_objfn_scan_keep_end`). Before this the reference was never
    // given back: one closure leaked per call.
    if (!keepFnValueAtObjectSlot(mv, slotTy, e)) return;
    if (giveBack) emitObjFnScanKeepTake(v);
}

bool Emitter::fnLocalAlwaysReturned(const ast::Expr* e) const {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    auto* loc = id ? dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id))
                   : nullptr;
    return loc && loc->decl &&
           fnLocalsAlwaysReturned_.count(
               static_cast<const void*>(loc->decl)) != 0;
}

void Emitter::keepFnValueAtObjectReturn(const ManagedValue& mv,
                                        const sema::TypeRef* retTy,
                                        const ast::Expr* e) {
    llvm::Value* v = mv.value();
    if (!protoUniformFn() || !v || !e || !retTy) return;
    // The `Object` return slot is the slot the `return` already handed
    // the producer's reference to (fnRefsHandedToCaller_): it holds it.
    if (mv.parked() && fnRefsHandedToCaller_.count(mv.cleanup().id))
        return;
    if (!mv.parked() && v->getType()->isPointerTy() &&
        dynamic_cast<const ast::IdentifierExpr*>(e)) {
        const sema::TypeRef* t = resolveTypeParamRef(retTy);
        if (t && t->kind == sema::TypeRef::Kind::Primitive &&
            t->primitive == sema::PrimitiveType::Object &&
            isFnValuedExpr(*e))
            retainFnValue(mv);
        return;
    }
    keepFnValueAtObjectSlot(mv, retTy, e);
}

void Emitter::forwardIntoHeapSlot(const ManagedValue& mv, const ast::Expr* e) {
    llvm::Value* v = mv.value();
    if (!protoUniformFn() || !v) return;
    if (mv.parked() ||
        (e && v->getType()->isPointerTy() &&
         protoFnType(ctx_.exprType(*e))))
        (void)forward(mv);
}

bool Emitter::isOwnedFnLocalRead(const ast::Expr* e) const {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    if (!id) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    return loc && loc->decl &&
           protoOwnedFnDecls_.count(static_cast<const void*>(loc->decl));
}

bool Emitter::fnLocalReleasedBeforeTheFlip(const ast::Expr* e) const {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    if (!id || closureReleaseEligibleFn_ != currentFn_) return false;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!loc || !loc->decl) return false;
    const void* key = static_cast<const void*>(loc->decl);
    if (closureReassignedLocals_.count(key)) return false;
    return closureReleaseEligible_.count(key) != 0 ||
           closureEscapingScopeEndRelease_.count(key) != 0;
}

bool Emitter::isFunctionElementSlotType(const sema::TypeRef* el) const {
    return isFunctionElementTypeRef(el);
}

// fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the FUNCTION-typed twin of
// `isStringElementTypeRef` — is this element a FUNCTION type (a closure /
// first-class function, §27.5)? §28.11's element-slot policy puts a
// function type in the SAME *runtime-managed reference* row as `string`
// (whose borrowing-family column reads "shared references"), so the two
// are co-owned identically: the collection takes a reference of its OWN at
// the store and gives it back when the slot goes away.
//
// The type is read RESOLVED (`resolveTypeParamRef`, §14.1): inside a
// MONOMORPHIZED generic body the collection's `genericArgs[0]` is still
// the placeholder `T`, and the element category is fixed at the
// INSTANTIATION (§3.6 rule 2 / §14.4) — so the TAKE half and the
// GIVE-BACK half must read the same SUBSTITUTED type or one of them
// would pair with the wrong element kind.
//
// A NULLABLE function type is the same row with the nullability stripped
// (§3.6's *Nullable forms* rule reads the element category of `V?` as
// `V`), exactly as the `string?` element is (§3.6, §28.11) — the
// null-safe retain/release is a no-op on `null`.
bool Emitter::isFunctionElementTypeRef(const sema::TypeRef* rt) const {
    const sema::TypeRef* r = resolveTypeParamRef(rt);
    return r && r->kind == sema::TypeRef::Kind::Function;
}

// fix #9104 / #9112 (§28.11, v0.359): the collection kinds whose
// function-element slot reference the collection gives back ITSELF — the
// slot's reference is released by the collection's free / Remove /
// RemoveAt / Clear, so a TAKE at the store is PAIRED with it (§28.11's
// element-slot policy is a PAIR: the store takes a reference of its own,
// and the slot's release gives it back).
//
// The kinds NOT here are not an oversight:
//   * the STACK and the QUEUE give their slot's reference back at
//     Pop() / Dequeue() — which does NOT release it (issue #8453, OPEN) —
//     so a reference taken at Push would be STRANDED when the element is
//     popped. The `string` row has the same gap (its Popped element
//     leaks, #8453); the function row does not open a second one.
//   * the LINKED LIST and the DICTIONARY have their own store and free
//     derivation sites (their element slot is a list node / a table
//     value, not an array slot); the function row's array half is not
//     theirs to enable, and issue #9076 is the opposite half of the same
//     slot policy for them.
//
// fix-forward #9104 (§28.11, stdlib §4.1 / §4.4 / §4.19, v0.359): the
// pair is a property of the RUNTIME slot, not of the static spelling of
// the receiver, so every head that names the SAME bz_array_t* storage is
// in the set. `IList<T>` and `IReadOnlyList<T>` are the borrowing
// array's own interface views (stdlib §4.4: `Array<T>: IList<T>`; only
// the array family implements the list interfaces, so the receiver is
// the array-backed slot — `isListInterfaceName`): a store through
// `xs: IList<Fn>` fills a slot the Array's free gives back, so it must
// take (MEASURED before this: `xs.Add(h.cb)` / `xs[0] := h.cb` through
// `IList<() -> int>` took nothing and the Array's `using var` free
// released the borrowed closure — heap-use-after-free). `FrozenArray<T>`
// is the copy `From(items: Array<T>)` makes of such slots (stdlib
// §4.19); it takes at that copy and gives back at its own free, so a
// `Clear()` of the source can no longer free what the copy still reads.
//
// #9543 (§28.9 / §28.11, v0.361): the set is no longer spelled here. A
// head maps to its SINK KIND (`fnSlotSinkForCollectionHead`, every head
// above maps to `FnSlotSink::ArrayElement`), and whether that kind is
// paired is the one predicate every sink's take, give-back and escape
// relief read (`isFnSlotSinkPaired`, LlvmBackend_FnSlotSink.hpp).
bool Emitter::isFunctionSlotPairedCollectionName(std::string_view collName) {
    return isFnSlotSinkPaired(fnSlotSinkForCollectionHead(collName));
}

// #9543 (§28.9 / §28.11, v0.361): the paired-kind test for a function
// value's SLOT, keyed on its SINK KIND (LlvmBackend_FnSlotSink.hpp): is
// `slotTy` a function type held at a slot of a PAIRED kind, whose store
// takes a reference of the slot's own (`emitFnSlotTake`) and whose release
// gives it back (`fnSlotReleaseThunk`)? `slotTy` is read RESOLVED (see
// above), so a monomorphized generic body's take and give-back agree.
//
// Every kind paired today keeps a FUNCTION-typed slot. A kind whose slot
// is typed otherwise (`FnSlotSink::ObjectSlot`: an `Object`-typed slot
// holding the cell's object view) is unpaired here, and its own pairing
// commit gives it its slot-type test.
bool Emitter::isFnSlotPaired(FnSlotSink kind, const sema::TypeRef* slotTy) const {
    if (!isFnSlotSinkPaired(kind)) return false;
    return isFunctionElementSlotType(slotTy);
}

bool Emitter::isFunctionElementSlotPaired(std::string_view collName,
                                          const sema::TypeRef* el) const {
    return isFnSlotPaired(fnSlotSinkForCollectionHead(collName), el);
}

bool Emitter::isFunctionElementSlotPaired(const sema::TypeRef* collTy,
                                          const sema::TypeRef* el) const {
    return isFunctionElementSlotPaired(slotCollectionHead(collTy), el);
}

bool Emitter::isDictFnValueSlotPaired(const sema::TypeRef* dictTy) const {
    if (!dictTy) return false;
    const FnSlotSink kind =
        fnSlotSinkForDictionaryHead(slotCollectionHead(dictTy));
    const std::size_t a = fnSlotSinkElementTypeArg(kind);
    if (a >= dictTy->genericArgs.size()) return false;
    return isFnSlotPaired(kind, dictTy->genericArgs[a]);
}

// fix #9104 / #9112 (§28.11, §28.9, v0.359): the TAKE half of the
// function row — the store into a shared-reference slot takes a reference
// of the collection's OWN, and the collection's free gives it back.
//
// A FRESH +1 PRODUCER's reference is TRANSFERRED (its single reference
// becomes the slot's — no retain, exactly as the `string` row's
// `isPlusOneStringProducer` gate does), because otherwise the producer's
// reference would be orphaned (the producer has no other holder). Any
// other value is RETAINED: the slot takes a reference of its own and the
// source keeps its own (the source may die while the collection lives).
//
// #9543 (§28.9 / §28.11, v0.361): the take is the same for every sink
// kind whose slot holds the function value at its function type, so it is
// `emitFnSlotTake`; this name is the collection-element spelling of it.
void Emitter::emitFunctionElementSlotRetain(const ManagedValue& mv,
                                            const ast::Expr* arg) {
    emitFnSlotTake(mv, arg);
}

// #2608 / #2635 / §28.11 / stdlib §4.3: record an OWNING array-backed
// collection's element disposer in its `bz_array_t` header at CONSTRUCTION,
// so an erased free site can recover it (bz_array_free_dynamic).
//
// Element ownership is otherwise a purely STATIC property, chosen at the
// free site from the collection's static type. That fails for an `owned`
// field typed by a read-only interface SHARED by both hierarchies
// (stdlib §4.3: "The two hierarchies share `IEnumerable<T>`,
// `IReadOnlyCollection<T>`, and `IReadOnlyList<T>` as common ancestors"),
// where one static type legitimately carries EITHER backing and the free
// site cannot tell which. The concrete type IS known at construction.
//
// WHY THIS IS A SHARED MEMBER RATHER THAN #2608's FUNCTION-LOCAL LAMBDA
// (#2635): #2608 inlined the stamp as a `[&]` lambda inside lowerNew's
// array arm, capturing that arm's `colName`/`rt`. It was therefore
// unreachable from the OTHER construction sites, which call
// `bz_array_alloc` directly and silently produced UNTAGGED owning arrays —
// a residual element leak, mechanically confirmed. Pairing the allocation
// with the tag in one callable is what stops the next construction site
// from skipping it.
//
// NEVER over-disposes: `owning` is the caller's CONCRETE-type test, a
// borrowing collection is never tagged, and an untagged header holds NULL,
// which is exactly the pre-#2608 behaviour.
void Emitter::stampOwningElemDisposer(llvm::Value* arr,
                                      const sema::TypeRef* elemTy,
                                      bool owning) {
    if (!arr || !owning) return;
    // #816: inside a specialized body the element may still be a generic
    // parameter — resolve it so elementPolicyFor can build the thunk (a
    // no-op outside a substitution).
    llvm::Function* d =
        elementPolicyFor(resolveTypeParamRef(elemTy), /*owningFamily=*/true)
            .disposerThunk;
    if (!d) return;   // value/unknown elements: nothing to run
    auto* setFn = runtime_.declare("bz_array_set_elem_disposer",
                                   llvm::Type::getVoidTy(llvm_),
                                   {ptrTy(), ptrTy()});
    builder_.CreateCall(setFn, {arr, d});
}

// fix #6519 (§28.11 / stdlib §4.7, v0.338): the bz_llist_t twin, for
// `OwningLinkedList<T>`'s construction sites. Same invariant as the array
// stamp above ("an owning backing is always tagged at construction"), same
// `owning` gate, same #816 `resolveTypeParamRef`, same NULL-means-
// "borrowing" reading — it just names the list's own setter, because the
// list's element disposer lives in a DIFFERENT header field than the
// array's. `LinkedList<T>` never calls this (its `owning` is false), so
// the borrowing list keeps the calloc-zeroed NULL and can never be
// over-disposed by a consulting free site.
void Emitter::stampOwningLlistElemDisposer(llvm::Value* list,
                                           const sema::TypeRef* elemTy,
                                           bool owning) {
    if (!list || !owning) return;
    llvm::Function* d =
        elementPolicyFor(resolveTypeParamRef(elemTy), /*owningFamily=*/true)
            .disposerThunk;
    if (!d) return;   // value/unknown elements: nothing to run
    auto* setFn = runtime_.declare("bz_llist_set_elem_disposer",
                                   llvm::Type::getVoidTy(llvm_),
                                   {ptrTy(), ptrTy()});
    builder_.CreateCall(setFn, {list, d});
}

// fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): is `rt` the `string`
// ELEMENT type of a BORROWING collection — NULLABILITY INCLUDED?
//
// §3.6's *Nullable forms* rule (v0.359) reads the ELEMENT CATEGORY of a
// nullable type `V?` as `V`, nullability stripped: "For borrow-bearing,
// holds-borrows, the choice classification, trivial-dispose, the element
// category and sendable, a nullable type `V?` is read as `V`, nullability
// stripped". So a `string?` element is the same §28.11 *runtime-managed
// reference* row as a `string` one, and that row's borrowing-family column
// is "shared references": the collection owns a +1 of its own on the
// element and releases it when the slot goes away. `null` is the
// null-safe retain/release no-op (§28.9's runtime-managed tier; `bz_string_
// retain`/`bz_string_release` are both null- and sentinel-safe) — the same
// reading #8207 applied to a `Dictionary<K, string?>` value.
//
// The `!nullable` gate that used to exclude a `string?` element from
// every string co-ownership site is issue #9064 (a +1 producer stored by
// `Array<string?>.Add` was neither retained nor TRANSFERRED, so its +1
// was orphaned — 6912 B / 384 allocations over 200 iterations) and issue
// #8485 (a BORROWED string stored by the same call was stored without a
// reference — a use-after-free once the source died). This predicate is
// the ONE place that reads the element's string-ness for the
// co-ownership sites, so the `string?` element now takes the same
// retain/transfer + release treatment as the `string` one.
bool Emitter::isStringElementTypeRef(const sema::TypeRef* rt) const {
    return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
           rt->primitive == sema::PrimitiveType::String;
}

// fix #9100 / §3.6 rule 2 / §14.1 / §14.4 / §28.11 (v0.359): the RESOLVING
// form of the string-element predicate. The ELEMENT CATEGORY of a
// collection's slot is a DERIVED TYPE PROPERTY (§3.6), and §3.6's rule 2
// ("Per-instantiation evaluation for generics") evaluates it at each
// instantiation, AFTER substituting the type arguments; §14.1's
// *Instantiation and its site* defines an instantiation as the constructed
// type obtained by substituting type arguments for its type parameters;
// §14.4 fixes the element category at the instantiation. So inside a
// MONOMORPHIZED generic body the collection's `genericArgs[0]` is still the
// PLACEHOLDER type parameter `T` (a Named TypeRef with a null
// declaration — §14.1's monomorphization keeps the DECLARATION's spelling),
// and a string-element co-ownership decision that reads it raw falls past
// the string test: the generic `Box<T>`'s `owned items: Array<T>` took NO
// +1 per element at insert while the DISPOSAL side — which resolves the
// element type (`emitOwnedFieldDisposals`, LlvmBackend_Disposal.cpp) —
// released one: an UNPAIRED pair, and (for an element whose owner had
// died) a heap-use-after-free — issue #9100: `Box<string?>` read a freed
// element. `resolveTypeParamRef` returns its argument unchanged for any
// non-parameter ref and outside an active substitution, so nothing outside
// a monomorphized generic body changes.
bool Emitter::isStringElementTypeRefResolved(const sema::TypeRef* rt) const {
    const sema::TypeRef* r = resolveTypeParamRef(rt);
    return r && r->kind == sema::TypeRef::Kind::Primitive &&
           r->primitive == sema::PrimitiveType::String;
}

// fix #9100 / §28.11 (v0.359): the collection kinds whose string-element
// slot reference the collection gives back ITSELF — the slot's +1 is
// released by the collection's free / Remove / Clear, so a retain at insert
// is PAIRED with it (§28.11's element slot policy is a PAIR: the store
// takes a reference of its own, and the slot's release gives it back).
//
// fix-forward #9100 (v0.359): the borrowing LINKED LIST is such a kind
// too. Since #9107 every one of its insert paths takes the +1 for a
// `string` AND a `string?` element (`llIsStrElem` in
// LlvmBackend_Calls3.cpp, `llitIsStrElem` in
// materializeHeapCollectionLiteral, the source constructor's
// `ctorRetainStr` in lowerNew), and every removal (`RemoveFirst` /
// `RemoveLast` / `RemoveNode` / `Remove` / `Clear`, through
// `llElemDisposer`) and every free gives it back — it has no Pop-style
// member that hands the reference out. Leaving it on the declaration-site
// reading made a generic body's insert take NOTHING while the caller's
// CONCRETE `LinkedList<string>` / `LinkedList<string?>` free released one
// per element (the "refcount over-release" abort of a generic
// `Fill<T>(l: LinkedList<T>, …)` at T = `string` / `string?`).
//
// fix-forward #9100 (v0.359): the FROZEN ARRAY is such a kind as well. Its
// one string-element take — the copying `FrozenArray<T>.From(items:
// Array<T>)` (stdlib §4.19; `tryLowerFrozenArrayCall` in
// LlvmBackend_Calls2.cpp) — already reads the SUBSTITUTED element type,
// it is immutable (no member removes or hands out a slot's reference), and
// its free releases every slot; so its release halves must resolve too.
// Leaving it on the declaration-site reading made a generic `Holder<T>`'s
// `owned items: FrozenArray<T>` field leak one reference per element at
// T = `string`. Its take co-owns a `string?` element too (§3.6 *Nullable
// forms*; the `!nullable` gate there was issue #9121), so every release
// half reads `string?` as `string` for it, as for Array and LinkedList.
//
// The other array-backed kinds are deliberately NOT here: the STACK and
// the QUEUE give their slot's reference back at Pop()/Dequeue(), which
// does NOT release it (issue #8453, OPEN) — a generic body that took that
// reference would strand it, so their insert keeps the declaration-site
// reading (and their free keeps the matching one; issue #9136 tracks the
// generic Push / Enqueue). The interface-headed aliases (IList /
// IReadOnlyList) are not here either: they have their own free path (the
// `using var` interface branch in LlvmBackend_Setup.cpp), which does not
// resolve the element type.
bool Emitter::isSlotReferencePairedCollectionName(std::string_view n) {
    // fix #8309: the sets. Every insert and `ToSet()` take the reference at the
    // substituted type.
    return n == "Array" || n == "LinkedList" || n == "FrozenArray" ||
           n == "Set" || n == "SortedSet";
}

const sema::TypeRef* Emitter::slotStringTestElementType(
        const sema::TypeRef* collTy, const sema::TypeRef* el) const {
    if (isSlotReferencePairedCollectionName(slotCollectionHead(collTy)))
        return resolveTypeParamRef(el);
    return el;
}

// fix-forward #9100 (v0.359): the collection head the slot tests key on.
// `TypeRef::headName` is EMPTY for the astNode-less static-factory-result
// shape (`FrozenArray<T>.From(...)`'s result: a builtin declaration, no
// astNode, no importedName — the shape #3907 records), so it falls back to
// `builtinTypeName`, the authority `isCollectionTypeName` reads — the
// predicate that routed the slot's collection to its disposal arm in the
// first place. MEASURED: a generic body's `using var f :=
// FrozenArray<T>.From(src)` took the +1 at the substituted type and its
// scope-end free, keyed on the empty head, read `T` raw and leaked.
std::string_view Emitter::slotCollectionHead(const sema::TypeRef* collTy) {
    if (!collTy) return {};
    std::string_view h = collTy->headName();
    return h.empty() ? builtinTypeName(collTy) : h;
}

// fix-forward #9100 / §3.6 / §3.6 rule 2 / §28.11 (v0.359): whether an
// unbound owned borrowing-collection TEMPORARY's slots co-own a string
// element — the one test `freeUnboundOwnedBorrowingArrayTemp`'s reclaim and
// its escape declines (`recvElemIsString` in LlvmBackend_Calls.cpp, the
// LINQ `ToDictionary`'s `valIsString`) read, so the decline and the release
// it declines cannot drift. A `string?` element counts for a PAIRED kind:
// its every insert takes the +1 for a `string?` as for a `string` (#9064's
// array family, #9107's linked list, FrozenArray's `From` — §3.6's *Nullable forms* read the
// element category of `V?` as `V`), so its reclaim must give it back.
// The other kinds keep the `!nullable` reading their inserts have.
bool Emitter::isUnboundTempStringElement(const sema::TypeRef* collTy,
                                         const sema::TypeRef* declEl) const {
    const sema::TypeRef* el = slotStringTestElementType(collTy, declEl);
    if (!el || el->kind != sema::TypeRef::Kind::Primitive ||
        el->primitive != sema::PrimitiveType::String)
        return false;
    const std::string_view head = slotCollectionHead(collTy);
    return !el->nullable || isSlotReferencePairedCollectionName(head);
}

// fix #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): the string-element
// test for a collection SLOT, keyed on the kind whose slot lifecycle is
// PAIRED — the kind that gives the slot's reference back ITSELF (its free
// / Remove / Clear release it), so the retain at insert is PAIRED with
// that release (§28.11's element slot policy is a PAIR: the store takes a
// reference of its own, and the slot's release gives it back).
//
// For such a kind the two halves must read the SAME element type, and
// inside a MONOMORPHIZED generic body that is the SUBSTITUTED type
// (§3.6's rule 2 evaluates the element category per instantiation, after
// substituting the type arguments; §14.1's monomorphization keeps the
// DECLARATION's spelling, so the collection's `genericArgs[0]` is still
// the placeholder type parameter `T`; §14.4 fixes the element category at
// the instantiation). The other kinds keep the DECLARATION-SITE reading:
// the STACK and the QUEUE strand the slot's reference at Pop()/Dequeue()
// (issue #8453, OPEN), so neither may take a reference the paired half
// does not give back. (The LINKED LIST joined the paired kinds in the
// #9100 fix-forward, once #9107 lifted its insert's `!nullable` gate.)
bool Emitter::isStringElementSlotPaired(std::string_view collName,
                                        const sema::TypeRef* el) const {
    if (isSlotReferencePairedCollectionName(collName))
        return isStringElementTypeRefResolved(el);
    return isStringElementTypeRef(el);
}

bool Emitter::isStringElementSlotPaired(const sema::TypeRef* collTy,
                                        const sema::TypeRef* el) const {
    // fix-forward #9100 (v0.359): `slotCollectionHead`, not `headName` —
    // the astNode-less factory-result shape has an empty `headName`.
    return isStringElementSlotPaired(slotCollectionHead(collTy), el);
}

// fix #4127 (§27.5 / §28.9, stdlib §4.8, v0.295): is `rt` the synthetic
// DictionaryEntry<string,V> shape LlvmBackend_Calls.cpp's isDict block
// rebuilds a fresh, independently-owned bz_string* Key for (field 0 of
// the {K,V} struct)? Same gate as isFreshDictEntryKeyReleaseTerminalLocal
// (LlvmBackend_Setup.cpp), reused here rather than re-derived, but tested
// on a bare TypeRef — a captured local's `declType` — since a capture
// site has no LocalDeclInitView (there is no initializer expression to
// read; the local may have been declared anywhere earlier in the body).
// Deliberately narrower than #4135's DrainedEntry sibling — that type is
// reached through a different lowering path (lowerDictDrainFor) with a
// different, larger set of owned fields, and is not this issue's scope.
bool Emitter::isDictEntryStringKeyTypeRef(const sema::TypeRef* rt) const {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    if (rt->headName() != "DictionaryEntry") return false;
    if (rt->genericArgs.size() < 2 || !rt->genericArgs[0]) return false;
    const sema::TypeRef* kt = rt->genericArgs[0];
    return kt->kind == sema::TypeRef::Kind::Primitive &&
           kt->primitive == sema::PrimitiveType::String && !kt->nullable;
}

bool Emitter::snapshotOwnsEntryKeys(const sema::TypeRef* elem) const {
    return elem && !elem->nullable &&
           isDictEntryStringKeyTypeRef(
               types_->substitute(elem, subst_.semaTypes()));
}

bool Emitter::isDrainedEntryTypeRef(const sema::TypeRef* rt) const {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    if (rt->headName() != "DrainedEntry") return false;
    return rt->genericArgs.size() >= 2 && rt->genericArgs[0] &&
           rt->genericArgs[1];
}

} // namespace bezel::codegen
