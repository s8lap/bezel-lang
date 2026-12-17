# Uniform ownership of runtime-managed values: design note (issue #9543)

Lane: r47-f-design (read-only design lane, Claude Fable 5.2). Date: 2026-12-17.
Revision 4. The non-author review `rev-f-design.review.md` REJECTED revision 1
and gave revision 2 ACCEPT-W-NOTES; revision 3 folded in the round-2 notes.
Revision 4 folds in the owner's assessment of revision 3 (the comment of
2026-12-17 on #9543): all 14 recommendations of section 8 are agreed, three
with a condition, and one gap is closed (proposal 0216 is the ground for
Phase B). The three revision logs at the end map each finding to its change.
Earlier revisions are kept beside this file as `design-note.v1.md`,
`design-note.v2.md` and `design-note.v3.md`.
Base measured: branch `r30-c1` at `6eb9781cc327`. Probes ran on the published
shared build of `15b662259289`; `git diff 15b662259 6eb9781cc -- src` is empty,
so that compiler is source-identical to the tip.
Spec revision cited throughout: v0.361.

Evidence tiers used in this note:

- MEASURED: I ran the grep or the probe on the base above. Scratch tools and
  outputs are in `/var/tmp/bezel-scratch/r47-f-design/work/` and `probes/`.
- QUOTED: taken from an issue comment or a lane handback, not re-measured.
- DESIGN: a proposal of this note.
- ESTIMATE: an order-of-magnitude number, not a count.

Symbols are cited by name. No `file:line` citation appears on purpose.

## 0. The problem and the answer in one page

Spec section 28.9 (v0.361) puts `string`, boxed values and function values in
the runtime-managed tier and says how the runtime manages them "is not part of
this specification". This implementation manages them by reference counting.

The codegen lowers every expression to a raw `llvm::Value*`. Whether that
pointer carries a reference of its own (+1) or is a borrow (+0) is not recorded
anywhere. Each CONSUMER re-derives it from the SHAPE of the AST with a
predicate (`isPlusOneStringProducer`, `isPlusOneClosureProducer`, ...), and
each local's scope-end release is decided by a whole-body escape walk
(`StringEscapeWalker`, `ClosureEscapeWalker`, ...). A shape the predicate does
not know leaks. A shape the predicate gets wrong is a use-after-free. Each fix
adds one more shape. That is the bug class of #9543.

The answer (DESIGN): ownership becomes a property of the lowered VALUE, decided
once by the code that produced it.

1. A producer returns a `ManagedValue`: the `llvm::Value*`, its kind, and
   either Owned (with a handle to a cleanup that will release it) or Borrowed.
2. A consumer never asks what the expression looked like. It calls one of
   three operations: `borrow` (use it at +0 inside the full expression),
   `forward` (take the +1; retains first if the value was borrowed), or
   `retainForSlot` (forward, store, release what the slot held).
3. Positions have one fixed convention: a slot holds +1, a return hands back
   +1, a parameter is +0 guaranteed by the caller, and a callee retains only
   when it stores. A body that outlives its call (async, iterator) stores its
   parameters. A read is Borrowed only from a place nothing can overwrite
   before the full expression ends (2.5); every other read retains.
4. Releases are not placed per shape. They are cleanups on one stack: the
   existing `disposeStack_`. A cleanup is a slot that is null when there is
   nothing to release. Every exit edge (normal, `break`, `return`, exception,
   frame teardown) runs the same stack.

Lane G (commit `ae531e8e8`, "narrow #9543") already runs this scheme for
function values held in slots, under `proto*` names, with the ownership still
classified from the AST and tracked by `llvm::Value*` identity. This note
generalises that scheme, gives it a typed API, and orders the migration.

Headline numbers (all MEASURED unless marked):

| Quantity | Value |
|---|---|
| Codegen size | 344,906 lines (`LlvmBackend_Setup.cpp` alone 85,311) |
| Predicate identifiers (the ratchet grep) | 81 |
| ... of which decide retain/release of a runtime-managed value (RETIRE) | 44 = 42 + 2 capture-cell gates whose residual is Q8 |
| ... of which stay (KEEP) | 26 = 19 owned-tier + 7 type facts |
| ... of which are grep artefacts (not predicates) | 11 |
| Escape walkers / policies (the ratchet grep) | 11, all retire in their rc role; 3 leave a residual consumer |
| "Raw retain/release sites" (the ratchet grep) | 427 mentions, of which only 37 are code |
| Real emission surface: `emit{String,Closure,Box}{Retain,Release}` call sites | 547 in 139 functions |
| `Disposal` rc-flag registration sites | 86 = 81 over 15 flags + 5 over 2 flags a `= true` grep misses |
| `*Eligible_` sets in `Emitter` | 26 = 17 rc-tier (retire) + 9 owned-tier or capture-cell (stay) |
| Approximate lines the retire set spans | about 25,000 (ESTIMATE from spans, 7 percent of codegen) |
| Migration steps proposed | 30 (5 scaffolding, 8 function values, 2 generics, 12 strings, 3 boxes) |

## 1. Inventory

### 1.1 Method

The three ratchet greps were replicated exactly as the f-ratchet brief defines
them, over `src/codegen/*.cpp` and `*.hpp`:

- predicates: 81 distinct identifiers. Matches the owner's number.
- walkers: 11 distinct structs. Matches.
- raw sites: 427 with no trailing word boundary (strings 210, closures 128,
  boxes 89). Matches. With a trailing `\b` the count is 425; the other 2 are
  `bz_box_retains` in comments.

Then each identifier was resolved to its definition and to the functions that
mention it in code (comment-only lines excluded). The per-identifier listing is
`work/inv.txt`. Line spans come from `work/spans.py` and include the comment
block that follows a function, so they are upper bounds.

FINDING (MEASURED). Of the 427 raw mentions only 37 are outside comments
(`bz_string_release` 19, `bz_string_retain` 4, `bz_closure_release` 5,
`bz_closure_retain` 3, `bz_box_release` 5, `bz_box_retain` 1), and every one
of the 37 is a STRING LITERAL: the symbol name passed to `declareC` in the six
wrappers and a few direct declares. About 390 are comments. Consequence for
the ratchet: with comments stripped the counter reads 37; with comments AND
string literals stripped it reads 0 (the reviewer measured this; I agree by
construction). The stripping rule per counter is in the recommendation at the
end of 1.6. The number that tracks the machinery is the wrapper call-site
count:

| Wrapper | Call sites |
|---|---|
| `emitStringRelease` | 196 |
| `emitStringRetain` | 120 |
| `emitClosureRelease` | 113 |
| `emitClosureRetain` | 79 |
| `emitBoxRelease` | 34 |
| `emitBoxRetain` | 5 |
| Total | 547 in 139 functions |

Functions with the most wrapper call sites: `tryLowerCollectionInstanceCall`
66, `lowerStmt` 42, `lowerExprInner` 23, `lowerLambda` 23, `emitDisposals` 21,
`lowerCallDispatch` 20, `lowerBinary` 18, `tryLowerBuiltinClassCall` 17,
`tryLowerPrimitiveStaticCall` 16, `lowerNew` 16.

A second emission surface is the `Disposal` record. A scope-end or unwind
release is requested by setting a flag on a `Disposal` and pushing it on
`disposeStack_`. Registration sites by flag: `stringRelease` 26,
`closureRelease` 15, `objectFnvalRelease` 9, `recordStringFields` 4,
`inlineArrayStringFields` 4, `choiceStringFields` 4, `boxRelease` 4,
`cellRelease` 3, `capturedCellContentRelease` 3, `valueLikeChoiceStrRelease` 2,
`recordClosureFields` 2, `objectStringRelease` 2,
`valueLikeChoiceClosureRelease` 1, `dictEntryValueRelease` 1,
`dictEntryKeyRelease` 1. Total 81. Two more string-release flags are missed
by a `flag = true` grep: `dictEntryKeyReleaseDeferred` (4 registrations) and
`dictEntryForReleaseInFlightKey` (1, assigned from an expression). Real total
86 over 17 flags.

### 1.2 Producers: every lowering entry point that can yield a managed value

All of these return a bare `llvm::Value*` (or `bool` plus an out-parameter).
None returns ownership.

| Family | Entry points (by name) | Size (MEASURED) |
|---|---|---|
| The dispatcher | `lowerExpr` (wrapper), `lowerExprInner` | `lowerExprInner` spans about 13,100 lines; 533 `return` statements; 32 AST `*Expr` kinds; about 27 `MemberAccessExpr` arms |
| User and builtin calls | `lowerCall`, `lowerCallDispatch`, `emitChainCall`, `lowerChainCallHandedOff`, `lowerFnValObjectMemberCall`, `lowerValueSemMethodOn`, `emitInlineGenericMethod`, `buildSpecializedMethodFn` | `lowerCallDispatch` 10,278 lines, 81 value returns |
| The `tryLower*Call` family | 28 functions, 23 return `llvm::Value*`: `tryLowerArraySpanCall`, `tryLowerAtomicCall`, `tryLowerBuiltinClassCall`, `tryLowerChannelAndDomainCall`, `tryLowerCollectionInstanceCall`, `tryLowerEncodingCall`, `tryLowerEnumFromNameOrNull`, `tryLowerEnumFromUnderlyingOrNull`, `tryLowerEnumNameOf`, `tryLowerFrozenArrayCall`, `tryLowerInlineArrayCall`, `tryLowerLazyLinqCall`, `tryLowerLinkedListInstanceCall`, `tryLowerMutexLockCall`, `tryLowerPrimitiveStaticCall`, `tryLowerResultCombinatorCall`, `tryLowerRootObjectBareCall`, `tryLowerSemaphoreTokenCall`, `tryLowerSerializationCall`, `tryLowerSetAlgebra`, `tryLowerStringMethod`, `tryLowerTcsCall`, `tryLowerValueSemanticsCall`. 5 return `bool`: `tryLowerAtomicValueSet`, `tryLowerConsoleCall`, `tryLowerEventCompound`, `tryLowerFileStreamPositionSet`, `tryLowerStreamPositionIncrDecr` | value returns: `tryLowerBuiltinClassCall` 315, `tryLowerCollectionInstanceCall` 213 (13,936 lines), `tryLowerPrimitiveStaticCall` 70, `tryLowerLazyLinqCall` 56, `tryLowerStringMethod` 43, `tryLowerArraySpanCall` 38 |
| Member reads | the `MemberAccessExpr` arms of `lowerExprInner`, `lowerVirtualPropertyGet`, `lowerIndexerGet`, `lowerCollectionIndexerGet`, `lowerBuiltinCollMemberRef`, `lowerMoveFromCollectionSlot` | about 27 arms plus 5 functions |
| Operators | `lowerBinary` (concatenation, comparison, user operators), `lowerUnary`, `lowerShortCircuit`, `lowerConversion`, `lowerTypeTest` | `lowerBinary` 2,803 lines, 76 value returns |
| Literals | `lowerStringLiteral`, the Interpolated / Verbatim arms of `lowerExprInner`, `materializeHeapCollectionLiteralImpl`, `materializeHeapDictLiteralImpl`, `materializeHeapSetLiteral`, `lowerReturnCollectionLiteral`, `lowerCollectionLiteralElementOrUnitNull` | 7 |
| Closures | `lowerLambda`, `lowerEventHandlerClosure`, the method-reference arms of `lowerExprInner`, the thunk makers `makeMethodThunk`, `makeClassDisposeThunk`, `makePrimIntrinsicThunk`, `makeBuiltinListMemberThunk`, `makeGenericMethodThunk` | `lowerLambda` 6,507 lines |
| Boxes | `boxValue`, `boxForTarget`, the implicit-boxing arms of call and store lowering | 2 functions plus arms |
| Awaits | `lowerAwait`, `emitAwaitSuspend`, the task-result reads (`emitAsyncObjectResultTake`) | 3 |
| `??` and `?.` | `lowerCoalesce`, `lowerNullCondChain`, `lowerNullCondCall`, `lowerNullCondBuiltinCall`, `lowerNullCondValueSemCall`, the `NullCondMember` arm | 6 |
| Joins | `lowerConditional`, `lowerCaseExpr`, `lowerCondBoundaryExpr`, `lowerBindExpr` | 4 |
| Constructions | `lowerNew`, `buildRecordValue`, `lowerWith`, `inlineCtorBody` | `lowerNew` 5,828 lines, 70 value returns |
| Pattern bindings | the binding arms of `lowerCaseExpr`, `lowerTypeTest`, and the `case` statement arm of `lowerStmt` | 3 |
| Generic bare `T` | no entry point of its own. Generics are monomorphised (`buildSpecializedMethodFn`, `emitInlineGenericMethod`; `emittingGenericTemplateBody_` marks the dead template). A `T`-typed expression is managed exactly when the active substitution makes it so | see 2.6 |

Totals: about 2,200 single-line `return <expr>;` statements in 205 lowering
functions (`work/returns-by-fn.txt`). This is an upper bound on producer exits,
because it includes the `bool`-returning lowerers. It is the number that makes
"change every lowering function's return type in one step" impossible, and it
is why section 3 uses a side register instead.

### 1.3 Consumers: every position that asks a producer predicate or a walker

| Consumer position | Functions that decide (by name) | What they ask today |
|---|---|---|
| Local declaration | `lowerLocalDecl`, `armStringLocalRefcount`, `armClosureLocalRefcount`, `armClosureLocalPendingRelease` | membership of the declaration in an eligibility set computed by a whole-body walk; `isPlusOneBoxProducer`; `isPlusOneStringProducer` |
| Local reassignment | `lowerStringLocalReassign`, `lowerClosureLocalReassign`, `lowerCapturedClosureLocalReassign`, `lowerValueLikeChoiceLocalReassign`, the assignment arms of `lowerStmt` (20 asks of `isPlusOneStringProducer`, 5 of `isPlusOneClosureProducer`) | producer predicate on the right-hand side |
| Field and property stores | `lowerStringFieldStore`, `lowerClosureFieldStore`, `lowerBoxFieldStore`, `lowerDynBoxFieldStore`, `lowerDynFnvalFieldStore`, `lowerImportedBoxFieldStore`, `lowerObjectStringFieldStore`, `lowerImportedRecordFnPropertyStore`, `lowerValueLikeChoiceFieldStore`, `lowerPropertySetValue`, `lowerVirtualPropertySet`, `lowerImportedPropertySetValue`, `lowerAccessorNullCoalescingAssign`, `emitOwnFieldInitSeq` | producer predicate; local `isProducer` flags |
| `ref` / `out` stores | `lowerStringRefParamStore`, `lowerClosureRefParamStore`, `protoRefParamFnStore`, `refFormalMayWrite`, `refFormalMayWriteMethod`, `closureRefParamStoreDisciplineFires` | producer predicate; `RefFormalMayWriteWalk` |
| Call arguments | `buildOrderedArgs`, `prepareCallArgProducerRelease`, `lowerCallDispatch`, `emitChainCall`, `releaseIndexArgStringProducers`, `releaseIndexArgClosureProducers`, `dischargeArgBoxCall`, `pinBoxBorrowArgument`, `tryLowerConsoleCall`, `tryLowerStringMethod`, `tryLowerPrimitiveStaticCall`, `tryLowerBuiltinClassCall`, `makeMethodThunk`, `makeGenericMethodThunk` | producer predicate (plain, `Under`, `PeelingBang`); callee-body walks `isCalleeParamNonEscaping`, `isCalleeValueParamNonEscaping`, `isCalleeValueReceiverNonEscaping` |
| Returns | `emitReturn` (no ownership logic at all), the `return` arm of `lowerStmt`, `returnedStringLocalOwnsPlusOne`, `returnedClosureLocalOwnsPlusOne`, `laneEReturnPlan`, `laneEEmitReturnTake`, `mintObjectReturnStringRef`, `keepFnValueAtObjectReturn` | producer predicate; eligibility sets |
| Captures | `lowerLambda` (23 wrapper sites), `collectCellFreeEligible`, `collectBoxCaptureLocals`, `captureClosureLocalEscapes`, `capturedStringReturnedEscaping`, `capturedStringReturnedOwned`, `capturedStringReturnedCellOwned` | `ClosureEscapeWalker`, `BoxEscapeWalker`, `isCallBoundedClosureArgPosition` |
| Collection adds and element stores | `tryLowerCollectionInstanceCall` (29 asks of `isPlusOneStringProducer`), `lowerCollectionIndexerSet`, `lowerIndexerSet`, `lowerIndexerCompoundCore`, `tryLowerLinkedListInstanceCall`, `tryLowerLazyLinqCall`, the three literal materialisers | producer predicate; `isClosureSlotProducer`; `isFreshClosureCellArg`; the `FnSlotSink` table |
| Comparisons and operators | `lowerBinary` (9 string asks, the `isProducerClosureOperand` local, 18 wrapper sites), `userOperatorOperandNonEscaping` | producer predicate on each operand |
| Joins | `lowerConditional`, `lowerCaseExpr`, `lowerCoalesce`, `fnJoinArms`, `fnJoinKeepsItsValue` | producer predicate on each arm; `isPlusOneClosureConditionalOperand` |
| Discards and expression statements | the expression-statement arm of `lowerStmt`, `classifyFreshValueShapedTemp`, `emitDiscardedValueShapedTempRelease`, `emitCondBoundaryValueShapedTempReleases` | producer predicate; record freshness predicates |
| Constructions | `lowerNew` (8 asks + 2 `Under`), `buildRecordValue`, `lowerWith`, `protoRecordAdopt` | producer predicate; `isClosureSlotProducer` |
| Whole-body pre-passes | 51 `Emitter::collect*` definitions; `emitFunctionBody` alone calls about 22 of them | the walkers |

Consumer counts per predicate (number of distinct functions that call it in
code): `isPlusOneStringProducer` / `Under` 76, `isPlusOneClosureProducer` /
`PeelingBang` 48, `isFreshOwnedClassProducer` about 20,
`isFreshRecordConstructionOfExactType` 10, `isCalleeParamNonEscaping` 9,
`isCalleeValueParamNonEscaping` 8, `isPlusOneBoxProducer` 3.

### 1.4 The 81 predicate identifiers

Bins:

- R = RETIRE. Decides a retain or a release of a runtime-managed value
  (`string`, function value, box), or carries such a verdict.
- O = KEEP (owned tier). Decides a `Dispose` or a free of a class or
  collection temporary (spec section 28.3.11 *Unbound owned temporaries*,
  section 28.11, v0.361). Not runtime-managed. Destructor timing is observable
  there (K8.1: "in reverse production order"), so it is out of this campaign.
  See open question Q2.
- T = KEEP (type fact). Classifies a type; decides no ownership.
- K = RETIRE in the rc role, with a residual. The two K predicates gate where
  a capture cell is reclaimed and whether a callback's +1 is released at the
  call. They do not read a sema classification: one re-derives the section
  28.14 shape from the AST (its own comment calls it a strict
  under-approximation of `callBoundedClosureArgs`), the other reads the
  codegen fact `calleeFrameHoldsClosureParam`. Their residual consumer is the
  capture-cell analysis (Q8). Revision 1 listed them as KEEP; the R43 census
  on the issue had them in its retire list, and that was right.
- X = not a predicate. A grep artefact.

The second column is the number of mentions in codegen (comments included).

| Identifier | Mentions | Bin | Code consumers (by name) | What it decides |
|---|---|---|---|---|
| `collectBoxReleaseEligible` | 20 | R | `emitFunctionBody`, `emitDisposerCore` | which box locals release at scope end |
| `collectClosureReleaseEligible` | 132 | R | `emitFunctionBody` x2, `AccessorClosureScope` ctor, `buildRecordValue`, `buildSpecializedMethodFn`, `emitAsyncIteratorMethod`, `emitAsyncLambda`, `emitAsyncMethod`, `emitConstructorBody`, `emitDisposerCore`, `emitIteratorMethod`, `emitStaticConstructorBody`, `ensurePropertyBlockGetter`, `inlineCtorBody`, `lowerLambda` | which closure locals release at scope end; span about 3,080 lines |
| `collectInlineArrayStringCallResultReleaseEligible` | 9 | R | `emitFunctionBody` | release of string slots of an inline-array local bound to a call result |
| `collectObjectStringReleaseEligible` | 19 | R | `emitFunctionBody` x2, `lowerLambda` x2 | release of a string held in an `Object` local |
| `collectRecordCallResultReleaseEligible` | 24 | R | `emitFunctionBody` | release of string and closure components of a record local; span about 1,370 lines |
| `collectStringReleaseEligible` | 89 | R | `emitFunctionBody`, `emitAsyncIteratorMethod` x2, `emitIteratorMethod` x2, `buildSpecializedMethodFn`, `emitAsyncLambda`, `emitAsyncMethod`, `emitConstructorBody`, `emitDisposerCore`, `ensureIndexerBlockGetter`, `ensurePropertyAccessorFn`, `ensurePropertyBlockGetter`, `inlineCtorBody`, `lowerLambda` | which string locals release at scope end; span about 890 lines |
| `collectValueLikeChoiceCallResultReleaseEligible` | 6 | R | `emitFunctionBody` | release of a choice local's string payload |
| `collectValueLikeChoiceClosureReleaseEligible` | 4 | R | `emitFunctionBody` | release of a choice local's closure payload |
| `isAllBorrowConditionalOverFormal` | 2 | R | method of `FormalInvocationOnlyWalk` | all arms borrow a formal, so no retain |
| `isAllBorrowedClosureJoin` | 2 | R | local lambda in `collectClosureReleaseEligible` | same, for a join bound to a local |
| `isAsyncCallBoundedArg` | 1 | X | none | comment fragment of the next name |
| `isAsyncCallBoundedArgPosition` | 4 | K | `buildOrderedArgs` | cell-reclaim gate for a lambda literal at a plain async callee's call-bounded formal; reads `calleeFrameHoldsClosureParam` |
| `isBorrowBearingRecordCommon` | 3 | X | none in codegen | comment mention of a `src/common` type fact |
| `isBorrowedClosureArm` | 4 | R | local lambda in `collectClosureReleaseEligible` | arm of a join is a borrow |
| `isBorrowedClosureCaseJoin` | 2 | R | same | same, `case` |
| `isBorrowedClosureOperand` | 5 | R | same | same, `??` operand |
| `isBorrowedClosureRead` | 12 | R | same | initialiser is a borrowed read |
| `isBorrowedFn` | 6 | X | `emitDisposals`, `emitTaskDisposal`, `emitTcsRelease` | an LLVM declaration variable for `bz_is_exc_borrowed` |
| `isBorrowingArray` | 1 | X | none | comment fragment |
| `isBorrowingArrayHead` | 2 | T | bool local in `tryLowerBuiltinClassCall` | type head is a borrowing array |
| `isBorrowingArrayLiteralLocal` | 9 | O | `collectBorrowingArrayFreeEligible` | free of a literal array's backing |
| `isBorrowingBuiltinCollection` | 3 | T | local lambda in `elementPolicyFor` | type fact |
| `isBorrowingColl` | 3 | T | local lambda in `collectBorrowingArrayFreeEligible` | type fact |
| `isBorrowingDictLiteralLocal` | 9 | O | `collectBorrowingArrayFreeEligible` | free of a literal dictionary |
| `isBorrowingListIface` | 4 | T | bool local in `tryLowerCollectionInstanceCall` | type fact |
| `isBorrowingListInterfaceName` | 9 | T | `emitOwnedFieldDisposals`, `freeUnboundOwnedBorrowingArrayTemp`, `isUnboundOwnedBorrowingArrayCallExpr`, `lowerOwnedCollectionFieldStore` | type fact |
| `isBorrowingNodeColl` | 3 | T | local lambda in `isLiteralTreeAggregate` | type fact |
| `isBorrowingSetLiteralLocal` | 7 | O | `collectBorrowingArrayFreeEligible` | free of a literal set |
| `isBorrowingSetRecv` | 6 | T | bool local in `tryLowerCollectionInstanceCall` | type fact |
| `isBoxBorrowPinSource` | 8 | R | `armBoxBorrowPin`, `buildOrderedArgs`, `collectBoxReleaseEligible`, `rebindBoxBorrowPin` | whether an `Object` local of unknown box provenance must take a pin (a retain) |
| `isBuiltinCollectionElementBorrowCall` | 5 | R | `lowerCallDispatch` x2 | `Peek()` result is a borrow, so the chain call must not release it |
| `isCallBoundedClosureArgPosition` | 16 | K | `collectCellFreeEligible` x2, `collectClosureReleaseEligible` | re-derives the section 28.14 call-bounded shape from the AST; gates cell reclaim and closure release |
| `isCalleeParamNonEscaping` | 37 | R | `boxArgToUserCallNonEscaping`, `functionValueCalleeParamNonEscaping`, `boxedRecordArgNonEscaping`, `buildOrderedArgs`, `collectRecordCallResultReleaseEligible`, `emitChainCall`, `makeMethodThunk`, `objectFormalArgNonEscaping`, `objectFormalBorrowsFnValue` | callee-body walk: may the caller release the argument after the call |
| `isCalleeValueParamNonEscaping` | 25 | R | `collectRecordCallResultReleaseEligible`, `freshTempArgNonEscaping`, `genericValueParamNonEscaping`, `publishLocalRefParamStoreMasks`, `scanRecordFnLocalStoreAliasSafe`, `userOperatorOperandNonEscaping`, `valueArgToUserCallNonEscaping`, `valueLikeChoiceOwnerFixpoint` | same, for a by-value record or choice; published in module metadata |
| `isCalleeValueReceiverNonEscaping` | 12 | R | `collectRecordCallResultReleaseEligible`, `isCalleeValueParamNonEscaping`, `publishLocalRefParamStoreMasks`, `recordLocalStrictlyCallBounded`, `valueReceiverWalk` | same, for a value receiver; published in module metadata |
| `isClosureSlotProducer` | 10 | R | `isFreshClosureCellArg`, `lowerClosureFieldStore`, `lowerNew`, `tryLowerCollectionInstanceCall` | element slot takes over the +1 or retains |
| `isConsoleNonRetainingArg` | 16 | R | `StringEscapeWalker` x2, `BoxEscapeWalker`, `ClosureEscapeWalker` | a `Console` argument is not an escape |
| `isConsoleNonRetainingStringArg` | 2 | R | method of `StringEscapeWalker` | same |
| `isDrainedEntryOwnedProducer` | 6 | O | `lowerExprInner`, `lowerStmt` | fresh owned `DrainedEntry`; has a string-key arm that moves with step S7c |
| `isFreshBorrowingArrayMaterializerLocal` | 10 | O | `collectBorrowingArrayFreeEligible` | free of a `ToArray` / `Sorted` / `Reversed` result |
| `isFreshChoiceCaseConstruction` | 8 | R | `classifyFreshValueShapedTemp`, `isFreshRecordConstructionOfExactType` | every string payload of a case construction is +1 |
| `isFreshClosureCellArg` | 3 | R | `tryLowerLazyLinqCall` | argument is a freshly minted closure cell |
| `isFreshDictEntryCtorLocal` | 4 | R | `collectBorrowingArrayFreeEligible` x2 | string component of a constructed entry |
| `isFreshDictEntryKeyRelease` | 1 | X | none | comment fragment |
| `isFreshDictEntryKeyReleaseTerminalLocal` | 16 | R | `collectBorrowingArrayFreeEligible` x2, `lowerCallDispatch` | release of the rebuilt string key |
| `isFreshDictEntryValueReleaseTerminalLocal` | 3 | R | `collectBorrowingArrayFreeEligible` | release of the string value |
| `isFreshGroupByToArrayExpr` | 4 | O | `isFreshBorrowingArrayMaterializerLocal` x2 | free of a grouping array |
| `isFreshGroupByToArrayLocal` | 5 | O | `collectBorrowingArrayFreeEligible` | same |
| `isFreshGroupingTerminalLocal` | 6 | O | `collectBorrowingArrayFreeEligible` | free of a grouping |
| `isFreshInlineArrayLiteralFactoryCall` | 4 | R | `collectInlineArrayStringCallResultReleaseEligible` x2 | every `return` of the callee yields a fresh literal |
| `isFreshOwnedArrayMaterializerMember` | 4 | O | `isFreshBorrowingArrayMaterializerLocal`, `isFreshOwnerlessArrayMaterializerExpr` | `src/common` fact |
| `isFreshOwnedClass` | 2 | X | none | comment fragment |
| `isFreshOwnedClassArgProducer` | 6 | O | `buildOrderedArgs`, `emitChainCall` | section 28.3.11 temporary in constructor-argument position |
| `isFreshOwnedClassProducer` | 78 | O | `tryLowerCollectionInstanceCall` x5, `lowerCollectionIndexerSet` x3, `usingVarOwnsClassObjectDynamically` x3, `holeOperandIsOwnedMeet`, `unwindOwnedLocalClass`, `classifyHoleOwnedTemp`, `lowerBinary`, `lowerCallDispatch`, `lowerCoalesce`, `lowerExprInner`, the property setters | fresh owned class producer; wraps `common::isFreshOwnedClassProducer`, which sema also uses for ADMISSION |
| `isFreshOwnerlessArrayMaterializerExpr` | 20 | O | `isFreshBorrowingArrayMaterializerLocal` x2, `buildOrderedArgs`, `classifyHoleOwnedTemp`, `freeUnboundOwnedBorrowingArrayTemp`, `lowerCollectionIndexerGet`, `lowerToLazyEnumerator`, `tryLowerBuiltinClassCall` | free of an ownerless array temporary |
| `isFreshOwnerlessDict` | 1 | X | none | comment fragment |
| `isFreshOwnerlessDictMaterializerExpr` | 8 | O | `collectBorrowingArrayFreeEligible`, `freeUnboundOwnedBorrowingArrayTemp`, `lowerCollectionIndexerGet` | same, dictionary |
| `isFreshRecordConstruction` | 1 | X | none | comment fragment |
| `isFreshRecordConstructionOf` | 4 | X | none | comment fragment |
| `isFreshRecordConstructionOfExactType` | 54 | R | `isProvablyFreshRecordFactoryMethod` x3, `collectRecordCallResultReleaseEligible` x2, `lowerBinary` x2, `boxValueNeedsStringRetain`, `classifyFreshValueShapedTemp`, `emitOwnedFieldDisposals`, `freshClosureBodyInitsOwned`, `freshClosureRecordOwnsItsComponents`, `isFreshChoiceCaseConstruction`, `lowerValueSemMethodOn` | the record's components are +1 and unaliased |
| `isFreshStringMember` | 5 | R | static methods of `ValueParamEscapeWalker`, `ThisStringEscapeWalker` | member read is a fresh string |
| `isFreshTakeCurrentArrayBackedSetLocal` | 3 | O | `collectBorrowingArrayFreeEligible` | free of a `TakeCurrent()` result |
| `isFreshTakeCurrentBuiltinArrayLocal` | 10 | O | same | same |
| `isFreshTakeCurrentDictBackedLocal` | 8 | O | same | same |
| `isFreshTempStringFieldRead` | 4 | R | `isPlusOneStringProducer`, `lowerExprInner` | `<fresh class>.F` read is a +1 string |
| `isFreshValue` | 4 | O | local in `collectPlainMoveOnlyForwardSites` | move-only forwarding |
| `isMixedConditionalBorrowArm` | 3 | R | method of `FormalInvocationOnlyWalk` | one arm borrows, one mints |
| `isNonEscaping` | 23 | X | bool parameter inside `collectCellFreeEligible` | a verdict variable; dies with the cell decision (Q8) |
| `isNonEscapingCallArg` | 3 | R | method of `ParamEscapeWalker` | argument position does not escape |
| `isOrderedBorrowCallResult` | 4 | O | `materializeVtableIEnumerableToArray` | section 28.3 row 4 receiver-sourced borrow |
| `isPlusOneBoxProducer` | 15 | R | `collectBoxReleaseEligible` x3, `collectBoxCaptureLocals`, `lowerLocalDecl` | local starts with a +1 box |
| `isPlusOneClosureProducer` | 157 | R | 48 functions; the heaviest: `collectClosureReleaseEligible` x7, `lowerStmt` x5; also `lowerCaseExpr`, `lowerConditional`, `tryLowerCollectionInstanceCall`, `buildOrderedArgs`, `lowerBinary`, `lowerCallDispatch`, the closure store lowerers, the property and indexer setters, `lowerLambda`, `makeGenericMethodThunk`, `protoValueIsPlusOne`, `laneEReturnPlan`, `laneETracedLocalInit`, `emitAsyncObjectResultTake`, `tryLowerResultCombinatorCall`, `valueLikeChoiceLocalMintsClosurePayload` | expression is a +1 closure; span about 750 lines |
| `isPlusOneClosureProducerPeelingBang` | 7 | R | `lowerCallDispatch` | same, through `!` |
| `isPlusOneStringProducer` | 302 | R | 76 functions; the heaviest: `tryLowerCollectionInstanceCall` x29, `lowerStmt` x20, `lowerExprInner` x11, `lowerBinary` x9, `lowerNew` x8, `tryLowerBuiltinClassCall` x8, `lowerCollectionIndexerSet` x4 | expression is a +1 string; span about 2,650 lines |
| `isPlusOneStringProducerUnder` | 5 | R | `lowerNew` x2, `prepareCallArgProducerRelease` | same, asked under the caller's type substitution |
| `isProducer` | 29 | R | bool locals in `emitOwnFieldInitSeq`, `valueLikeChoiceLocalMintsStringPayload`, `lowerClosureRefParamStore`, `lowerClosureFieldStore`, `lowerClosureLocalReassign`, `lowerCapturedClosureLocalReassign`, `lowerBoxFieldStore`; also in `struct ClosureLocalAssignScan` | cached producer verdict at a store |
| `isProducerClosureOperand` | 7 | R | local lambda in `lowerBinary` x4 | operand of a closure comparison is +1 |
| `isProvablyFreshRecordFactory` | 1 | X | none | comment fragment |
| `isProvablyFreshRecordFactoryMethod` | 38 | R | `collectRecordCallResultReleaseEligible` x2, `boxValueNeedsStringRetain`, `classifyFreshValueShapedTemp`, `extStringRecvK8Eligible` | callee is a fresh-record factory |
| `isSequenceEqualSpanNonRetainingArg` | 3 | R | `BoxEscapeWalker` | argument is not an escape |
| `isUnboundOwnedBorrowingArrayCallExpr` | 18 | O | `buildOrderedArgs`, `freeUnboundOwnedBorrowingArrayTemp`, `lowerCollectionIndexerGet`, `lowerToLazyEnumerator`, `tryLowerBuiltinClassCall` | owned-return array temporary |

Split: R 42, O 19, T 7, K 2, X 11. Total 81.

Two remarks.

First, none of the 81 is an ADMISSION predicate in the brief's sense (the
section 28.14 call-bounded classification, K8.4 borrow-of-temporary). Admission
lives outside codegen. The same grep finds 12 identifiers in `src/common`
(`isBorrowableType`, `isBorrowBearingRecordCommon`, `isBorrowBearingRecordImpl`,
`isBorrowBearingRecordOrSpan`, `isBorrowBearingBuiltinClassHead`,
`isFreshOwnedClassProducer`, `isFreshOwnedArrayMaterializerCall`,
`isFreshOwnedArrayMaterializerMember`, `isFreshOwnedBuiltinCollectionArm`,
`isFreshBorrowingArrayMaterializerLocal`,
`isFreshOwnerlessArrayMaterializerExpr`, `isFreshOwnerlessDictMaterializer`)
and 17 in `src/sema` (`isBorrowForm`, `isFreshProducer`, `isFreshProducerCall`,
`isFreshOwnedProducerExpr`, `isHoldsBorrowsChoice`,
`isPlainInlineArrayCarryingBorrows`, `isUserBorrowFormFclTarget`,
`isBorrowableOwnedSinkType`, `isBorrowingConcrete`, `isBorrowingMutIface`,
`isBorrowBearingRecordForStaticReadonly`, and six shared with `common`). All of
those KEEP. The campaign does not touch `src/sema`, `src/ownership` or
`src/common`. The two K rows in codegen read a sema verdict; they stay as
readers.

Second, the issue's "52 admission predicates stay" (QUOTED, prototype) counted
function values only. For all three kinds the codegen stay set is 26, and 19
of those are the owned tier, a different mechanism sharing the name pattern.

### 1.5 The 11 walkers and policies

| Struct | Span (lines, upper bound) | Code consumers (by name) | Bin | Residual after retirement |
|---|---|---|---|---|
| `StringEscapeWalker` | 6,054 | `collectStringReleaseEligible` x6, `collectBorrowingArrayFreeEligible` x12, `collectInlineArrayStringCallResultReleaseEligible` x2, `collectRecordCallResultReleaseEligible`, `valueLikeChoiceOwnerFixpoint`, `stringParamReleaseEligible`, `outVarStringReleaseEligible`, `collectValueLikeChoiceFieldOwners`, `collectValueLikeChoiceClosureReleaseEligible` | R | `collectBorrowingArrayFreeEligible` is owned-tier (bin O). It keeps a slim walker until Q2 is decided |
| `ClosureEscapeWalker` | 2,774 | `collectClosureReleaseEligible` x20, `collectCellFreeEligible` x3, `collectValueLikeChoiceClosureReleaseEligible`, `collectTransparentForwardTargets`, `collectCapturedCellClosureLocals`, `closureParamReleaseEligible` | R | `collectCellFreeEligible` (capture-cell placement, Q8) |
| `ValueParamEscapeWalker` | 1,336 | `isCalleeValueParamNonEscaping`, `valueReceiverWalk`, `recordLocalStrictlyCallBounded` | R | none; its verdicts are serialised in module metadata (step S7b, Q4) |
| `FormalInvocationOnlyWalk` | 1,058 | `stmtsUseNameOnlyByInvocation`, `stmtsUseNameOnlyByInvocationOrCastCallee`, `stmtsUseEntryNameOnlyByCastCallee`, `stmtsAfterUseNameOnlyByInvocation`, `refFormalBodyKeepsNothing`, `captureClosureLocalEscapes`, `calleeBodyUsesFormalOnlyOrTakingFieldStoreImpl`, `calleeBodyUsesFormalOnlyByInvocationOrTakingCollectionStore` | R | none |
| `BoxEscapeWalker` | 1,049 | `collectBoxReleaseEligible` x3, `collectBoxCaptureLocals`, `forVarBoxEscapes`, `opaqueLocalProvablyUnwritten`, `localProvablyUnwrittenIn` | R | the two "provably unwritten" helpers are not rc decisions; they need a 30-line replacement |
| `ParamEscapeWalker` | 678 | `isCalleeParamNonEscaping`, `functionValueCalleeParamNonEscaping` | R | none |
| `ThisStringEscapeWalker` | 400 | `thisStringMayEscape` x2, `thisStringMayEscapeProperty`, `exprMentionsThis` | R | none |
| `DynFnvalUseWalk` | 317 | `collectSharedObjectAwaitReads`, `collectDynFnvalReadSides`, `objectFieldReadPinSafeIn`, `dynFnvalMintPinSafeIn` | R | none |
| `RefFormalMayWriteWalk` | 129 | `refFormalMayWrite`, `refFormalMayWriteMethod` | R | none |
| `StringSlotPolicy` | 77 | `collectStringReleaseEligible` x3 | R | dies with its walker |
| `ClosureSlotPolicy` | 63 | `collectClosureReleaseEligible` | R | dies with its walker |

Sum of spans: about 13,900 lines.

### 1.6 Machinery the three greps do not see

The ratchet as specified undercounts. A design that removed all 44 R and K
predicates and all 11 walkers but left these in place would not have fixed the
class. Each item below is MEASURED by name.

1. Eligibility sets: 26 `*Eligible_` members of `Emitter`, in two tiers.
   - 17 rc-tier sets, all retire: `stringReleaseEligible_`,
     `stringBorrowRetainEligible_`, `closureReleaseEligible_`,
     `closureBorrowRetainEligible_`, `closureOutVarReleaseEligible_`,
     `boxReleaseEligible_`, `recordCallResultReleaseEligible_`,
     `recordClosureReleaseEligible_`, `classCallResultWithRecordFieldEligible_`,
     `objectStringReleaseEligible_`, `valueLikeChoiceStrReleaseEligible_`,
     `valueLikeChoiceClosureReleaseEligible_`,
     `valueLikeChoiceCallResultReleaseEligible_`,
     `inlineArrayStringCallResultReleaseEligible_`,
     `dictEntryKeyReleaseEligible_`, `dictEntryValueReleaseEligible_`,
     `dictEntryKeyReassignReleaseEligible_`.
   - 9 owned-tier or capture-cell sets, all stay: `cellFreeEligible_`,
     `borrowingArrayFreeEligible_`, `dictLiteralFreeEligible_`,
     `setLiteralFreeEligible_`, `groupingFreeEligible_`,
     `groupByToArrayFreeEligible_`, `takeCurrentDictFreeEligible_`,
     `dictMaterializerFreeEligible_`, `literalTreeAggregateEligible_`.
   So a counter of these sets has a floor of 9, not 0. (The reviewer puts
   `classCallResultWithRecordFieldEligible_` on the stay side, "arguably";
   it suppresses a string release, so I count it as rc. Floor 10 if not.)
   Companions outside the name pattern: `stringBorrowAll_`,
   `closureBorrowAll_`, `stringLocalCandidates_`, `closureAliasOwned_`,
   `closureEscapingScopeEndRelease_`.
2. A function-token gate on each set (`stringReleaseEligibleFn_`,
   `closureReleaseEligibleFn_`, `boxCaptureLocalsFn_`, `cellFreeEligibleFn_`).
   A body the collector did not walk gets no releases at all. The comment on
   `armStringLocalRefcount` names three such bodies that still leak: a
   destructor body, an expression-bodied lambda, and a `finally` replayed by an
   iterator's `Dispose`.
3. Producer predicates the name pattern misses: `isUserMethodClosureReturnCall`,
   `isLambdaClosureReturnCall`, `isAwaitedClosureReturnCall`,
   `isChainClosureReturnCall`, `isUserMethodStringReturnCall`,
   `exprMintsClosureCell`, `protoValueIsPlusOne`,
   `returnedStringLocalOwnsPlusOne`, `returnedClosureLocalOwnsPlusOne`,
   `boxValueNeedsStringRetain`, `valueLikeChoiceLocalMintsStringPayload`,
   `valueLikeChoiceLocalMintsClosurePayload`,
   `freshClosureRecordOwnsItsComponents`, `freshClosureBodyInitsOwned`,
   `classifyFreshValueShapedTemp`, `genericMethodReturnsRuntimeManagedString`,
   and the bare-`T` mint rules `isTypeParamReturnCall` (#9112) and
   `mintedBareTypeParamResult` (#9007).
4. Call-argument verdict helpers: `boxArgToUserCallNonEscaping`,
   `functionValueCalleeParamNonEscaping`, `boxedRecordArgNonEscaping`,
   `objectFormalArgNonEscaping`, `objectFormalBorrowsFnValue`,
   `freshTempArgNonEscaping`, `genericValueParamNonEscaping`,
   `valueArgToUserCallNonEscaping`, `userOperatorOperandNonEscaping`,
   `recordLocalStrictlyCallBounded`, `scanRecordFnLocalStoreAliasSafe`,
   `thisStringMayEscape`, `closureParamReleaseEligible`,
   `stringParamReleaseEligible`, `outVarStringReleaseEligible`.
5. Parallel ad-hoc temporary queues, each with its own register and flush:
   `protoFnTemps_`, `protoLooseTemps_`, `protoTempVals_`, `ffiExprTemps_`,
   `awaitedTaskTemps_`, `k8RecvTemps_`, `k8ExtStringRecvCalls_`,
   `condBoundaryTemps_`, `freshVtablelessBuiltinRoots_`, `freshSbRoots_`. There
   are 33 `register*Temp*` / `flush*` / `defer*ToK8` / `dispose*Temp` helpers.
   The first three are rc temporaries (this campaign). The rest are owned-tier
   (Q2).
6. Lane G's flip machinery: `protoUniformFn`, `protoRawPreds_`, `ProtoRaw`,
   `protoKill`, `ProtoStmtGuard`, `protoDeferFnTemp`, `protoFlushFnTemps`,
   `protoFlushLooseTemps`, `protoStealTemp`, `takeFnValue`, `protoSlotAdopt`,
   `protoRecordAdopt`, `protoAdoptFnCell`, `protoRefParamFnStore`,
   `protoOwnedFnDecls_`, `isOwnedFnLocalRead`, `fnLocalReleasedBeforeTheFlip`,
   `fnJoinArms`, `fnJoinKeepsItsValue`, `freshFnJoin_`,
   `keepFnValueAtObjectSlot`, `keepFnValueAtObjectFormal`,
   `keepFnValueAtObjectScan`, `keepFnValueAtObjectReturn`, `laneEReturnPlan`,
   `laneEEmitReturnTake`, `laneETakeCallResult`, `laneETracedLocalInit`.
7. Per-sink pairing protocols for function values: `FnSlotSink` and its four
   classifiers (`isFnSlotSinkPaired`, `fnSlotSinkStoreRelievesSource`,
   `isFnSlotSinkPairedByStamp`, `fnSlotSinkPairedAtReturn`), and
   `confirmFnSlotReadTaken`.
8. Runtime protocol surface: 72 distinct retain / release / fnval / tracked /
   adopt / pair symbols referenced by codegen. Beyond the six plain ones:
   `bz_seq_fnval_{pair,adopt,relieved,let_go,drop_out,pin,unpin,move_out}`,
   `bz_dict_fnval_{take,release,drop,relieved}`, `bz_dict_objfn_*`,
   `bz_llist_{fnval,objfn}_*`, `bz_objfn_scan_keep_{take,end}`, the `_tracked`
   read twins, `bz_obj_fnval_{retain,release}`, `bz_cell_release_closure`,
   `bz_task_fnval_result_release*`, and `bz_string_retain_unless_dead` with its
   tombstone table.
9. Module metadata: `valueParamNonEscapeMask`, `receiverNonEscaping`,
   `refParamStoreMask` in `ModuleMetadata`, written by
   `publishLocalRefParamStoreMasks` and read through `RefParamStoreSummary`.
   Escape verdicts are part of the artifact format.
10. Aggregate component helpers. Nine `Emitter` members:
    `emitRecordStringFieldReleases`, `emitRecordClosureFieldRetains`,
    `emitRecordClosureFieldReleases`, `emitChoiceStringFieldRetains`,
    `emitChoiceStringFieldReleases`, `emitInlineArrayStringRetains`,
    `emitInlineArrayStringReleases`,
    `emitValueLikeChoiceActiveCaseStrRelease`,
    `emitValueLikeChoiceActiveCaseClosureRelease`; and six `_impl` functions:
    `emitRecordStringFieldRetains_impl` (9 call sites: element stores, closure
    environment copies, the dictionary arm, nested records),
    `emitRecordStringFieldReleases_impl`, `emitChoiceStringFieldRetains_impl`,
    `emitChoiceStringFieldReleases_impl`, `emitInlineArrayStringRetains_impl`,
    `emitInlineArrayStringReleases_impl`. A record's string fields ARE retained
    when the record is copied into an element, an environment or a dictionary;
    they are bit-copied with no reference for a plain local copy and a
    by-value argument. The copy rule differs by POSITION. (Revision 1 said it
    differs by leaf kind and that no string retain helper exists. Wrong.)
11. Frame holds of deferred-activation bodies (2.5 rule P3). An async method
    and an iterator run after their call returned, so the frame takes its own
    reference on a managed parameter: `calleeFrameHoldsClosureParam`,
    `emitAsyncStringParamRelease`, `emitAsyncClosureParamRelease`, the
    iterator frame hold of #2609, and `emitTypeParamClosureCtorArgReleases`.
    This behaviour STAYS. It is re-expressed through the API, not removed.

Recommendation for the ratchet lane (also Q5): keep the three owner-defined
greps and add four counters. Say per counter what is stripped, because the
choice changes the number:

| Counter | Strip | Base | Floor |
|---|---|---|---|
| predicates (owner grep) | comments and string literals | 81 | 37 (26 keep + 11 artefacts) |
| walkers (owner grep) | comments and string literals | 11 | 2 slim residuals |
| raw sites (owner grep) | comments ONLY; never string literals | 37 | about 6 (the wrappers' own `declareC`) |
| wrapper call sites | comments and string literals | 547 | about 30 |
| `Disposal` rc registrations (17 flags) | comments and string literals | 86 | one "release by plan" flag |
| `*Eligible_` sets | comments and string literals | 26 | 9 |
| `LegacyOwnership` guards | comments and string literals | 0 before P0.4 | 0 after B3 |

Raw sites with string literals stripped is 0 on the base, so that variant
measures nothing. Unstripped it is 427, and then deleting a comment moves it.

### 1.7 Retire / keep totals

Predicates: 44 retire (42 R, and 2 K whose residual consumer is the
capture-cell analysis), 26 keep (19 owned tier, 7 type facts), 11 are not
predicates. Walkers: 11 retire in their rc role, 3 leave a residual consumer.
Sets: 17 retire, 9 stay. Of the unlisted machinery (1.6), items 1 to 8 and 10
retire, item 9 becomes dead fields (Q4), item 11 and the owned-tier queues of
item 5 stay.

## 2. The API (DESIGN)

Everything in this section is a proposal. The sketches follow the surrounding
C++ (camelCase members of `Emitter`, trailing underscore on fields).

### 2.1 What is taken from prior art, in this note's own words

From Swift's SILGen (`ManagedValue` and its cleanup stack), three ideas:

- A lowered value travels with the handle of the cleanup that will destroy it.
  A value with a live cleanup is owned. A value without one is borrowed.
- Consuming a value is one operation, "forward": it switches the cleanup off
  and hands the reference to the consumer. Nothing else can transfer
  ownership. SILGen also asserts when a dead cleanup is forwarded again;
  2.4 adds the same emission-time check, because without it "cannot be done
  twice" is a hope and not a property.
- Cleanups live on a stack of scopes. Leaving a scope by any edge emits the
  cleanups of that scope. A full expression is a scope.

Not taken, and not assumed to apply: SIL's ownership verifier, formal accesses
and exclusivity, the SIL-level ARC optimiser, and Swift's convention details
(for example guaranteed `self`). Bezel has no IR between the AST and LLVM, so
there is nowhere to run such a verifier; section 7 replaces it with a
generated runtime oracle.

From Rust's MIR drop elaboration, one idea:

- Emit the drop unconditionally at scope end and decide later whether the
  place still holds a value. Rust decides with dataflow and falls back to a
  run-time drop flag when the answer depends on the path.

Here the drop flag is the slot itself: a cleanup slot is null when it holds
nothing, and all three release functions return at once on null (MEASURED:
`bz_string_release`, `bz_closure_release`, `bz_box_release`). Moving out of a
slot is a store of null. Not taken: MIR borrow checking, and
landing-pad cleanup blocks. Bezel codegen does not use landing pads; it checks
an in-flight exception slot after each call and branches to `unwindBB()`,
where `emitUnwindDisposals` runs `disposeStack_` inline.

Lane G already implements the null-slot scheme for function values
(`protoDeferFnTemp` registers a `Disposal` with `closureRelease` and
`nullSlotAfterRelease`; `protoStealTemp` stores null). The API below is that
mechanism with a type.

### 2.2 The value

```cpp
// The kind of runtime-managed reference a value carries (spec 28.9).
enum class RcKind : std::uint8_t {
    None,        // not runtime-managed: ints, class references, Type, ...
    String,      // bz_string*
    Closure,     // function value
    Box,         // boxed value type (spec 8.6)
    ObjectView,  // static type Object / interface: referent decided at run time
    Aggregate,   // record / choice / inline array with managed components
};

enum class Ownership : std::uint8_t {
    Trivial,     // RcKind::None, or a constant (null, a string literal)
    Borrowed,    // +0: somebody else keeps it alive until the K8 boundary
    Owned,       // +1: this value has a cleanup that will release it
};

// A position on the cleanup stack. Stable across pushes; checked on use.
struct CleanupHandle {
    std::uint32_t scope = ~0u;    // index into disposeStack_
    std::uint32_t index = ~0u;    // index into that scope's vector
    std::uint32_t id = 0;         // key of its emission-time state (2.4)
    llvm::AllocaInst* slot = nullptr;   // the cleanup's slot (null = inactive)
    bool valid() const { return slot != nullptr; }
};

class ManagedValue {
    llvm::Value* v_ = nullptr;
    RcKind kind_ = RcKind::None;
    Ownership own_ = Ownership::Trivial;
    const sema::Symbol* slotRoot_ = nullptr;  // Borrowed from this stable
                                  // local's slot (2.5 rule P1); null otherwise
    CleanupHandle cleanup_;       // valid iff own_ == Owned
public:
    static ManagedValue trivial(llvm::Value* v);
    static ManagedValue borrowed(llvm::Value* v, RcKind k,
                                 const sema::Symbol* slotRoot = nullptr);
    static ManagedValue owned(llvm::Value* v, RcKind k, CleanupHandle h);
    llvm::Value* value() const { return v_; }   // a +0 view; never transfers
    RcKind kind() const { return kind_; }
    bool isOwned() const { return own_ == Ownership::Owned; }
    bool isBorrowed() const { return own_ == Ownership::Borrowed; }
    const CleanupHandle& cleanup() const { return cleanup_; }
};
```

`ManagedValue` is a cheap, copyable value type. A copy does not duplicate the
reference: two copies name the same cleanup. Forwarding is therefore checked,
not trusted (2.4, "forward at most once"): the second `forward` of the same
Owned value is a compiler internal error at emission time, in every build
type, and never a silent double release in the generated program.

### 2.3 How lowering functions return it

Target state: every value-returning lowering function returns `ManagedValue`.

```cpp
ManagedValue lowerManaged(const ast::Expr& e);      // the new entry point
llvm::Value* lowerExpr(const ast::Expr& e);         // legacy entry, see section 3
```

A producer states ownership where it creates the value, and nowhere else:

```cpp
// "I just received a +1 from the runtime or from a callee."
// Parks v in a cleanup slot, pushes the cleanup, returns Owned.
ManagedValue emitOwnedRValue(llvm::Value* v, RcKind k);

// "This is a view of something that outlives the full expression."
ManagedValue emitBorrowedRValue(llvm::Value* v, RcKind k,
                                const sema::Symbol* slotRoot = nullptr);
```

Examples of what each producer family declares (the complete table is the
job of step P0.4's census):

| Producer | Declares |
|---|---|
| string literal, `null` | Trivial (the literal has a sentinel count; retain and release are no-ops on it) |
| concatenation, interpolation, `ToString()`, slice, any runtime call that allocates | Owned |
| lambda literal, method reference, thunk | Owned |
| `boxValue` / `boxForTarget` | Owned |
| user call with a managed return type | Owned (returns are +1) |
| read of a by-value parameter the body never assigns, captures or passes by `ref` / `out` | Borrowed (the caller guarantees it) |
| read of a local, or of any other by-value parameter (it is promoted to a +1 slot at entry) | Borrowed with `slotRoot` set if the local is STABLE over the enclosing full expression; otherwise Owned: retain on load (2.5 rule P1) |
| read of a managed component of an aggregate local (`r.S`, `r.Inner.F`) | the same test, applied to the root local `r` |
| field / element / static / capture-cell read, read of a captured local, read through a `ref` parameter | Owned: retain on load (2.5 rule P2, Q1) |
| `Peek()`-style element read | same rule as any element read |
| conditional / `case` / `??` / `?.` | the join rule below |
| `await` of a task with a managed result | Owned |
| record / choice construction | Owned `Aggregate`: each component was forwarded into it |
| `x!`, parentheses, a no-op conversion | whatever the operand declared (transparent) |

The join rule. Each arm is lowered to a `ManagedValue` inside its own block.

- If every arm is Trivial or Borrowed, the join is Borrowed. No retain. Each
  Borrowed arm passed 2.5's test on its own root, so the join needs no test of
  its own. Its `slotRoot` is the arms' common root, or null when they differ
  (a null root only disables the move-out-of-slot peephole of rule P4).
- Otherwise every arm is forwarded in its own block (a Borrowed arm is
  retained there, an Owned arm has its cleanup switched off there), the phi
  merges the +1 pointers, and ONE cleanup is pushed for the phi after the
  join. This is what `fnJoinArms` and `freshFnJoin_` do for function values
  today.

### 2.4 The cleanup stack

Reuse `disposeStack_` and `Disposal`. Do not build a second stack: every exit
edge already walks this one (`emitDisposals`, `emitAllDisposals`,
`emitDisposalsInRange`, `emitUnwindDisposals`, `emitUnwindDisposalsInRange`).

```cpp
// The one allocator of cleanup slots. Returns an entry-block alloca that is
// null on function entry. In a state-machine frame (smStateStruct_) it also
// registers the slot for promotion into the frame, so no site does that by
// hand. In a context with no scope it opens the function-root scope first.
llvm::AllocaInst* allocCleanupSlot(RcKind k);

// Push: park v in a fresh slot and register its release in the innermost
// full-expression scope (or in `scope` when given).
CleanupHandle pushCleanup(llvm::Value* v, RcKind k, const sema::TypeRef* ty = nullptr);

// Forward on consume: switch the cleanup off (store null into its slot).
// Internal error if h's emission-time state is not Active.
void deactivateCleanup(const CleanupHandle& h);

// Emission-time state of each cleanup, keyed by CleanupHandle::id.
enum class CleanupState : std::uint8_t { Active, Forwarded };
// RAII around each conditionally evaluated region (an arm of a conditional,
// a `case` arm, the right side of `??` / `and` / `or`, a `?.` tail). On exit
// the states of the cleanups that existed at entry are merged: Forwarded on
// any path means Forwarded after the region.
struct CleanupBranchScope { explicit CleanupBranchScope(Emitter&); ~CleanupBranchScope(); };

// Run: emit the releases of scopes [depth, top] for one edge.
enum class CleanupEdge { Normal, Jump, Return, Unwind, FrameTeardown };
void emitCleanupsTo(std::size_t depth, CleanupEdge edge);

// RAII: one full expression (spec K8). Replaces ProtoStmtGuard and the
// fullExprDepth_ bookkeeping in lowerExpr. Its destructor emits the cleanups
// pushed since construction on the normal edge; the unwind edge sees them
// because they are ordinary entries of disposeStack_.
struct FullExprScope {
    // `root` is the AST of the full expression. The constructor scans it once
    // for the locals named by a `ref` / `out` argument at any depth (2.5 P1).
    FullExprScope(Emitter& e, const ast::Node& root);
    ~FullExprScope();
    // K8.3 and K8.5: a `case` scrutinee and a binding atom keep their
    // temporaries for the whole construct. They open this scope around the
    // construct instead of around the operand.
};
```

Scope kinds and what ends them:

| Scope | Opened by | Normal end | Other edges |
|---|---|---|---|
| Function root | body emitters (`emitFunctionBody`, `emitConstructorBody`, `emitStaticConstructorBody`, `emitDisposerCore`, accessor emitters, `lowerLambda`, the async and iterator emitters) | implicit return | `return`, unwind |
| Block | `lowerStmt` block arms, loop bodies | block end | `break`, `continue`, `return`, unwind |
| Full expression (K8.1) | `FullExprScope` at the K8 positions: initialisers, assignment right-hand sides, expression statements, each evaluation of a condition or guard (K8.2), `for` sources, `return` / `throw` / `yield return` operands, `case` scrutinees (K8.3), binding atoms (K8.5), constructor chaining clauses | end of the full expression | unwind |
| Inlined body | `inlineCtorBody`, `emitInlineGenericMethod` | end of the inlined body | the inlined `return` runs cleanups down to THIS scope only, then the caller continues |
| State-machine frame | `emitAsyncMethod`, `emitAsyncLambda`, `emitIteratorMethod`, `emitAsyncIteratorMethod` | final state | suspension: nothing runs, the slots are frame fields; teardown at a non-final state: see section 5 |

Invariants of an rc cleanup (they hold from step P0.1 on, for every cleanup
pushed through `pushCleanup`):

1. Release-and-null. A cleanup's emitted code is: load the slot, release the
   value, store null into the slot. Always, on every edge. Today that is the
   opt-in flag `Disposal::nullSlotAfterRelease`; here it is not an option.
   Three shapes double-release without it: a join arm's slot that the other
   arm never stored still holds the previous loop iteration's pointer; a
   temporary released at its K8 end is released again by the frame-teardown
   sweep of section 5; a `while` condition or guard is re-entered on every
   iteration (K8.2).
2. A slot is null whenever control enters the scope that owns it (null at
   function entry or frame creation, and null again after every exit by 1).
3. No edge-specific flag. `unwindOnly`, `releaseOnUnwindOnly` and
   `closureReleaseSkipOnUnwind` are forbidden on a cleanup pushed through
   `pushCleanup`. They survive only on legacy registrations, until the step
   that migrates each one.
4. Forward at most once. `forward` of an Owned value requires state Active and
   sets it to Forwarded. `borrow` of a Forwarded value is also an error. The
   slot's run-time null store makes a forward on one path of a branch safe in
   the generated code; `CleanupBranchScope` makes the emission-time state
   agree with it after the merge. A Borrowed value may be forwarded any
   number of times (each forward is a retain).

### 2.5 The consumer operations, the position convention, and when a read may be Borrowed

```cpp
// Use at +0. Valid until the enclosing full expression ends.
llvm::Value* borrow(const ManagedValue& mv);

// Take a +1. Owned: assert Active, switch its cleanup off. Borrowed: retain.
llvm::Value* forward(const ManagedValue& mv);           // was takeFnValue

// A +1 that leaves mv usable: forward when `mayMove`, else a retain.
llvm::Value* forwardOrCopy(const ManagedValue& mv, bool mayMove);

// Initialise or assign a slot this frame can address. The slot holds +1 after.
enum class SlotWrite { Init, Assign };
void retainForSlot(llvm::Value* slotAddr, const ManagedValue& mv, SlotWrite w,
                   const sema::TypeRef* slotTy);
//   Init:   store(forward(mv), slot)
//   Assign: old = load(slot); store(forward(mv), slot); releaseValue(old)
//   (forward before release, so `s := s` and `x.f := x.f` are safe)

// Pass a value to a runtime helper that stores it in a container (the helper
// takes a container and an index or key, not a slot address, and releases the
// displaced element itself). The contract decides who retains (rule P5).
enum class HelperContract { RetainsOnStore, ConsumesAlways };
llvm::Value* passToStoringHelper(const ManagedValue& mv, HelperContract c);
//   RetainsOnStore: returns borrow(mv); the helper retains when it stores.
//   ConsumesAlways: returns forward(mv); the helper owns it on every exit.

// Give up what a slot holds and null it.
void releaseSlot(llvm::Value* slotAddr, RcKind k, const sema::TypeRef* slotTy);

// Low level; the only callers are the operations above and emitCleanupsTo.
void emitRetainValue(llvm::Value* v, RcKind k, const sema::TypeRef* ty);
void emitReleaseValue(llvm::Value* v, RcKind k, const sema::TypeRef* ty);
```

`emitRetainValue` / `emitReleaseValue` dispatch on the kind: `String`,
`Closure`, `Box` call today's wrappers; `ObjectView` calls the run-time
discriminator that `emitObjectSlotBoxOp` and `emitObjectSlotDisposal` already
use (it tells null, a string, a function value, a tagged built-in, a class
instance and a box apart; a class instance is left alone); `Aggregate` walks
the type's component plan (2.7).

The convention, by position:

| Position | Holds | Who retains | Who releases |
|---|---|---|---|
| Local, field, static, array / collection element, dictionary key and value, capture cell, record component held in a slot, choice payload, task result, `Object` slot whose referent is runtime-managed | +1 | the store (`retainForSlot`, or the storing helper) | the overwrite, or the holder's disposal / scope end (`releaseSlot`) |
| `ref` / `out` argument | the caller's slot; +1 before and after | the callee's store into it | the callee's store releases the displaced value |
| By-value parameter of a body that runs to completion inside the call | +0, guaranteed by the caller for the whole call | nobody | nobody; a callee that STORES it calls `retainForSlot`, which retains |
| By-value parameter (and a value receiver with managed leaves) of a deferred-activation body: async method, async lambda, iterator, async iterator | a frame slot at +1 | frame construction (`retainForSlot`, `Init`) | the frame's final state or its teardown |
| Receiver (`this`) of a value kind, ordinary body | +0, same rule as a parameter | nobody | nobody |
| Return value | +1 | the callee's `return` (rule P4) | the caller's cleanup |
| Temporary | +1 with a full-expression cleanup | its producer | the K8 boundary, unless forwarded |

When a read may be Borrowed. Revision 1 said a plain local can be overwritten
inside a full expression "in exactly one way: the same call passes it by `ref`
or `out`". That is false. MEASURED on build `15b662259` (the reviewer's
probes, re-run by me into `probes/out-rev/`; 200 iterations, ASan):

| Probe | Shape | Today |
|---|---|---|
| `h2_nested_out_overwrites_borrowed_local` | `Use(s, Fill(out s, i))`: the `out` is in a nested call in a later argument | heap-use-after-free |
| `h6_nested_ref_overwrites_borrowed_local` | `Use(s, Bump(ref s, i))` | heap-use-after-free |
| `h7_fn_nested_out_overwrites_borrowed_local` | function-value twin: lane G's scheme has the hole | heap-use-after-free |
| `h10_await_captured_local_written` | `Use(s, await w())`, `w` an async lambda assigning the captured `s` | heap-use-after-free |
| `h1_captured_local_written_by_callee` | `Use(s, lambda() => do s := ...; end)`, `Use` invokes it, then reads `a` | clean (out 5690); revision 1's rule would have made it a UAF |
| `h5_field_read_then_callee_overwrites` | `Use(h.S, h.Reset(i))` (#9820) | heap-use-after-free |
| `h9_compare_operand_field_overwritten` | `if h.S = h.Next(i)`, `Next` overwrites `h.S` | heap-use-after-free |
| `h8_fn_field_callee_arg_overwrites` | `h.F(h.Reset(i))`, `Reset` overwrites `h.F` | clean (out 20300): today's code retains the callee |
| `h12_fn_field_self_overwrite` (mine) | `h.F(h, i)`; the running closure overwrites `h.F`, then reads its own capture | clean (out 25590): the callee is kept alive across its own call |
| `h13_str_field_read_no_sibling_call` (mine) | `Use(h.S, i)` and `if h.S = "zz"`: no sibling runs user code | clean (control); only the comparison row is a peephole shape |
| `h14_callee_overwrites_borrowed_field_arg` (review round 2) | `h.UseAndReset(h.S, i)`; the callee assigns `S`, then reads its parameter `a` | clean (out 25590; re-run by me): today's code retains the argument. A no-retain read here would be a use-after-free |

The rules (DESIGN). The producer of the read applies them; no consumer does.

- P1, stable locals. A read of a local (or of a managed component of an
  aggregate local, tested on the root local) is Borrowed only if the local is
  a STABLE LOCAL over the region of the enclosing full expression. The term
  is the spec's (section 7.4 *Stable locals*, v0.361: "not mutably captured
  ..., is not named by a `ref` or `out` argument in the region, and is not a
  parameter that binds the caller's storage"), applied here with two choices:
  (a) the local is not captured by ANY closure (a captured local lives in a
  cell, and its read is a capture-cell read, in the declaring body too);
  (b) no `ref` or `out` argument naming the local, or naming the aggregate
  whose component is read, appears ANYWHERE in the full expression, nested
  calls included. Otherwise the read is Owned: one retain, released at the K8
  boundary. (a) is a per-local fact the capture analysis already has. (b) is
  one scan of the full expression's AST by `FullExprScope`. Neither looks at
  a callee body, so `RefFormalMayWriteWalk`, `refFormalMayWrite` and
  `refFormalMayWriteMethod` are still retired. P1 closes h2, h6, h7 and h10
  and keeps h1 clean.
- P2, heap reads. A read from memory that other code can reach (a field, an
  element, a static, a capture cell, anything through a `ref` parameter) is
  Owned: retain on load. h5 and h9 are use-after-frees today that only this
  rule closes; they are the evidence for Q1. One peephole is allowed, and it
  IS an analysis, not "local, no analysis" as revision 1 said. The read may
  be Borrowed only when BOTH hold, within the one full expression:
  (a) every use of the loaded value is a listed non-storing runtime
  primitive: a comparison with no user operator, `Length`, concatenation, a
  `Console` write. The value is NEVER passed to user code: not as an argument
  or receiver of a user method, not to a property or indexer setter, not to a
  closure, not by `ref` / `out`, not stored;
  (b) nothing evaluated between the load and the last such use can run user
  code or store: no call other than a listed primitive, no `await`, no
  closure invocation, no user operator, property or indexer.
  (b) alone was revision 2's wording and it is not enough. A parameter is
  "+0, guaranteed by the caller for the whole call", and the callee is user
  code that runs while that +0 value is live: `h14` (`h.UseAndReset(h.S, i)`)
  has no sibling that runs code, the callee overwrites `S` and then reads its
  argument, and it is correct today only because the read retains. It is
  `h12`'s reasoning in the argument position. So of `h13`'s two rows the
  peephole admits `if h.S = "zz"` and does NOT admit `Use(h.S, i)`. Two
  shapes revision 1 listed are withdrawn: "an operand of a comparison" as
  such (h9 fails (b)), and "the callee of a direct call": a sibling test is
  necessary (h8) and NOT sufficient, because the invoked body can overwrite
  the slot it was loaded from (h12), so a function value loaded from a heap
  slot and then invoked stays Owned for the whole call. The peephole is an
  optimisation with a safe default: switched off, every heap read is Owned
  and correct.
- P3, deferred activation. "+0 guaranteed by the caller for the whole call"
  does not hold for a body that runs after the call returned. An async method
  returns at its first suspension; an iterator body runs after the call. The
  caller's K8 boundary releases a temporary argument while the frame still
  reads it. So a state-machine frame stores every managed parameter, and a
  value receiver with managed leaves: `retainForSlot` at frame construction,
  release at the final state or at teardown. Today this is done per kind
  (1.6 item 11), and `h3_iterator_param_temp_arg` and
  `h4_async_param_temp_arg` are clean because of it (re-run: out 11670 and
  3690, clean). The migration must carry those holds over, not delete them.
- P4, `return local`. The return operand is forwarded into the return slot.
  For a local, that is a MOVE out of its slot (store null, no retain) only
  when `slotRoot` is that local, the local is not captured, and the `return`
  crosses no `finally`. Otherwise it is a copy (retain), and the local's own
  cleanup releases the slot later. `c3_return_local_finally_reads_it` (`try
  return s; finally Total := Total + s.Length;`, and the variant whose
  `finally` calls a closure over `s`) is correct today (7380 7380, clean); a
  move would make the `finally` read null. A parameter is never moved: it is
  +0, so returning it is a retain.
- P5, consuming runtime helpers. A container store is a runtime call that can
  throw after it took the value (`Dictionary.Add` with a duplicate key, a
  bounds-checked element store). The default contract is `RetainsOnStore`:
  the helper receives +0 and retains when it stores, exactly like a user
  callee. On its throw path there is nothing to undo; the caller's cleanup is
  still active and the unwind releases it. `ConsumesAlways` (+1 in, no retain)
  is allowed only for a helper with no throw path after it took the value, or
  one whose throw path releases it; each such helper is listed in one table
  that step P0.5 checks by probe. MEASURED today:
  `c1d_dict_add_dup_throws_local_nocatchread` (a string local added under a
  duplicate key, caught) leaks 400 allocations over 200 throws; the function
  twin `c1c` is clean. The default is agreed (Q12).

P1 and the peephole of P2 are the only places where this design still looks
at the shape of code. Both are bounded by one full expression, both are
conservative (the fallback is one retain), and neither can make a release
disappear: a wrong answer in the conservative direction costs a pair.

### 2.6 Generic bare `T` at a runtime-managed type

Revision 1 said "generics are monomorphised", so `rcKindOf(T)` is always a
concrete kind. That is true of most paths and false of one (MEASURED by
reading and by probe):

- Non-virtual calls route to a specialisation (`buildSpecializedMethodFn`) or
  inline the body under the substitution (`emitInlineGenericMethod`).
- A VIRTUAL call on an instance of a generic class goes through
  `emitVirtualGenericDispatch` (monomorphised per class and type argument,
  selected by the receiver's run-time descriptor) only when the call site
  finds something to specialise: a method-level type parameter, a signature
  that changes under the substitution, or a layout that differs
  (`instanceLayoutDiffersFromErasedTemplate`). Otherwise, and whenever
  `emitVirtualGenericDispatch` returns null ("rather than guessing"), the
  call "falls through to exactly today's path": the vtable slot, which holds
  the erased TEMPLATE body `bz$<Class>$<Method>`, compiled with `T` at its
  placeholder layout. The comment on `emittingGenericTemplateBody_` says the
  template "is never the call target". On this path it is.
- Probe `g1g_generic_virtual_local_arg`: `Picker<string>` (no `T`-typed
  field, so the layout test says "identical") with a block-bodied
  `public virtual method Pick(a: T, b: T, c: bool): T`, called with a heap
  string: SEGV on an address that looks like a pointer truncated to 32 bits
  (re-run by me; `g1i` likewise). The non-virtual twin `g1e` and the
  literal-argument twin `g1f` are clean. Filed by the coordinator as #10763.
- A METHOD REFERENCE to the same virtual generic method is a second live
  entry into the erased template. Probe `g3_generic_virtual_methodref`
  (review round 2): `var f := p.Pick; f(x, "zz", c)` at `Picker<string>`
  gets the same SEGV on a truncated-pointer address (re-run by me). The
  non-virtual method-reference twin `g3b` is clean (1245), and interface
  dispatch (`g2_generic_iface_dispatch`, `IPick<string>` over
  `Picker<string>`) is clean (1245). The reviewer places the entry in the
  thunk built over the vtable slot (`makeMethodThunk` /
  `makeGenericMethodThunk`); I re-ran the probes and did not re-read the
  thunk body. `g3` belongs on #10763 with `g1g`.

So the design states a precondition instead of assuming it: EVERY LIVE BODY
OF A GENERIC IS A SPECIALISATION WITH A KNOWN SUBSTITUTION. The erased
template `bz$<Class>$<Method>` may be the target of a call or of a thunk
only at a substitution where every type argument has the placeholder's
storage type AND `rcKindOf` of `None` (for example `T = int`). At any other
substitution every entry (a direct virtual call, a method-reference thunk,
and whatever else P0.5 table 4 finds) dispatches to a specialisation.

The enforcement is a mechanism that outlives step G1, so that a later lane
cannot bring a fall-through back silently: an EMISSION-TIME INTERNAL ERROR,
in every build type, whenever a call or a thunk is emitted with the erased
template as its target at a substitution whose storage type or `rcKindOf`
differs from the placeholder's. For a legal program that error is a compiler
defect, never a verdict on the program: these programs are legal, they
compile today (and crash), and the end state is that they compile and run.
Revision 2 offered "the call site must fail to compile" as an alternative to
dispatching; that is withdrawn as a design option, because it would be a new
rejection of legal programs. If the internal error lands before the dispatch
does (with #10763's narrow fix, say), it is an INTERIM state tracked by
#10763: better than a SEGV, and still a defect until G1 makes it
unreachable. Step P0.5 audits the entries and step G1 does the dispatch and
installs the check. Until G1, the virtual generic path is a named producer
and consumer site whose `T`-typed values are outside the model. Q14.

Given the precondition, inside a specialisation the substitution is known and
`rcKindOf(T)` is a concrete kind.

```cpp
// The ONE classifier of "what does a value of this type carry". Reads the
// type under the ACTIVE substitution of the body being emitted.
RcKind rcKindOf(const sema::TypeRef* ty);
```

Rules:

- A `T`-typed expression is lowered by the same producers as any other and
  gets its kind from `rcKindOf` of its substituted type. In the dead template
  body (`emittingGenericTemplateBody_`) the kind is `None`.
- A `T`-typed slot (a field of `Cell<T>`, a local, an element) holds +1 at a
  managed substitution, like every slot.
- A method returning bare `T` returns +1 at a managed substitution. This is
  the uniform return rule. Spec section 28.3 *Bare-type-parameter returns*
  (v0.361) constrains class and interface substitutions; of the rest it says
  "at value/runtime-managed substitutions no borrow ... any other value
  carries no constraint", and section 28.9 leaves the mechanism to the
  implementation. The owner agreed (Q9). Today a method declared `: T`
  mints nothing and a lambda's body does (`isTypeParamReturnCall`,
  `mintedBareTypeParamResult`): two rules for one position. Steps G1 and G2
  replace both with the return rule.
- The predicate today is sometimes asked in the wrong substitution
  (`isPlusOneStringProducerUnder` exists because an argument is spelled in the
  caller's type parameters while the active map is the callee's). That class
  disappears: the argument's producer ran under the caller's map and already
  returned its ownership; the call site never re-asks.

MEASURED today (probes `t01_generic_bareT_string`, `t02_generic_bareT_fn`): a
`Cell<T>` field, a `Pick<T>` join and a setter in a 200-iteration loop leak
398 allocations at `T = string` (the reviewer's run: 400) and 300 at a
function type; output correct. Related: #4980 (OPEN), #9239.

### 2.7 Aggregates: records, choices, inline arrays

A record with a `string` or function-typed component is a value type. It has
no allocation and no count of its own, but it carries counted references.
Today its copy is a bit copy and each consumer decides which copy "owns" the
components (`collectRecordCallResultReleaseEligible`,
`isFreshRecordConstructionOfExactType`, `ValueParamEscapeWalker`, lane E's
take-at-return). Every still-leaking class in the fnrec handback (QUOTED: 241
leaking cells of 455) is one of these decisions declining.

DESIGN: an aggregate is a managed value of kind `Aggregate` and follows the
same position table. Its retain and release are type-directed:

```cpp
// The managed leaves of a type: a path (GEP indices, plus "active case" for a
// choice and "each slot" for an inline array) and the leaf kind.
struct ComponentPlan { /* cached per substituted TypeRef */ };
const ComponentPlan& componentPlanOf(const sema::TypeRef* ty);
```

- Copy into a slot (`retainForSlot` of a Borrowed aggregate): retain each leaf.
- Forward of an Owned aggregate: no leaf is touched.
- `releaseSlot` / cleanup: release each leaf.
- By-value parameter: +0, a bit copy, no leaf is touched. The caller
  guarantees the leaves.
- Return: +1 on every leaf.
- Member read of a managed component of an aggregate VALUE (not a slot):
  Borrowed, valid while the aggregate value is; if the aggregate was an Owned
  temporary its cleanup keeps the component alive to the K8 boundary.
- Member read of a component of an aggregate held in a SLOT: rule P1 on the
  root when the root is a local (`Use(r.S, Reset(out r))` is Owned; #10656
  and #10524 are that shape for function components), rule P2 when the
  aggregate sits in a field or element.
- A member call on a record held in a field (`h.Rec.M(...)`): spec section 9.4
  (v0.361) fixes the receiver value at the call. Realised as a copy, that is
  one retain per managed leaf, released at the K8 boundary. A no-retain
  receiver is never the P2 peephole: the receiver is passed to user code, and
  P2's condition (a) excludes that. MEASURED,
  `h11_record_receiver_field_overwritten`: the callee overwrites `h.Rec` and
  then reads `S`; the output is right today only because the displaced
  record's strings are never released (leaks 800 allocations; the plain
  overwrite `h11c` leaks 400). When step S7a starts releasing displaced
  leaves, an unconditional no-retain receiver becomes a use-after-free.
- `with`: forward the unchanged leaves' retains (copy), forward the replaced
  ones from their initialisers.

The fifteen component helpers of 1.6 item 10 (nine members, six `_impl`)
become thin callers of the plan, and the copy rule stops depending on the
position. The `Disposal` flags `recordStringFields`,
`recordClosureFields`, `choiceStringFields`, `inlineArrayStringFields`,
`valueLikeChoiceStrRelease`, `valueLikeChoiceClosureRelease` collapse into one
"release by plan" flag.

## 3. Coexistence: keeping the tree green after every step (DESIGN)

The migration cannot change 205 functions and about 2,200 return statements
at once, and it must not regress any row between steps. Three devices make
each step small.

### 3.1 The result register (producers can declare before signatures change)

`lowerExprInner` keeps returning `llvm::Value*` until its last consumer is
migrated. A producer declares ownership through a side register:

```cpp
// In Emitter. Cleared by lowerExpr before it calls lowerExprInner.
struct DeclaredResult { llvm::Value* v; RcKind kind; Ownership own;
                        const sema::Symbol* slotRoot; };
std::optional<DeclaredResult> declared_;

llvm::Value* ownedResult(llvm::Value* v, RcKind k);     // sets declared_, returns v
llvm::Value* borrowedResult(llvm::Value* v, RcKind k,
                            const sema::Symbol* slotRoot = nullptr);
// The two producers whose answer depends on rules P1 / P2 of 2.5. Under a
// legacy consumer whose corrective rows are off they load raw, as today;
// otherwise they apply the rule (and retain when it says Owned).
llvm::Value* localReadResult(llvm::Value* slot, const sema::Symbol* local, RcKind k);
llvm::Value* heapReadResult(llvm::Value* addr, RcKind k);
```

A producer site changes from `return v;` to `return ownedResult(v, RcKind::String);`.
That is a one-line edit with no behaviour change while nobody reads the
register. Transparent arms (parentheses, `!`, no-op conversions) do nothing:
the inner `lowerExpr` already set the register for the same pointer.

`lowerExpr` is the single adapter. After `lowerExprInner` returns `v`:

- if `declared_` is set and names `v`, that is the value's ownership;
- otherwise the value is UNDECLARED and the adapter falls back to the legacy
  predicate for that kind, once, here. This is where
  `protoValueIsPlusOne(e)` is called today for function values.

### 3.2 Consumer mode (consumers migrate one family at a time)

A consumer is in one of two modes, set by an RAII guard at the top of the
consumer function and applying to the `lowerExpr` calls that function makes
directly.

```cpp
struct LegacyOwnership {
    LegacyOwnership(Emitter&, RcKind, bool corrective = false);
    ...
};
// No guard = uniform mode for that kind.
```

The adapter delivers the value in the form the consumer expects:

| Declared by producer | Legacy consumer believes | Adapter action when `corrective` | Effect |
|---|---|---|---|
| Owned | +1 | hand over the raw pointer, no cleanup | as today |
| Owned | +0 | park it as a full-expression temporary | a leak today becomes clean |
| Borrowed | +1 | retain | a use-after-free or double release today becomes clean |
| Borrowed | +0 | hand over the raw pointer | as today |

With `corrective` false the adapter only counts (3.3) and hands over the raw
pointer in all four rows.

What "believes" means. The adapter computes exactly one belief: the kind's
producer predicate on the expression (`isPlusOneStringProducer(e)`,
`isPlusOneClosureProducer(e)`, `isPlusOneBoxProducer(e)`). Several consumers
do not decide from that predicate but from a walker's set
(`stringReleaseEligible_`, the `StringEscapeWalker` verdicts, the
call-result sets). The adapter cannot see those beliefs and does not try:
such a consumer keeps `corrective` false until its own step replaces it.

Row two is safe only for a legacy consumer that RETAINS what it stores when
it believes +0 (it then holds its own reference when the parked temporary is
released). String locals do (`armStringLocalRefcount`: every string local is
an independent +1 and a borrow initialiser is retained). A storing consumer
that bit-copies a believed-+0 value would dangle. So the corrective flag is
per consumer FAMILY, carried by the guard, and it is switched on for a family
only after the census shows what that family does with row two. It is never
one switch for a whole kind.

In uniform mode `lowerManaged` returns the `ManagedValue`, and plain
`lowerExpr` parks an Owned result and returns a +0 view. That is exactly lane
G's behaviour for function values.

Rows two and three are the disagreements between the producer and the
predicate. Every one is either a predicate blind spot (a known leak or UAF
shape) or a wrong declaration. So they are first COUNTED and only then
corrected:

### 3.3 The disagreement census (the migration's own measurement)

A debug facility, off by default: when `BEZEL_OWNERSHIP_CENSUS=<file>` is set,
the adapter appends one line per disagreement (kind, declared, believed, the
producer arm, the consumer function, the source position of the expression).
Run over the conformance corpus and the generator matrix it gives, per kind:

- the list of UNDECLARED producers (the to-do list of the declaration step);
- the list of disagreements (each triaged: fix the declaration, or record the
  predicate blind spot as a row that will flip).

Each census line names the consumer function, so the lines group by family.
A family's corrective rows are switched on only when the kind's undeclared
count is zero and every disagreement in that family is triaged. A kind's predicates are
deleted only when no `LegacyOwnership` guard for that kind remains. The number
of `LegacyOwnership` guards is a fourth ratchet counter: it starts at the
number of consumer functions (76 for strings, 48 for closures, MEASURED) and
must reach zero.

### 3.4 Where the adapter lives

In `lowerExpr`, where lane G's
`if (protoUniformFn() && ... protoValueIsPlusOne(e) ...) protoDeferFnTemp(v);`
sits today. Nothing else knows both worlds. `ProtoRaw` / `protoRawPreds_`
(predicates that answer differently depending on who asks) goes in step F1;
the mode guard states explicitly which consumers are legacy instead.

## 4. Migration order (DESIGN; counts MEASURED where a number is exact, ESTIMATE where it says "about")

30 steps: 5 scaffolding (P), 8 function values (F), 2 generics (G), 12 strings
(S), 3 boxes (B). Each is sized for one lane and one commit series. Revision
1 had 24; the review was right that S4 and F5 were not one lane each. The
campaign has a single owner. Every step that edits a hot dispatch function
(`lowerStmt`, `lowerCallDispatch`, `lowerBinary`, `lowerExprInner`,
`tryLowerCollectionInstanceCall`, `lowerLocalDecl`) runs alone: no other
step, and no unrelated lane on those functions, is in flight. That is nearly
every step, so the campaign is serial; only P0.5 (read-only) runs beside
another step. The steps that change what crosses a module boundary (F3, S4b,
S7b) each bump `kProducerContentRevision` (Q4).

Where rows flip. Three surfaces, all MEASURED on the base:

| Surface | Size | What a step must do |
|---|---|---|
| `scripts/gate/sanitizer_leak_exempt.txt` | 177 rows: 148 `status:residue` (each names an OPEN tracker), 1 `status:defect`, 28 `status:trade` | a row the step makes clean is REMOVED in the same commit, and its tracker narrowed or closed; nothing turns red by itself when a residue row goes clean, so this is a rule, not a gate (Q7) |
| assertions that a leak report is PRESENT (`find("...LeakSanitizer") != npos`) | 14 | each one the step fixes turns red; replace by the clean assertion, named in the commit body |
| `leaksAtLeast` pins | 8 `EXPECT_TRUE(leaksAtLeast(...))` (plus 2 `EXPECT_FALSE`, 11 helper definitions; the 62 of revision 1 counted every mention) | same |

The owner ruled on these three surfaces on 2026-12-17 (Q7): a flip lands in
the commit of the fix that earns it, named row by row and shown red without
that fix; the stale-exemption check is run once and baselined before it
gates anything.

Also: 6 gtest string needles on `bz_{string,closure,box}_{retain,release}`;
no lit `CHECK` line on those symbols. QUOTED from the issue (prototype,
function values only, corpus of 5,021): clean 4,428 to 4,486, leak 397 to
322, UAF 3 to 20, and every remaining UAF was an unpaired sink.

Row-flip classes used below:

- L2C: a row or corpus case that leaks today and becomes clean. It appears on
  one of the three surfaces above, most often the exempt list.
- U2C: a use-after-free or double release that becomes clean.
- IR: a row that pins IR text (6 needles).
- NONE: the step is behaviour-neutral; any flipped row is a defect of the step.

### What lane G already did, and what it did not

Done (commit `ae531e8e8` and its 75 #9543 commits on `r30-c1`): a
function-typed local, field, element, capture cell and `out` / `ref` slot
holds +1; a parameter is +0; a return is +1; a fresh producer is a statement
temporary (`protoDeferFnTemp`, `ProtoStmtGuard`); `??=`, binding-atom clauses,
`out x: T` / `ref x: T` at a function `T`, iterator `Dispose` temp slots and
inline `out var` in loops are covered. MEASURED here: a function-value
temporary is released on the exception edge (probe `e02`), which its string
twin is not (probe `e01`).

Not done:

1. Ownership is still classified from the AST (`protoValueIsPlusOne` asks
   `isPlusOneClosureProducer` and four `is*ClosureReturnCall` predicates) and
   then tracked by `llvm::Value*` identity (`protoTempVals_`).
2. No predicate or walker was deleted. They are dead as release deciders for
   function slots but are still read in `ProtoRaw` mode.
3. The `Object` view is an unpaired sink (`objectFormalBorrowsFnValue`,
   `fnLocalReleasedBeforeTheFlip`, `fnJoinKeepsItsValue`,
   `keepFnValueAtObject*`): bounded leaks by construction.
4. Record and choice components are decided by walkers and by lane E's
   take-at-return. QUOTED: 241 of 455 cells of the fnrec matrix leak, in 8
   classes, 3 of which have no discharge site at all.
5. Containers are paired by five different protocols (`FnSlotSink`).
6. A bare-`T` return at a function substitution hands back a borrow (#9239,
   `keepDisplaced` in `protoRefParamFnStore`).
7. MEASURED here (probe `i02`): a function-typed local that is live across a
   `yield` leaks when the enumerator is abandoned (600 allocations over 200
   abandoned enumerations; the string twin `i01` and the drained control are
   clean).
8. MEASURED (probe `h7`): a function-typed local passed as an argument is
   freed when a nested call in a later argument overwrites it through `out`.
   Lane G's "a local read is +0" has the hole that rule P1 closes.

### Phase P: scaffolding (behaviour-neutral)

**P0.1 Vocabulary.** Add `RcKind`, `Ownership`, `CleanupHandle`,
`ManagedValue`, `FullExprScope`, `forward`, `borrow`, `retainForSlot`,
`releaseSlot`, `emitRetainValue`, `emitReleaseValue`. Re-express lane G's
machinery through them with no semantic change: `protoDeferFnTemp` becomes
`pushCleanup(v, RcKind::Closure)`, `protoStealTemp` becomes
`deactivateCleanup`, `takeFnValue` becomes `forward`, `ProtoStmtGuard` becomes
`FullExprScope`. The four invariants of 2.4 hold from this step on:
release-and-null on every `pushCleanup` cleanup, no edge-specific flag, and
the forward-at-most-once state with `CleanupBranchScope` around every
conditionally evaluated region.
Retires: the names `protoDeferFnTemp`, `protoStealTemp`, `takeFnValue`,
`protoSlotAdopt`, `ProtoStmtGuard`, `protoFlushFnTemps` (renamed, not removed).
Raw sites removed: 0. Rows: NONE. Check: corpus IR (`BEZEL_DUMP_IR`) differs
only by the added null stores, and no forward assertion fires on the corpus.
An assertion that does fire is a double forward lane G already has: fix it in
this step. Risk: low to medium.

**P0.2 One slot allocator.** `allocCleanupSlot` owns the three special cases:
state-machine frames (today a hand-written push onto `asyncHandlerSpillSlots_`
at 63 sites), iterator frames, and contexts with an empty
`disposeStack_` (today `protoLooseTemps_` / `protoLooseSlots_`, and the early
`return` in `armStringLocalRefcount` and `armClosureLocalRefcount`). Open the
function-root scope in every body emitter so the "loose" case cannot arise.
Retires: `protoLooseTemps_`, `protoLooseSlots_`, `protoFlushLooseTemps`.
Raw sites removed: 0. Rows: NONE expected; L2C possible for static
initialisers and constructor-chain arguments (the #7635 neighbourhood).
Risk: medium. A slot promoted into a frame changes frame layout; run the
async and iterator areas. The frame holds of 1.6 item 11 are NOT touched
here (rule P3): `h3` and `h4` must stay clean.

**P0.3 Type-directed kind and component plan.** `rcKindOf` and
`componentPlanOf`. Reimplement the fifteen component helpers of 1.6 item 10
(nine members, six `_impl`) and `recordHasStringFields`, `recordHasClosureFields`,
`recordHasStringFieldsOnPath`, `recordHasClosureFieldsOnPath`,
`choiceHasStringFields` on top of the plan.
Retires: nothing yet. Raw sites removed: about 15 (inside the helpers).
Rows: NONE; IR identical. Risk: low. It also makes the position-dependent
copy rule of 1.6 item 10 visible: the plan has one copy operation, and the
positions that do not call it today become a list.

**P0.4 Result register, consumer-mode guard, census.** Add `declared_`,
`ownedResult`, `borrowedResult`, `lowerManaged`, `LegacyOwnership`, and the
`BEZEL_OWNERSHIP_CENSUS` dump. Install a `LegacyOwnership` guard for
`String` and `Box` in every consumer function of 1.3 (76 functions for
strings), each with `corrective` false. This one commit touches every hot
function; schedule it when no other lane is in flight.
Retires: nothing. Raw sites removed: 0. Rows: NONE. Risk: low.
Output: the first census (undeclared producers per kind).

**P0.5 Censuses before the flips (measurement only, no code).** The
function-value flip found 17 unpaired sinks of 42 only after it had flipped.
Do it first this time. Four tables, each by probe under ASan:

1. Slot sinks, for strings and boxes: for every slot kind of the position
   table in 2.5, is a stored value retained at the store and released at
   overwrite and at the holder's end?
2. Aggregate copies: for every copy position (local, argument, element,
   environment, dictionary, return, `with`, receiver), are the leaves
   retained? Known "no" today: a plain local copy and a by-value argument.
3. Storing runtime helpers: for each, its contract (rule P5), and what
   happens to the value on each of its throw paths.
4. Generic live bodies: every path that can reach the erased template at a
   substitution other than the placeholder's (2.6). Known so far: the direct
   virtual call (`g1g`) and the method reference to a virtual generic method
   (`g3`); interface dispatch (`g2`) and the non-virtual method reference
   (`g3b`) are clean.

Also three cross-domain probes (Q13): an admitted mutable static, the
interior of `Locked<T>` / `RwLocked<T>`, and a `readonly` static read from
several domains at once (the owner's addition).

Output: the lists that F3 and S7a (table 2), F5a to F5c and S5a, S5b (tables
1 and 3), S4a, S4b and B2 (table 1), and G1 (table 4) must pair or fix BEFORE
they flip. Each of those steps turns an unpaired sink from a leak into a
use-after-free. Risk: none to the tree. Skipping it is the risk.

### Phase F: function values (finish what lane G started)

**F1 Producers declare; identity tracking goes.** Every function-value
producer returns through `ownedResult` / `borrowedResult` (lambda literals,
method references, the five thunk makers, calls with a function return type,
awaits, joins, element and field reads). The adapter reads the register;
`protoTempVals_` is replaced by the handle in `ManagedValue`.
Retires: `protoValueIsPlusOne`, `protoRawPreds_`, `ProtoRaw`, `protoKill`,
`protoTempVals_`, `protoUntracked_`, and the lowering-side reads of
`isUserMethodClosureReturnCall`, `isLambdaClosureReturnCall`,
`isAwaitedClosureReturnCall`, `isChainClosureReturnCall`.
A function-typed local read goes through `localReadResult` (rule P1), a
field or element read through `heapReadResult` (rule P2; today's code
already retains an invoked heap callee, probes `h8` and `h12`).
Raw sites removed: about 10. Rows: mostly NONE; L2C where identity was lost
through a phi or a cast; U2C for `h7` (the function half of #10762, unless
its narrow fix landed first, Q11). Risk: medium. A wrong declaration is a UAF; the
census (declared against `isPlusOneClosureProducer`) must read zero
disagreements, or each one must be explained, before the predicate read is
removed.

**F2 State-machine frames.** Three things, for function values.
(a) Frame teardown at a non-final state releases every rc cleanup slot of the
frame, in the order of section 5 rule 4: pending `finally` bodies first,
owned-tier disposals next, rc slots last. (b) The frame's hold on a
function-typed parameter (rule P3) becomes `retainForSlot` at frame
construction with a frame cleanup slot. (c) Nothing else about suspension
changes.
Retires: the per-shape iterator `Dispose` temp handling lane G added;
`emitAsyncClosureParamRelease` and `emitTypeParamClosureCtorArgReleases` as
separate emitters (their behaviour stays, expressed as a frame slot).
Raw sites removed: about 12. Rows: L2C for "managed local live across
`yield` / `await`, frame abandoned" (probe `i02`; `c2` is the same class
with a `finally` that reads the local; adjacent #9090).
Risk: medium. A slot released at teardown and again by a replayed `finally`
is a double release; invariant 1 of 2.4 is what prevents it. A replayed
`finally` that THROWS must not skip the rc slots (section 5 rule 4). `h3` / `h4` and
`c2`'s output (7380) are the controls.

**F3 Aggregates with function components.** `RcKind::Aggregate` for records,
value-like choices and inline arrays, for their `Closure` leaves only (string
leaves stay legacy until S7). Record local = slot at +1 per leaf; by-value
parameter and value receiver at +0; return at +1; record temporary = K8
cleanup; member read on a temporary; `with`; `ref` / `out` of a record.
Retires: `collectValueLikeChoiceClosureReleaseEligible`, the closure half of
`collectRecordCallResultReleaseEligible` (`recordClosureReleaseEligible_`,
`noteClosureComponentRead`, `fnComponentStoreSeen`, `recordCopyAliases`),
`scanRecordFnLocalStoreAliasSafe`, `freshClosureRecordOwnsItsComponents`,
`freshClosureBodyInitsOwned`, `valueLikeChoiceLocalMintsClosurePayload`,
`protoRecordAdopt`, `laneEReturnPlan`, `laneEEmitReturnTake`,
`laneETakeCallResult`, `laneETracedLocalInit`,
`fnSlotSinkPairedAtReturn`; the closure uses of
`isCalleeValueParamNonEscaping` and `isCalleeValueReceiverNonEscaping`.
Raw sites removed: about 25, plus the `recordClosureFields` (2) and
`valueLikeChoiceClosureRelease` (1) registrations.
Rows: L2C for the fnrec classes 1 to 8 (QUOTED: 241 cells); U2C for the one
UAF cell (#8832); #10505 and #10473 are in this class.
Risk: high. This is the first step that adds retains to a by-value copy; an
aggregate that is retained per leaf but bit-copied by a not-yet-migrated path
leaks, and the reverse double-releases. Precondition: P0.5 table 2. The
by-value convention crosses modules: bump `kProducerContentRevision`. The unreviewed patch
`uncommitted-fnComponentCallIsRead.diff` in the fnrec lane's directory is the
per-shape alternative to this step and should not be picked.

**F4 The `Object` view.** `RcKind::ObjectView`: an `Object` or interface slot
whose referent is a function value is a counted slot; its retain and release
go through the run-time discriminator. Formal at +0, local / field / element /
return at +1. Proposal 0216 names function values at these locations too
(see Phase B, *Ground and sequencing*); lane G's shipped scheme already
holds them, so F4 re-expresses existing holds.
Retires: `objectFormalBorrowsFnValue`, `fnLocalReleasedBeforeTheFlip`,
`fnJoinKeepsItsValue`, `keepFnValueAtObjectSlot`, `keepFnValueAtObjectFormal`,
`keepFnValueAtObjectScan`, `keepFnValueAtObjectReturn`, `fnAtObject_`,
`armObjectFnvalLocalPin`, `DynFnvalUseWalk`, `collectDynFnvalReadSides`,
`objectFieldReadPinSafeIn`, `dynFnvalMintPinSafeIn`,
`collectSharedObjectAwaitReads`, `bz_objfn_scan_keep_{take,end}`.
Raw sites removed: about 20, plus 9 `objectFnvalRelease` registrations.
Rows: L2C for function values viewed as `Object`. #10265 (owned instance in a
closure-written captured `Object?` local on the unwind path) is adjacent: its
captured local is an `Object` slot, and the step must not change the
class-instance arm of that slot.
Risk: high. An `Object` slot can also hold a class instance that the slot
borrows or owns under section 28.3; the discriminator must leave it alone on
every path, including unwind.

**F5a Sequence containers.** Element slots of `Array`, `Queue`, `Stack`,
`LinkedList`, `Set` follow the slot rule: store = `passToStoringHelper`
(rule P5), remove-and-return = forward out of the slot, read = Owned.
Retires: `isFnSlotSinkPairedByStamp`, `confirmFnSlotReadTaken`,
`isClosureSlotProducer`, `isFreshClosureCellArg`, and in the runtime the stamp
protocol (`bz_seq_fnval_{pair,adopt,relieved,let_go,drop_out,pin,unpin,move_out}`,
`bz_llist_fnval_*`) and the `_tracked` read twins.
Raw sites removed: about 30 in `tryLowerCollectionInstanceCall`,
`tryLowerLinkedListInstanceCall`, `tryLowerLazyLinqCall`,
`lowerCollectionIndexerSet`. Rows: NONE intended (these sinks are paired
today, by other means); IR. Risk: high. The runtime changes with the
compiler, so both land in one commit. Precondition: P0.5 tables 1 and 3.

**F5b Dictionaries.** Key and value slots, same rule.
Retires: the lend rule (`bz_dict_fnval_{take,release,drop,relieved}`,
`dict_fnval_giveback`), `bz_dict_objfn_*` where F4 made it redundant.
Raw sites removed: about 15. Rows: NONE intended. Risk: high; `Add` with a
duplicate key and `TryAdd` are the throw-path cases (the function twin `c1c`
is clean today and must stay so).

**F5c Task results.** `Task<T>` at a function `T`: the result slot holds +1,
each `await` reads it Owned.
Retires: `bz_task_fnval_result_release*`, and then `FnSlotSink`,
`isFnSlotSinkPaired`, `fnSlotSinkStoreRelievesSource`.
Raw sites removed: about 5. Rows: NONE intended. Risk: high. Lane D was
refuted three times on this sink (QUOTED); it gets its own step and its own
reviewer, and multiple awaiters (spec section 30.4) are the case to probe.

**G1 Bare `T` at function substitutions, and the virtual generic path.**
(a) Enforce 2.6's precondition on EVERY entry that P0.5 table 4 lists, and
at least these two: a direct virtual call on a generic-class instance
(`g1g`), and a method reference to a virtual generic method, that is, the
thunk built over the vtable slot (`g3`). Each reaches a specialisation
whenever any type argument differs from the placeholder in storage type or
in `rcKindOf`; the fall-through to the vtable template is removed for those
substitutions. G1 also installs the emission-time internal error of 2.6 (a
call or thunk that targets the erased template at such a substitution), in
every build type, and it stays after G1 as the guard against a later lane
reintroducing a fall-through. No legal program is rejected by G1: an
internal error that fires is a compiler defect; if it exists before the
dispatch does, that is an interim state tracked by #10763. (b) A method or
lambda returning bare `T` returns +1 at a function substitution; a `T`-typed
slot holds +1.
Retires: `keepDisplaced` in `protoRefParamFnStore`, the function-type arms of
`isTypeParamReturnCall` and `mintedBareTypeParamResult`.
Raw sites removed: about 5. Rows: U2C for the #10763 class at function
substitutions (if its narrow fix has not landed, Q11); L2C for `t02` (300
allocations) and #9239; related #8908.
Risk: medium to high. (a) changes which body a virtual call and a
method-reference thunk run; code size grows by one specialisation per
(class, type argument) that fell through before. Precondition: P0.5 table 4.
Controls: `g2` (interface dispatch) and `g3b` (non-virtual method reference)
stay 1245.

**F6 Delete the closure deciders.** With no `LegacyOwnership(Closure)` guard
left and a zero census:
Retires: `collectClosureReleaseEligible`, `ClosureEscapeWalker` (rc role),
`ClosureSlotPolicy`, `FormalInvocationOnlyWalk`,
`isPlusOneClosureProducer`, `isPlusOneClosureProducerPeelingBang`,
`isProducerClosureOperand`, `isPlusOneClosureConditionalOperand`,
`isBorrowedClosureRead`, `isBorrowedClosureArm`, `isBorrowedClosureCaseJoin`,
`isBorrowedClosureOperand`, `isAllBorrowedClosureJoin`,
`isAllBorrowConditionalOverFormal`, `isMixedConditionalBorrowArm`, the
`isProducer` locals of the four closure store lowerers,
`returnedClosureLocalOwnsPlusOne`, `closureParamReleaseEligible`,
`functionValueCalleeParamNonEscaping`, `armClosureLocalRefcount`,
`armClosureLocalPendingRelease`, the sets `closureReleaseEligible_`,
`closureBorrowAll_`, `closureBorrowRetainEligible_`,
`closureEscapingScopeEndRelease_`, `closureOutVarReleaseEligible_`,
`closureAliasOwned_`, `protoOwnedFnDecls_`, `isOwnedFnLocalRead`. The two K
predicates (`isCallBoundedClosureArgPosition`,
`isAsyncCallBoundedArgPosition`) lose their release role here and stay only
as inputs of `collectCellFreeEligible` until Q8 is decided.
Lines: about 8,000 (ESTIMATE from spans). Remaining direct
`emitClosureRetain` / `emitClosureRelease` call sites outside the API: from
192 to about 10. Predicates: 81 to about 67 (the 2 K still counted). Walkers: 11 to 8.
Rows: NONE (dead code). Risk: low if the guard count is truly zero; the
residual `collectCellFreeEligible` keeps a slim capture-cell walk (Q8).

### Phase S: strings

**S1 Producers declare.** Every string producer returns through the register
(`ownedResult`, `borrowedResult`, `localReadResult`, `heapReadResult`). The
predicate is 2,650 lines of shapes; expect about 150 to 250 producer sites
(ESTIMATE; the census gives the exact list). No consumer is corrective yet,
so local and heap reads still load raw.
Retires: nothing. Raw sites removed: 0. Rows: NONE.
Output: census with zero undeclared string producers, and the disagreements
with `isPlusOneStringProducer` triaged and grouped by consumer family.
Scheduling: it edits `lowerExprInner`, `lowerCallDispatch` and
`tryLowerCollectionInstanceCall`, so it is serial like every other step. It
is behaviour-neutral, so it may be slotted BETWEEN two F steps, never beside
one. (Revision 1 said it may run "while F is in progress". Withdrawn.)
Risk: low for the tree; the triage is the real work.

**S2 Corrective rows on, family by family.** For each consumer family whose
census lines are triaged and whose storing consumers retain a believed-+0
value (3.2), set `corrective` on its guards. One commit per family group
(calls; locals and stores; collections; operators; aggregates), each with its
own row accounting. A family that decides from a walker set stays
uncorrected until its own step.
Retires: nothing by name. Raw sites removed: 0.
Rows: L2C and U2C exactly on that family's triaged list. From here on, in a
corrective family, rules P1 and P2 are live: U2C for `h2`, `h6`, `h10`
(#10762) and `h5`, `h9` (#9820) in the families that contain them, unless
their narrow fixes landed first (Q11).
Risk: medium. The producer's declaration is now trusted in that family.

**S3 Call arguments.** `buildOrderedArgs`, `prepareCallArgProducerRelease`,
`lowerCallDispatch`, `emitChainCall`, `releaseIndexArgStringProducers`,
`tryLowerConsoleCall`, `tryLowerStringMethod`, `tryLowerPrimitiveStaticCall`,
`tryLowerBuiltinClassCall`, `tryLowerEncodingCall`, `makeMethodThunk`: an
argument is passed at +0; an Owned argument stays a K8 temporary; nothing is
released "after the call" by the call site.
Retires: `isPlusOneStringProducerUnder`, `prepareCallArgProducerRelease`,
`releaseIndexArgStringProducers`, `isBuiltinCollectionElementBorrowCall`,
`isConsoleNonRetainingArg`, `isConsoleNonRetainingStringArg`,
`k8ExtStringRecvCalls_`, `deferExtStringReceiverReleaseToK8`,
`extStringRecvK8Eligible`; about 25 asks of `isPlusOneStringProducer`.
Raw sites removed: about 60.
Rows: L2C for "string temporary argument, a later argument or the callee
throws" (probe `e01`: 400 allocations over 200 iterations; the non-throwing
control is clean). Risk: medium. `lowerCallDispatch` is the hottest function
in the tree.

**S4a Local slots, parameters, returns.** `lowerLocalDecl`,
`lowerStringLocalReassign`, the assignment and `return` arms of `lowerStmt`.
Every string local holds +1 and is released at scope end, unconditionally. A
parameter the body assigns, captures or passes by `ref` / `out` is promoted
to a +1 slot at entry. A deferred-activation frame stores its string
parameters (rule P3). `return local` follows rule P4.
Precondition: P0.5 table 1.
Retires: `collectStringReleaseEligible`, `armStringLocalRefcount`,
`stringReleaseEligible_`, `stringBorrowAll_`, `stringBorrowRetainEligible_`,
`stringLocalCandidates_`, `stringReleaseEligibleFn_`,
`returnedStringLocalOwnsPlusOne`, `stringParamReleaseEligible`,
`outVarStringReleaseEligible`, `retainAssignedStringParams`,
`emitAsyncStringParamRelease` (as a separate emitter; the hold stays).
Raw sites removed: about 40, plus the 26 `stringRelease` registrations
collapsing into `pushCleanup`.
Rows: L2C for "escaping string local" (retained, never released, by the
comment on `armStringLocalRefcount`), and for the three unwalked bodies
(destructor body, expression-bodied lambda, iterator `finally`). IR: the 6
needles are most likely here. Controls: `c3` (return across a `finally`),
`h3`, `h4`.
Risk: high. This is the string flip. It is where the function-value flip
produced its UAFs.

**S4b Heap slots: fields, statics, properties, `ref` / `out` stores, capture
cells.** `lowerStringFieldStore`, `lowerObjectStringFieldStore`,
`lowerStringRefParamStore`, `lowerPropertySetValue`,
`lowerVirtualPropertySet`, `lowerImportedPropertySetValue`, `lowerIndexerSet`,
`emitOwnFieldInitSeq`.
Precondition: P0.5 table 1.
Retires: `RefFormalMayWriteWalk`, `refFormalMayWrite`,
`refFormalMayWriteMethod`, `refFormalWriteVerdict`,
`capturedStringReturnedEscaping`, `capturedStringReturnedOwned`,
`capturedStringReturnedCellOwned`, `capturedFrameRefEntry_`,
`thisStringMayEscape`, `ThisStringEscapeWalker`, `isFreshStringMember`.
Raw sites removed: about 30. Rows: L2C on store blind spots. Risk: high.
The `ref` / `out` slot convention crosses modules (`refParamStoreMask`): bump
`kProducerContentRevision`.

**G2 Bare `T` at string and box substitutions.** The string and box twin of
G1(b): a bare-`T` return is +1, a `T`-typed slot holds +1, under the
specialisation's `rcKindOf`.
Retires: `isTypeParamReturnCall`, `mintedBareTypeParamResult`,
`genericMethodReturnsRuntimeManagedString`.
Raw sites removed: about 5. Rows: L2C for `t01` (398 allocations) and #4980.
Risk: medium.

**S5a Array-backed collections.** `tryLowerCollectionInstanceCall` (29 asks,
66 wrapper sites, 13,936 lines) for `Array`, `Queue`, `Stack`, `Set`;
`lowerCollectionIndexerSet`, `lowerIndexerCompoundCore`,
`tryLowerLinkedListInstanceCall`, `tryLowerSetAlgebra`, the array literal
materialiser. Stores go through `passToStoringHelper` (rule P5).
Precondition: P0.5 tables 1 and 3.
Retires: about 25 asks of `isPlusOneStringProducer`, `StringSlotPolicy`.
Raw sites removed: about 50. Rows: L2C on borrowed-versus-producer blind
spots per collection method; NONE for the common paths. Risk: high by size.

**S5b Dictionary-backed collections.** The dictionary and set-of-string
arms, the dictionary and set literal materialisers.
Retires: about 15 asks; `bz_string_retain_unless_dead` and its tombstone
table. (Its one caller is in the runtime's collection code, not in codegen:
0 mentions in `src/codegen`. It retires here, not in S4 as revision 1 said.)
Raw sites removed: about 30. Rows: L2C for the duplicate-key throw path
(probe `c1d`: 400 allocations over 200 throws). Risk: high.

**S6 Operators and joins.** `lowerBinary` (9 asks, 18 sites), `lowerCoalesce`,
`lowerConditional`, `lowerCaseExpr`, `lowerNullCondCall`,
`lowerNullCondChain`, interpolation and concatenation in the `String` file
(21 sites), `userOperatorOperandNonEscaping`.
Retires: about 20 asks. Raw sites removed: about 45.
Rows: L2C for mixed joins (one arm fresh, one borrowed); U2C for `h9` if
still open. Risk: medium. A comparison operand gets no special treatment:
it is a heap read under rule P2 like any other.

**S7a Aggregates with string components: locals and temporaries.** Enable the
`String` leaves of the component plan. Record / choice local, record
temporary, member read on a temporary, `with`, discarded value-shaped
temporary, displaced leaves released on overwrite, the fixed receiver of a
member call as a copy (2.7).
Precondition: P0.5 table 2.
Retires: `collectRecordCallResultReleaseEligible`,
`recordCallResultReleaseEligible_`, `classCallResultWithRecordFieldEligible_`,
`isFreshRecordConstructionOfExactType`, `isProvablyFreshRecordFactoryMethod`,
`isFreshChoiceCaseConstruction`, `classifyFreshValueShapedTemp`,
`emitDiscardedValueShapedTempRelease`, `registerCondBoundaryValueShapedTemp`,
`emitCondBoundaryValueShapedTempReleases`,
`collectValueLikeChoiceCallResultReleaseEligible`,
`valueLikeChoiceCallResultReleaseEligible_`,
`valueLikeChoiceStrReleaseEligible_`,
`valueLikeChoiceLocalMintsStringPayload`, `valueLikeChoiceOwnerFixpoint`,
`collectValueLikeChoiceFieldOwners`, `boxValueNeedsStringRetain`.
Raw sites removed: about 25, plus registrations `recordStringFields` 4,
`choiceStringFields` 4, `valueLikeChoiceStrRelease` 2.
Rows: L2C for member access on a fresh record temporary (MEASURED,
`a5_temp_member_read`: 800 allocations over 200 iterations; QUOTED: `s02`,
`s03`, `s04` likewise) and for a record field overwrite (`h11c`: 400).
Risk: high, same reason as F3. `h11` is the control that turns into a
use-after-free if the receiver copy is skipped.

**S7b By-value parameters, value receivers, and module metadata.** A by-value
record or choice parameter is +0 with all leaves guaranteed by the caller; a
callee that stores it copies (retains leaves); a deferred-activation frame
stores it (rule P3).
Retires: `ValueParamEscapeWalker`, `isCalleeValueParamNonEscaping`,
`isCalleeValueReceiverNonEscaping`, `valueReceiverWalk`,
`recordLocalStrictlyCallBounded`, `valueArgToUserCallNonEscaping`,
`freshTempArgNonEscaping`, `genericValueParamNonEscaping`,
`publishLocalRefParamStoreMasks` (the two escape masks).
Raw sites removed: about 10. Rows: L2C for "record local passed by value to
an escaping or iterator callee". Risk: high. The convention crosses module
boundaries: bump `kProducerContentRevision` (Q4), so a mixed pair of
artifacts is refused by the loader and cannot disagree silently.

**S7c Inline arrays, dictionary entries, `Object`-held strings.** Adds the
STRING referent to `RcKind::ObjectView` (F4 built the kind for function
referents; the run-time discriminator already tells a string apart). Needs
F4. Revision 1 retired the `Object`-string deciders here but enabled the
referent only in B2: an inverted dependency.
Proposal 0216 bears on this step's `Object`-held-string part (and on no
other part of it): 0216's decision Q2 covers a `string` converted to `Object`
or to an interface type it implements (`IEnumerable<char>`,
`IComparable<string>`, `IEquatable<string>`), so the string referent covers
interface-typed slots as well, and it falls under the sequencing condition
of Phase B, *Ground and sequencing*. The inline-array and dictionary-entry
parts are slots of a runtime-managed declared type and are not affected.
Retires: `collectInlineArrayStringCallResultReleaseEligible`,
`inlineArrayStringCallResultReleaseEligible_`,
`isFreshInlineArrayLiteralFactoryCall`, `isFreshDictEntryCtorLocal`,
`isFreshDictEntryKeyReleaseTerminalLocal`,
`isFreshDictEntryValueReleaseTerminalLocal`,
`dictEntryKeyReleaseEligible_`, `dictEntryValueReleaseEligible_`,
`dictEntryKeyReassignReleaseEligible_`, the string arm of
`isDrainedEntryOwnedProducer`, `collectObjectStringReleaseEligible`,
`objectStringReleaseEligible_`, `mintObjectReturnStringRef`,
`isFreshTempStringFieldRead`.
Raw sites removed: about 20, plus registrations `inlineArrayStringFields` 4,
`objectStringRelease` 2, `dictEntryKeyRelease` 1, `dictEntryValueRelease` 1,
`dictEntryKeyReleaseDeferred` 4, `dictEntryForReleaseInFlightKey` 1.
Rows: L2C per family. Risk: medium to high. The dictionary-entry deciders
live inside `collectBorrowingArrayFreeEligible`, which is owned-tier and
stays; only their string arms move.

**S8 Delete the string deciders.**
Retires: `isPlusOneStringProducer`, `isUserMethodStringReturnCall`,
`StringEscapeWalker` (rc role; a slim walker stays for
`collectBorrowingArrayFreeEligible`), `LegacyOwnership(String)`.
Lines: about 9,000 (ESTIMATE). Direct `emitStringRetain` / `emitStringRelease`
call sites outside the API: from 316 to about 15. Predicates: to about 44.
Walkers: to 4. Rows: NONE. Risk: low.

### Phase B: boxes

**Ground and sequencing: proposal 0216.** Phase B is the implementation of
an accepted proposal, and revision 3 did not cite it (the gap in the owner's
assessment). Proposal 0216,
`docs/proposals/0216-runtime-managed-values-held-where-stored.md` ("A box is
held where it is stored"; tracking issue #9219, found while fixing #9206;
accepted 2026-11-26 with every recommended answer), rules (QUOTED, its
option A): "a runtime-managed value is not reclaimed while any **live**
location refers to it, whatever that location's declared type". Its decision
Q2 makes that every runtime-managed value at an `Object` or interface
location (a box, and a `string`, `Type` or function value converted to
`Object` or to an interface type it implements). 0216's Q4 accepts the run-time
cost in every build: the occupant test at stores into and releases of such
locations, which is the run-time discriminator of `RcKind::ObjectView`.
0216's Q3 makes the guarantee one of safety only, and its Q6 accepts that a
cycle of
runtime-managed values through a capture cell leaks; the acceptance oracle
must not count such a cycle as a defect of a step. How it lines up with this
note:

- 0216 section 9, steps 1 and 2 (every `Object` or interface field holds,
  unconditionally; the borrowing collections hold at an `Object` or
  interface element or key type) are the "slot holds +1" rule of 2.5 for the
  `ObjectView` kind: B2 for boxes, S7c for strings, F4 for function values.
- 0216 section 9's acceptance condition, "no release at a boxing local's
  scope end until every `Object` or interface holder holds", is B2's
  precondition (P0.5 table 1: pair every sink BEFORE the flip).
- 0216 section 9, step 4 (retire `BoxEscapeWalker`'s escape-keeps-it-alive
  path) is B2's retire list.

Sequencing (owner, 2026-12-17): Phase B lands WITH OR AFTER 0216's
graduation into the spec, so the code never implements an accepted rule
ahead of its normative text. MEASURED on the staging tree at `4f8b07102`:
0216's `Status` reads `accepted`, and the spec (v0.361), the changelog and
the rationale contain no *Held while referenced* paragraph; so 0216 has NOT
graduated. Under `spec-change-process.md` acceptance lands nothing in the
spec; graduation flips the proposal's `Status` to `superseded` and names the
landing revision. The check before B1 is dispatched is
therefore mechanical: 0216 reads `superseded`, spec section 28.9 carries
*Held while referenced*, and B's commits cite that section and its landing
revision, not the proposal. "With" means, at the earliest, the same gate
haul, with the normative text picked first. The graduation is a docs change:
it goes to the docs session under the spec-change process and is never part
of an implementation commit of this campaign.

What the condition covers. B1 and B2, entirely; B3 follows B2. It also
covers any hold that an earlier step ADDS at an `Object` or interface
location where today's compiler takes none, because that hold is 0216's rule
whichever kind the referent has. A step that only re-expresses a hold the
compiler already takes is not ahead of the text (section 28.9, v0.361,
leaves the mechanism to the implementation). Applied:

- S7c, the `Object`-held-string part: 0216 bears on it (0216's Q2). The uniform
  rule makes every `Object` or interface slot hold its string, including the
  kinds 0216 section 2.1 lists as taking no hold today (a field the
  per-module pre-pass `collectBoxStorageFields` excludes, an imported
  class's field, a borrowing collection at an `Object` or interface element
  type). P0.5 table 1 decides which of those are new holds for strings. If
  any is, that part of S7c waits for the graduation with B; the inline-array
  and dictionary-entry parts of S7c do not. Consequence: the
  `Object`-string deciders S7c retires (`collectObjectStringReleaseEligible`,
  `objectStringReleaseEligible_`, `mintObjectReturnStringRef`) would then
  outlive S8's delete, and S8 keeps the `LegacyOwnership(String)` guards of
  their consumers until that part lands. S7c is late in the order (the 25th
  of the 29 serial steps), so a graduation scheduled before the campaign
  reaches it avoids the split.
- F4, the function referent: 0216 names function values too. By 0216's own
  account function values at `Object` fields are already held (#9061), and
  lane G's shipped scheme is what F4's retired names implement, so F4
  re-expresses existing holds. Not measured by this lane: whether some
  `Object` or interface slot kind takes NO hold for a function value today
  (P0.5 table 1 covers strings and boxes). If one does, that slot's new hold
  falls under the same condition.

If 0216 has not graduated when S8 lands, the campaign pauses before B1: the
`LegacyOwnership(Box)` guards and the adapter's legacy arm stay, and the
ratchet floors of B3 are not reached until it does.

**B1 Producers declare; box temporaries.** `boxValue` and `boxForTarget`
declare Owned; a read of an `Object` slot declares per 2.5. A box passed as an
argument is a K8 temporary. Ground: proposal 0216; not dispatched before its
graduation (*Ground and sequencing* above).
Retires: `dischargeArgBoxCall`, `pinBoxBorrowArgument`,
`boxArgToUserCallNonEscaping`, `boxedRecordArgNonEscaping`,
`objectFormalArgNonEscaping`, `isSequenceEqualSpanNonRetainingArg`.
Raw sites removed: about 15. Rows: L2C for boxes passed to callees the walk
calls escaping. Risk: medium.

**B2 `Object` slots hold +1 for boxes.** Adds the BOX referent to
`RcKind::ObjectView`, which completes the kind (function referent in F4,
string referent in S7c). This is proposal 0216, section 9, steps 1, 2 and 4,
for boxes; it lands with or after 0216's graduation.
Precondition: P0.5 table 1, which is also 0216 section 9's acceptance
condition (every `Object` or interface holder holds before a boxing local
releases at its scope end).
Retires: `collectBoxReleaseEligible`, `boxReleaseEligible_`, `BoxEscapeWalker`
(with a small replacement for `opaqueLocalProvablyUnwritten` and
`localProvablyUnwrittenIn`), `isPlusOneBoxProducer`, `isBoxBorrowPinSource`,
`armBoxBorrowPin`, `rebindBoxBorrowPin`, `forVarBoxEscapes`,
`collectBoxCaptureLocals` (rc role), `ParamEscapeWalker`,
`isCalleeParamNonEscaping`, `isNonEscapingCallArg`, the `isProducer` local of
`lowerBoxFieldStore`.
Raw sites removed: about 24, plus 4 `boxRelease` registrations.
Rows: L2C for box locals the walk calls escaping; U2C for the #8444 family
(a box read from a field that is then overwritten), which the pin guards
today. QUOTED from 0216 section 2.1: the two leak-lenient rows of the 9206
test file (`spec_28_11_box_a_function_value_stores_in_a_collection_stays_alive`,
`spec_28_3_8_box_a_function_value_stores_in_a_field_stays_alive`) strengthen
to the clean assertion with this step, and the four `src/` comments that
cite #9219 as open are rewritten. Risk: high for the same reason as F4.

**B3 Remove the scaffolding.** Delete the adapter's legacy arm,
`LegacyOwnership`, and the `proto*` and `laneE*` names that survived; keep the
census and the forward-at-most-once check as an assertion mode. Re-baseline
the ratchet at the floors of the table in 1.6: predicates 81 to 37 (26 keep +
11 artefacts; 39 while Q8 keeps the two capture-cell gates; fewer if the four
comment fragments die with their parents), walkers 11 to 2 slim residuals
(`StringEscapeWalker` for the owned-tier array free, `ClosureEscapeWalker`
for capture cells; the third residual consumer got its own scan in B2),
wrapper call sites 547 to about 30, sets 26 to 9, `Disposal` rc
registrations 86 to the release-by-plan flag.
Rows: NONE. Risk: low.

### Order and dependencies

One step at a time, in this order:
P0.1, P0.2, P0.3, P0.4; F1, F2, F3, F4, F5a, F5b, F5c, G1, F6; S1, S2, S3,
S4a, S4b, G2, S5a, S5b, S6, S7a, S7b, S7c, S8; B1, B2, B3.
P0.5 is read-only and runs beside the P and early F steps. S1 may be moved
forward into a gap between two F steps. Hard dependencies: F3 needs P0.3 and
P0.5 table 2; F5a to F5c need P0.5 tables 1 and 3; G1 needs P0.5 table 4;
F6 needs every closure guard gone; S2 needs S1; S4a, S4b need P0.5 table 1;
G2 needs G1 and S4a; S7a needs F3 and P0.5 table 2; S7c needs F4; S8 needs
every string guard gone; B2 needs S7c. A delete step (F6, S8, B2's deletes)
needs a zero census for its kind.

One dependency is outside the code: proposal 0216's graduation into the
spec. B1, B2 and B3 land with or after it, and so does the
`Object`-held-string part of S7c wherever it adds a hold that today's
compiler does not take (Phase B, *Ground and sequencing*). Nothing in the P,
F and G phases, and nothing else in the S phase, waits on it. The order
above is unchanged; if the graduation is late, the campaign pauses before
the first step that needs it and does not reorder around it.

## 5. Unwind, `finally`, async and iterator frames

How exits work today (MEASURED by reading): there are no landing pads. A call
that can throw is followed by a test of the in-flight exception slot
(`emitExcSlot`) and a branch to `unwindBB()` / `propagateBB()`. The unwind
block emits `emitUnwindDisposals` or `emitUnwindDisposalsInRange` over
`disposeStack_`. So a release reaches the exception edge exactly when it is an
entry of `disposeStack_`. A release that a consumer emits inline "after the
call" exists on the normal edge only.

Probe evidence (MEASURED; ASan with leak detection; 200 iterations each;
sources in `probes/`):

| Probe | Shape | Result |
|---|---|---|
| `e01_str_temp_throw_arg` | `Use(i.ToString() + "x", Boom(i))`, `Boom` throws, caught | leak, 400 allocations |
| `e01c_str_temp_no_throw` | same, `Boom` does not throw | clean |
| `e02_fn_temp_throw_arg` | `Use(Mk(i), Boom(i))`, function-value twin | clean |
| `e03_str_local_throw_after` | string local, then a throwing call | clean |
| `e04_fn_local_throw_after` | function local, then a throwing call | clean |
| `a01_str_temp_across_await` | `Use(i.ToString() + "x", await Later(i))` | clean |
| `a02_fn_temp_across_await` | function-value twin | clean |
| `i01_iter_str_local_abandoned` | string local live across `yield`, consumer `break`s | clean |
| `i02_iter_fn_local_abandoned` | function local live across `yield`, consumer `break`s | leak, 600 allocations |
| `i02c_iter_fn_local_drained` | same, consumer drains | clean |
| `c2_iter_finally_reads_local_abandoned` (reviewer's) | iterator `finally` reads a string local and calls a closure over it; consumer `break`s | output right (7380); leaks 1,000 allocations (the `i02` class) |
| `c3_return_local_finally_reads_it` (reviewer's) | `try return s; finally ... s.Length ...` | clean, output right (7380 7380) |
| `h3_iterator_param_temp_arg`, `h4_async_param_temp_arg` (reviewer's) | a temporary string argument to an iterator / to an async method that suspends | clean: the frame holds its parameter |

`e01` against `e02` is the argument for the whole design in one pair: the
value whose release is a cleanup-stack entry survives the exception edge, and
the value whose release is placed by the consumer does not.

Rules (DESIGN):

1. Every rc release is a cleanup-stack entry over a null-safe slot. An edge
   never needs to know which values are live: it runs the stack down to its
   target depth, and inactive slots are null. K8.1 ("on the normal edge as on
   the exception edge, where the pass runs during unwinding") then holds by
   construction.
2. One emitter, `emitCleanupsTo(depth, edge)`, serves `break`, `continue`,
   `return`, the implicit end of a block, and unwind. An rc cleanup emits the
   same three instructions on every edge (load, release, store null:
   invariant 1 of 2.4). The edge argument exists only for owned-tier entries
   and for legacy rc registrations that still carry `unwindOnly`,
   `releaseOnUnwindOnly` or `closureReleaseSkipOnUnwind`. Those flags are
   forbidden on `pushCleanup` cleanups from step P0.1, and each legacy
   registration loses them in the step that migrates it.
3. `finally`. `lowerTry` emits the `finally` body on a normal block and on an
   unwind block and routes `return` / `break` / `continue` through
   `finallyStack_`. Cleanups of the `try` block's scopes run before the
   `finally` body on each route; cleanups pushed inside the body belong to
   its own full-expression scopes. A `return e;` forwards `e` into the return
   slot (a cleanup slot of the function-root scope) before the crossing
   `finally` bodies run; if one of them throws, the return slot is still on
   the stack and is released on that unwind. A `return local` that crosses a
   `finally`, or whose local is captured, COPIES (retains) and leaves the
   local's slot intact: the `finally` body, or a closure it calls, may still
   read the local (rule P4; probe `c3`). The move out of the slot is only for
   a `return` that crosses no `finally` and an uncaptured local.
4. State machines. A cleanup slot in an async or iterator body is a frame
   field (via `allocCleanupSlot`), zero-initialised with the frame. The frame
   also stores its managed parameters at +1 at construction (rule P3).
   Suspension runs nothing. Teardown of a frame that is not in its final
   state (an abandoned enumerator, a cancelled task) runs in this order:
   (i) the pending `finally` bodies of the suspended state, innermost first
   (`smIterCleanupAtState_`); they read locals and call closures over them,
   so every slot must still be intact (probe `c2`: its output depends on it);
   (ii) the owned-tier disposals of the suspended state, in their observable
   order, as today; (iii) EVERY rc cleanup slot of the frame, parameter holds
   included, unconditionally (an inactive slot is null, and a slot that step
   (i) or (ii) already released was nulled by invariant 1); (iv) the frame
   itself. Step (iii) removes the need to know, per suspension state, which
   managed locals are live. It closes the `i02` class. If a replayed
   `finally` body of step (i) THROWS, steps (iii) and (iv) still run before
   the exception leaves the teardown; otherwise every rc slot of the frame
   leaks on that edge. (What step (ii) does on that edge is the owned tier's
   existing rule and is not changed here.)
5. Inlined bodies. `inlineCtorBody` and `emitInlineGenericMethod` open an
   inlined-body scope. A `return` inside runs cleanups down to that scope and
   jumps to the inlined exit; it must not run the caller's scopes, and an
   enclosing `finally` of the caller must not fire. #8779 (`return;` in an
   inlined record constructor body, fixed by `bf47040cf`) is this rule being
   violated per shape; the scope kind makes it structural.
6. Scope-less contexts. Field initialisers, static initialisers and
   constructor-chain arguments get a function-root scope (step P0.2), so
   `disposeStack_.empty()` is never true where a managed value is produced.
   #7635 (a generic class's static initialiser runs lazily) lives in this
   neighbourhood: its initialiser runs from a thunk, and the thunk needs a
   root scope like any body.
7. `throw e;`: the operand is forwarded into the exception object's storage;
   nothing remains on the stack for it.
8. #10265 (OPEN; an adopted owned instance in a closure-written captured
   `Object?` local leaks on unwind) is an owned-tier defect in an `ObjectView`
   slot. Not fixed here; F4 must keep that slot's class-instance arm intact.

## 6. Performance

Where extra retain / release pairs come from under this design:

1. Retain on load from a field, element, static or capture cell, and from a
   captured or `ref`-named local (rules P1, P2), released at the K8 boundary
   (today: a raw load). The largest source for strings.
2. A join with one fresh arm retains on its borrowed arms.
3. Copying an aggregate into a slot retains each managed leaf (today: a bit
   copy in some positions). The hot case is a member call on a record held
   in a field: spec section 9.4's fixed receiver makes each such call a copy.
4. `return local` when rule P4 does not allow the move (a crossed `finally`,
   a captured local, a parameter).
5. A value passed to a storing helper under `RetainsOnStore` when it was an
   Owned temporary: one pair that a consuming entry point would avoid.
6. Not pairs, but cost: every temporary has a slot (alloca, store, null
   store, a release call on each exit edge). In plain functions mem2reg
   removes the slot; the release calls on unwind edges remain as code size.
   In state-machine frames every slot is a frame field, so frames grow.

QUOTED (prototype, function values only): instruction counts +0 to 6 percent
on eager / array / parameter probes, +30 to 35 percent on reassignment and
field-store probes. QUOTED (owner ruling, 2026-12-04): a less-than-stellar
result is acceptable for lane G if the design leaves a clear path to recover
it; +30 to 35 percent is not a hard bound.

The recovery path, in order of cost:

- The one producer peephole of rule P2: a heap read is Borrowed when every
  use of the loaded value is a listed non-storing runtime primitive AND
  nothing evaluated between the load and the last use can run user code or
  store. It is an analysis over one full expression, not a free lunch. It
  never applies to a value passed to user code (an argument, a receiver, a
  setter, a closure, `ref` / `out`; probe `h14`), nor to an invoked callee
  (`h12`), nor to a comparison operand as such (`h9`) (2.5).
- Move instead of copy where rule P4 allows it, and at the last use of a
  local in its scope: `forwardOrCopy(mv, mayMove)`. The last-use move keeps
  P4's exclusions: the value's `slotRoot` is that local, the local is not
  captured by any closure, no `finally` can still run between that use and
  the end of the local's scope, and a parameter is never moved.
- `ConsumesAlways` entry points for the storing helpers that cannot throw
  after taking the value (rule P5).
- An IR pairing pass of our own, run after mem2reg: within a function, remove
  `retain(x)` ... `release(x)` when no instruction between them can release
  `x` (no call other than known non-releasing runtime entries, no store to
  memory `x` could be loaded from). The uniform design is what makes this
  pass possible: today the pairs it would look for do not exist as pairs.
- LLVM's ObjC ARC optimiser (`objc-arc` and its contraction pass) is something
  to INVESTIGATE, not assume. Open points for a measurement lane: whether the
  passes are usable from the new pass manager in the system LLVM 23 build;
  they recognise the `objc_*` entry points (or `llvm.objc.*` intrinsics), so
  `bz_*` calls would have to be emitted in that vocabulary and renamed before
  instruction selection; they assume ObjC semantics (autorelease, retained
  return hand-off, one retain / release pair for all objects) while Bezel has
  three release functions and a sentinel count for literals; and whether
  their reasoning is sound when a `bz_*` helper releases internally.

Proposed reporting rule (Q6): every step reports instruction counts on the
lane-G probe set; a step is not blocked by a regression, but a probe above
+35 percent names its recovery item from the list above in the commit body.

## 7. The acceptance oracle

Per step, the generator lane (f-gen: value kind x producer x position x
control flow, under ASan and LSan) runs the matrix on the step's parent and on
the step's tip and reports, cell by cell:

1. Memory errors: zero cells with a use-after-free, double free or other ASan
   report on the tip. Not "no new ones": zero, except cells listed as known
   on the parent AND outside the step's kind.
2. Leaks non-increasing per cell: a cell that is clean on the parent is clean
   on the tip; a leaking cell leaks no more bytes. The total alone is not the
   test, because one fixed class can hide one new leak.
3. Output unchanged per cell (stdout and exit status). A reported leak can be
   a symptom of wrong output, so this is checked first.
4. The conformance corpus verdicts are unchanged (the whole-corpus sweep).
5. The ratchet shrinks or holds: the seven counters of the table in 1.6,
   each with its stated stripping rule and floor. Each step's commit body
   states the decrement it expected and the one it measured.
6. The census: undeclared producers and untriaged disagreements for the
   step's kind are non-increasing, and zero before a delete step (F6, S8, B2).
7. Behaviour-neutral steps (P0.1, P0.3, P0.4, F6, S1, S8, B3): corpus IR is
   byte-identical, or the diff is explained line by line.
8. Instruction counts on the perf probes, reported.
9. No forward-at-most-once assertion fires while compiling the corpus and
   the matrix (invariant 4 of 2.4).
10. The flip surfaces are reconciled in the step's own commit: every
   `sanitizer_leak_exempt.txt` row, "leak report present" assertion and
   `leaksAtLeast` pin whose test is now clean is removed or replaced, and
   named. Because a clean residue row turns nothing red, the generator lane
   also runs a stale-exemption check: each exempt test is run under the leak
   oracle and a row whose test reports no leak is listed. Per the owner's
   ruling on Q7, that check is run ONCE first and its results recorded as a
   baseline before it gates anything: rows already clean today would
   otherwise fail the first step that enables it.

The matrix should include, as control-flow values, the ones section 5 found
informative: a later argument throws; the callee throws; `break` out of a
loop over an iterator holding the value; an `await` between production and
use; a `return` inside an inlined constructor; a `finally` that throws; a
`return local` across a `finally` that reads the local; a `finally` that
reads a local of an abandoned iterator; a storing helper that throws. As
hazards (each a probe of 2.5): a nested `ref` / `out` in a later argument; a
closure or an awaited async lambda that assigns a captured local; a later
operand that overwrites the field an earlier operand read (argument and
comparison); a function value that overwrites the slot it was called from;
a callee that overwrites the field its by-value argument was read from; a
replayed `finally` that throws during frame teardown.
As positions: by-value record parameter, value receiver, record receiver held
in a field, parameter of an async or iterator body given a temporary,
bare-`T` slot and return, a virtual method of a generic class at a managed
substitution (called directly and through a method reference), `Object` slot, member read on a temporary.

Per-step gtest rows follow the lane contract: only rows red on the parent
(a step's L2C repro, looped 200 times); controls go to the corpus candidates.

## 8. Questions for the owner (all answered 2026-12-17)

Status. The owner answered all fourteen in the assessment of revision 3 (the
comment of 2026-12-17 on #9543): every recommendation is agreed, three with
a condition (Q7, Q11, Q13; the assessment's opening line says "four" and its
list has these three). Each question below keeps its text as asked and
ends with its ruling. Outside the questions the assessment named one gap,
proposal 0216; it is closed in section 4, Phase B, *Ground and sequencing*.
Implementation has started (P0.1).

Q1. Retain on load. Is the default "a read of a field, element, static or
capture cell, and of a captured or `ref`-named local, is Owned (one pair per
read, removed by the P2 peephole and later by the pairing pass)" acceptable?
The alternative, +0 with a proof of no intervening write, is the per-shape
analysis again. Recommendation: Owned by default. The evidence is stronger
than revision 1 said: `h5` (#9820) and `h9` are use-after-frees on the
shipping compiler that only this rule closes, and `h2`, `h6`, `h7`, `h10`
are the same failure for locals (rule P1).
Ruling: AGREED (owner, 2026-12-17): retain on load.

Q2. Should the same mechanism later carry the OWNED tier (unbound owned
temporaries of class and collection type, spec 28.3.11): 19 predicates, the
owned-tier K8 queues, `collectBorrowingArrayFreeEligible`? Recommendation:
yes, as a follow-up campaign after B3, not inside this one. `RcKind` and the
cleanup stack are designed to admit it. It is separate because destructor
order is observable there and the admission rules are in sema.
Ruling: AGREED (owner, 2026-12-17): the owned tier is a later, separate campaign.

Q3. Aggregate copies retain each managed leaf (2.7). This makes `var b := a`
for a record with three strings cost three retains. Recommendation: accept;
by-value parameters stay free (+0), which is the hot case.
Ruling: AGREED (owner, 2026-12-17).

Q4. Module artifacts. `valueParamNonEscapeMask`, `receiverNonEscaping` and
`refParamStoreMask` encode today's per-shape verdicts, and steps F3, S4b and
S7b change the convention for values that cross module boundaries. The
mechanism for this already exists: `kProducerContentRevision` in
`ModuleMetadata` (currently 6). The loader rejects an artifact stamped with
another revision and names the dependency and the remedy. Recommendation:
each of F3, S4b and S7b bumps `kProducerContentRevision`; no new field; the
mask fields stay in place, ignored, until B3. Recompile-the-world is already
the rule, and no prebuilt artifact is tracked in the tree. (Revision 1
proposed a new convention-version field. Withdrawn.)
Ruling: AGREED (owner, 2026-12-17): bump `kProducerContentRevision` at F3, S4b and S7b.

Q5. The ratchet. Recommendation: the seven counters of the table in 1.6,
with its stripping rules: raw sites strips comments ONLY (37 on the base;
with string literals also stripped it is 0, because every code mention is a
`declareC` literal); every other counter strips comments and string
literals. The sets counter has a floor of 9 and the predicate counter a
floor of 37, so a counter that stops at its floor is not stalled work.
Ruling: AGREED (owner, 2026-12-17): the counters and their floors.

Q6. Is there a performance number that blocks a step, or the campaign?
Recommendation: none per step (report only, with a named recovery item above
+35 percent); at B3, if the perf probes are above +10 percent after the
pairing pass, the owner decides.
Ruling: AGREED (owner, 2026-12-17): performance is reported per step and the decision is made at B3.

Q7. Leak pins. Three surfaces flip (section 4): 148 `status:residue` rows of
`sanitizer_leak_exempt.txt`, 14 "leak report present" assertions, and 8
`leaksAtLeast` pins (not 62). CLAUDE.md forbids "flipping `leaksAtLeast`" as
a weakening. Recommendation: (a) rule that replacing a known-leak pin by the
clean assertion is a strengthening, named row by row in the commit body;
(b) rule that a step which makes a residue row clean removes the row and
narrows or closes its tracker in the same commit; (c) add a stale-exemption
check to the sanitizer gate, so a clean exempt row fails instead of rotting.
Ruling: AGREED (owner, 2026-12-17), with a condition. Replacing a known-leak pin with
the clean assertion IS a strengthening. Because CLAUDE.md lists "flipping
`leaksAtLeast`" among the forbidden weakenings, the ruling becomes a
CLAUDE.md line (the coordinator is adding it; a lane cites that line once it
is on the staging ref). Each flip (i) lands in the
commit of the fix that earns it, named row by row in the commit body, and
(ii) is shown red without that fix. For (c), the residue rows: the
stale-exemption check is run ONCE and its results recorded as a baseline
before it gates anything, because rows already clean today would otherwise
fail the first step that enables it.

Q8. Capture cells. `collectCellFreeEligible` decides where a captured
variable's cell lives, using `ClosureEscapeWalker` and the two K predicates
(`isCallBoundedClosureArgPosition`, `isAsyncCallBoundedArgPosition`).
Recommendation: keep it through F6 with a slim walker, then measure whether
"every cell is counted" is cheap enough to drop the analysis and the two
predicates with it.
Ruling: AGREED (owner, 2026-12-17): keep the capture-cell analysis through F6, then measure.

Q9. Bare `T` returning +1 at a runtime-managed substitution (2.6). Spec
section 28.3 (v0.361) says of these substitutions "no borrow ... any other
value carries no constraint", and 28.9 leaves the mechanism to the
implementation. Recommendation: confirm, so that #9239, #4980 and the `t01`
/ `t02` class are fixed by the uniform rule (steps G1, G2) and not by a
ruling per shape.
Ruling: AGREED (owner, 2026-12-17): a bare `T` returns +1 at a runtime-managed
substitution. QUOTED from the assessment: consistent with the #7170 and
#7215 rulings (admit, and the runtime reclaims).

Q10. Which open issues the steps subsume. #10505, #10473 and fnrec classes 1
to 8: F3. #9239, `t02`: G1. #4980, `t01`: G2. A2 (`e01`): S3. A3 (`i02`,
`c2`): F2. A5: S7a. `c1d`: S5b. Recommendation: label each with its step and
dispatch no per-shape lane for these LEAKS. The use-after-frees are Q11.
(Revision 1 called #9239 and A4 "subsumed" when no step covered them.)
Ruling: AGREED (owner, 2026-12-17): label each subsumed issue with its step.

Q11. Today's use-after-frees found by the review. The coordinator has
ALREADY filed them for narrow fixes now: #10762 (`h2`, `h6`, `h7`, `h10`:
rule P1's cases), a comment on #9820 (`h9`, the comparison twin of `h5`:
rule P2's cases), and #10763 (`g1`: the virtual generic path; the round-2
probe `g3`, the method-reference entry, is the same defect and should be
added to it). That matches
the R47 direction that a use-after-free still gets a narrow fix. What this
note asks of those fixes: (a) each ships its repro as a row that stays red
without it; (b) each is written as the smallest instance of the rule that
replaces it (a retain at the read, under P1's or P2's condition), not as a
new callee-body walk, so the step that generalises it (F1, S2, S6, G1)
deletes the special case instead of fighting it. Recommendation: confirm (b)
as the acceptance condition for the three narrow fixes.
Ruling: AGREED (owner, 2026-12-17), with a condition that makes (b) checkable. A
narrow use-after-free fix is accepted only if all three hold: it adds a
retain at the read site under rule P1's or rule P2's condition; it adds no
new shape predicate and no new walker; and none of the Q5 counters (the
seven counters of the table in 1.6) rises against the fix's parent. The
reviewer of each narrow fix checks the three by diff and by the ratchet.

Q12. The throw contract of a storing runtime helper (rule P5).
Consume-on-every-exit, or retain-on-store? Recommendation: `RetainsOnStore`
by default (the helper takes +0 and retains when it stores; a throw needs no
undo), with `ConsumesAlways` only for listed helpers that cannot throw after
taking the value. It costs one pair for an Owned temporary and removes a
whole class of throw-path leaks (`c1d`).
Ruling: AGREED (owner, 2026-12-17): `RetainsOnStore` by default. It is the same
convention as for user callees, so it adds no new rule.

Q13. Concurrency. Retain on load is a load followed by a retain; a writer
between the two would free the value. Within a domain there is none: spec
section 30.13 (v0.361), "No intra-domain data races" and "Soundness of
ownership and borrow checking" ("between two points of a continuation with
no intervening suspension, no other code of the program runs"). Across
domains, section 30.14: "no mutable state is ever reachable from two
domains". The counts themselves are already atomic. Recommendation: no extra
mechanism; confirm that the two places where a slot is visible to more than
one domain (an admitted mutable static, section 22.12 rule 2, and the
interior of `Locked<T>` / `RwLocked<T>`) are read only under their guard,
and have P0.5 probe both.
Ruling: AGREED (owner, 2026-12-17), with a condition. No extra mechanism: the
counts are atomic, section 30.13 rules out intra-domain races, and values
cross domains by move (section 30.14). P0.5 also probes a THIRD slot beside
the two named above: a `readonly` static read from several domains at once
(the coordinator has told the P0.5 lane).

Q14. Is a generic body ever meant to run through the erased template at a
substitution other than the placeholder's (2.6)? Today it does, on the
virtual path and on a method reference to a virtual generic method, and
#10763 is the result. Recommendation: no. Every live body
is a specialisation; the template is a call target only where storage type
and `rcKindOf` equal the placeholder's, and an emission-time internal error
guards it. No legal program is rejected: the internal error is a compiler
defect, interim wherever it can fire. That makes `rcKindOf(T)` a
compile-time fact everywhere, which the whole design needs.
Ruling: AGREED (owner, 2026-12-17): every live generic body is a specialisation,
with the emission-time internal error as the guard.

## Appendix A. Defects noticed (not fixed; re-search before filing)

A1. The ratchet's raw-site metric counts comment mentions: 37 of 427 are
outside comments, and all 37 are `declareC` string literals, so the same
counter with literals stripped reads 0. See 1.1, 1.6 and Q5. The f-ratchet
brief's "comments and string literals stripped ... expect about 37" follows
revision 1's loose wording and cannot be satisfied: strip comments only.
Tier: MEASURED.

A2. String temporaries of a call leak when a later argument throws.
`probes/e01_str_temp_throw_arg.bzl`: 7,290 bytes in 400 allocations over 200
iterations; the non-throwing control is clean; the function-value twin is
clean. Decision site: the call site releases a producer argument after the
call on the normal edge only. Closed by step S3. Tier: MEASURED (and
re-measured by the reviewer). No existing issue found by the reviewer;
adjacent #5281.

A3. A function-typed local live across `yield` leaks when the enumerator is
abandoned. `probes/i02_iter_fn_local_abandoned.bzl`: 15,200 bytes in 600
allocations over 200 abandoned enumerations; drained control clean; string
twin clean. Closed by step F2. Tier: MEASURED (and re-measured by the
reviewer). Adjacent #9090 (the PARAMETER's frame reference), not the local.

A4. Bare-`T` positions leak at a runtime-managed substitution.
`probes/t01_generic_bareT_string.bzl` (398 allocations in my two runs, 400
in the reviewer's) and `t02_generic_bareT_fn.bzl` (300); output correct. The
probes mix a generic class field, a generic method join and a setter; the
leaking sub-shape was not isolated. Existing: #4980 (OPEN, bare-`T` field at
`T = string`), #9239. Closed by G1 and G2. Tier: MEASURED.

A5. Member access on a fresh record temporary releases nothing. The
reviewer's `a5_temp_member_read` (`Mk(i).S.Length`, two string components),
re-run by me: 15,980 bytes in 800 allocations. (Revision 1 cited the fnrec
lane's `s01` at 400 allocations; its source is in that lane's directory, not
in my `probes/`.) QUOTED from the fnrec handback: `s02`, `s03`, `s04`, and
"no discharge site" for the function-component twins. Closed by F3 and S7a.

A6. `classifyFreshValueShapedTemp` has no function-component kind, and
`emitDiscardedValueShapedTempRelease` never sets `recordClosureFields`.
Tier: QUOTED (fnrec handback), consistent with the names I read.

A7. By its own comment, `armStringLocalRefcount` releases nothing in a body
the collector did not walk (a destructor body, an expression-bodied lambda, a
`finally` replayed by an iterator's `Dispose`), and an "escaping" borrow-bound
string local is retained and never released. These are leaks by design of the
current scheme. Closed by S4a. Tier: MEASURED (read), not probed. Design
debt; no issue needed.

A8. WITHDRAWN as a defect. Revision 1 said a record copy never retains its
string fields because `emitRecordStringFieldRetains` does not exist.
`emitRecordStringFieldRetains_impl` exists with 9 call sites (and the choice
and inline-array `_impl` twins). The true statement is in 1.6 item 10: the
copy rule differs by position (retained into an element, an environment, a
dictionary; bit-copied for a plain local copy and a by-value argument). Do
not file.

A9. `bz_string_retain_unless_dead` and its tombstone table
(`bz_string_track_deaths`) make a retain of an already-freed string a no-op:
a run-time workaround for a dangling +0 alias. It has 0 mentions in
`src/codegen`; its one caller is in the runtime's collection code. It
retires with the container work (step S5b), not with S4. If it still has a
caller after S5b, that caller is a case the design missed. Tier: MEASURED.

A10. Escape verdicts are part of the module artifact (`valueParamNonEscapeMask`,
`receiverNonEscaping`): a callee body change can change a caller's release
decision in another module. Tier: MEASURED (read); no failing program built.

A11. Lane G tracks ownership by `llvm::Value*` identity (`protoTempVals_`). A
phi, cast or select loses the association and the value is retained instead
of forwarded; phis have a special case (`freshFnJoin_`). Tier: MEASURED (read).

A12. A temporary slot in a state-machine body reaches the frame only if its
site pushed onto `asyncHandlerSpillSlots_` (63 push sites; revision 1 said
"about 40"). A site that forgets reads a dead alloca after resumption. Tier:
MEASURED (count only).

A13. `scripts/shared_build.sh path` has no published build for the `r30-c1`
tip `6eb9781cc327` (nor for the later tips), so the brief's probe recipe
fails as written. The nearest published build, `15b662259289`, is
source-identical to `6eb9781cc327`. Tier: MEASURED.

Found by the review, re-run by me (`probes/out-rev/`), all MEASURED on
`15b662259`:

A14. A local read as a call argument dangles when a nested call in a later
argument overwrites it through `out` / `ref` (`h2`, `h6`; function twin
`h7`), or when an `await` in a later argument resumes an async lambda that
assigns it (`h10`): heap-use-after-free. FILED by the coordinator as #10762.
Rule P1.

A15. A field read dangles when a later operand overwrites the field: as a
call argument (`h5`, which is #9820) and as a comparison operand (`h9`,
recorded by the coordinator as a comment on #9820). Rule P2.

A16. A block-bodied virtual method of a generic class at `T = string`,
returning a parameter, segfaults on a truncated pointer (`g1g`, `g1i`; the
reviewer also saw `refcount over-release (string)` on `g1i`). A method
reference to the same method segfaults the same way (`g3`; round 2). FILED by
the coordinator as #10763 (`g3` not yet on it as far as I know). Cause by reading: the call falls through to the
vtable's erased template body (2.6). The comment on
`emittingGenericTemplateBody_` ("the template is never the call target")
is false on that path.

A17. `Dictionary<string, string>.Add` with a duplicate key leaks the string
value on its throw path (`c1d`: 10,290 bytes in 400 allocations over 200
throws; function twin `c1c` clean). #3870 (CLOSED) was the key argument. Not
filed as far as I know. Rule P5, step S5b.

A18. Overwriting a record-typed field never releases the displaced record's
strings (`h11c`: 400 allocations; `h11`: 800). It is also what keeps `h11`'s
fixed receiver alive today. Step S7a; not filed as far as I know.

A19. An iterator's `finally` that reads a string local and calls a closure
over it prints the right total when abandoned but leaks 1,000 allocations
(`c2`). Same class as A3.

## Revision log (revision 1 to revision 2)

Each finding of `rev-f-design.review.md` and what changed. Every probe the
review cites was re-run by me on build `15b662259` (`probes/out-rev/`), and
every count it corrects was re-measured on the staging tree; all reproduced
except where noted.

| Finding | Change |
|---|---|
| H1 Borrowed-local rule false | 2.5 rule P1: a local read is Borrowed only for a stable local over the full expression (not captured; no `ref` / `out` naming it or its aggregate anywhere in the full expression, nested calls included). The term is spec 7.4's. `fromSlot` became `slotRoot` and passes through joins (2.3) and component reads (2.3, 2.7). `FullExprScope` does the scan (2.4). The sibling conversion in `buildOrderedArgs` is gone. |
| H2 peepholes | 2.5 rule P2 and section 6: "comparison operand" dropped; "direct callee" conditioned on the siblings AND then withdrawn for heap-loaded callees, because the invoked body can overwrite its own slot (my probe `h12`); one peephole remains, stated as a sibling analysis. `h5` / `h9` cited as Q1's evidence. |
| H3 deferred-activation frames | 2.5 rule P3 and the position table; 1.6 item 11 lists the helpers; P0.2 must not touch them; F2 and S4a re-express them; section 5 rule 4. |
| H4 `return local` | 2.5 rule P4; section 5 rule 3; S4a; section 6. |
| H5 release-and-null | 2.4 invariants 1 to 3, from P0.1; section 5 rule 2. |
| H6 teardown order | Section 5 rule 4: pending `finally`, owned-tier disposals, rc slots, frame. F2. |
| H7 forward at most once | 2.2 (`CleanupHandle::id`), 2.4 (`CleanupState`, `CleanupBranchScope`, invariant 4), P0.1, section 7 item 9, B3. |
| H8 throwing storing helpers | 2.5 rule P5 and `passToStoringHelper`; P0.5 table 3; F5a, F5b, S5a, S5b; Q12. |
| H9 generic bodies | 2.6 rewritten: the virtual fall-through to the erased template is named, the precondition stated; P0.5 table 4; new step G1; Q14. Confirmed by reading: NOT every live body is a specialisation today. |
| Order: S7c needs B2 | The string referent of `ObjectView` moves into S7c (needs F4); B2 adds only the box referent. |
| Order: bare-`T` unscheduled | New steps G1 (function substitutions, virtual path) and G2 (string and box). |
| Order: S1 beside F | Withdrawn. S1 is serial; it may sit between two F steps. The preamble of section 4 says the campaign is serial. |
| Order: not one lane each | F5 split in three, S4 in two, S5 in two. 24 steps became 30. |
| Order: P0.5 too narrow | P0.5 now has four tables and gates F3, F5a to F5c, G1, S4a, S4b, S5a, S5b, S7a, B2. |
| Order: unscheduled sets and flags | `classCallResultWithRecordFieldEligible_` and `valueLikeChoiceStrReleaseEligible_` in S7a; the three dict-entry sets and the two missing flags in S7c. |
| 1a two `Disposal` flags | 1.1: 86 registrations over 17 flags; section 0; S7c. |
| 1b the 26 sets by tier | 1.6 item 1: 17 rc, 9 stay; counter floor 9. |
| 1c `leaksAtLeast` | Section 4 flip-surface table: 8 pins, 14 "leak present" assertions, 148 residue rows of `sanitizer_leak_exempt.txt`; section 7 item 10; Q7. |
| 1d raw sites and literals | 1.1, the counter table in 1.6, Q5, A1: raw sites strips comments only (37; 0 with literals stripped); all other counters strip both. |
| 1e the two K predicates | Reclassified: retire in the rc role, residual Q8. Totals are now 44 retire / 26 keep / 11 artefacts. `isTypeParamReturnCall`, `mintedBareTypeParamResult` and the async parameter helpers are in 1.6 and scheduled. |
| 1f A8 wrong | A8 withdrawn; 1.6 item 10 lists the six `_impl` helpers; "differs by position". |
| Coexistence 1 (Q4) | Q4: bump `kProducerContentRevision` at F3, S4b, S7b; no new field. |
| Coexistence 2, 3 | 3.2: `corrective` is per consumer family on the guard; the adapter's belief is the producer predicate only; set-based consumers stay uncorrected. S2 is per family. |
| Coexistence 4 | P0.4 is scheduled with no other lane in flight. |
| Q10 overstated | Q10 now names the step per issue. |
| Missing questions | Q11 (the UAFs are already filed: #10762, #9820 comment, #10763), Q12, Q13, Q14 added. |
| Appendix re-measurement | A4 (398 / 400), A5 (reviewer's probe, 800), A9 (runtime caller; retires at S5b), A12 (63 sites); A14 to A19 added. |

Not changed, on purpose: the architecture of sections 2.2 to 2.4 and 2.7
(the review found no hole in it), the result register and census of
section 3, and Q2, Q3, Q6.

Length: revision 2 is about 2,100 lines against the brief's "about 1,500".
The added 600 are the rules, probes and steps the review asked for.

## Revision log (revision 2 to revision 3)

Round 2 of the review gave revision 2 ACCEPT-W-NOTES. Its notes, and nothing
else, are folded in here. Its four new probes (`h14`, `g3`, `g3b`, `g2`) were
re-run by me on build `15b662259` (`probes/out-rev2/`); all four reproduce.

| Round-2 note | Change |
|---|---|
| R2.3 the kept peephole admits `Use(h.S, i)`; the callee can overwrite the field while the argument is live (`h14`: clean today at 25590, a use-after-free under revision 2's peephole) | 2.5 rule P2 now has two conditions: (a) every use of the loaded value is a listed non-storing runtime primitive and the value is never passed to user code; (b) the sibling condition. `h13`'s `Use(h.S, i)` row is no longer admitted; its comparison row is. `h14` added to the probe table. Section 6's bullet, 2.7's record-receiver bullet and the section 7 hazard list follow. |
| R2.4 G1(a) covers one entry; a method reference to a virtual generic method is a second (`g3` SEGV; `g3b` and `g2` clean) | 2.6 names the method-reference / thunk entry; P0.5 table 4 lists it; G1(a) names both entries and takes `g2` / `g3b` as controls; Q11 and A16 say `g3` belongs on #10763; Q14; section 7. |
| R2.4 "enforced" needs a mechanism that outlives G1 | 2.6 and G1: an emission-time internal error, in every build type, whenever a call or thunk targets the erased template at a substitution whose storage type or `rcKindOf` differs from the placeholder's. |
| R2.4 "fail to compile" is a new rejection of legal programs | 2.6, G1, Q14: withdrawn as a design option. It is an interim internal error (a compiler defect, tracked by #10763) until the dispatch lands. |
| R2.1 H6: a replayed `finally` that throws during teardown | Section 5 rule 4: steps (iii) and (iv) still run on that edge. F2's risk line; section 7. |
| R2.1 H4: the last-use move of section 6 | Section 6: it keeps P4's exclusions (`slotRoot` is that local, not captured, no `finally` can still run, never a parameter). |

Not done by this lane: posting `g3` on #10763. This lane edits no issue; the
note records that it should be added.

## Revision log (revision 3 to revision 4)

The owner assessed revision 3 in a comment on #9543 (2026-12-17): the 14
recommendations are agreed, three with a condition, and one gap is named.
Only those are folded in; no rule, step, count or probe changed.

| Item of the assessment | Change |
|---|---|
| The gap: proposal 0216 not cited | Section 4, Phase B: new paragraph *Ground and sequencing: proposal 0216* (what it rules, its decisions Q2, Q3, Q4, Q6, how its section 9 lines up with B2 and P0.5 table 1). B1 and B2 name it as their ground. MEASURED: 0216 is `accepted`, not graduated, on the staging tree at `4f8b07102`. |
| Sequence B with or after 0216's graduation | Phase B paragraph (the mechanical check before B1: `Status` `superseded`, spec 28.9 carries *Held while referenced*, commits cite the spec), and "Order and dependencies" (one dependency outside the code; the campaign pauses and does not reorder). |
| Does 0216 bear on S7c's `Object`-string referent? | Yes (0216 Q2 covers a `string` at an `Object` or interface location). Said in S7c and in the Phase B paragraph: the part of S7c that adds a hold at such a location falls under the same condition, with its consequence for S8; the inline-array and dictionary-entry parts do not. F4's function referent is noted as existing behaviour, with what was not measured. |
| Q7, with a condition | Q7's ruling line; section 4 flip-surface note; section 7 item 10 (run the stale-exemption check once, baseline it, then gate). |
| Q11, with a condition | Q11's ruling line: three checkable conditions (a retain at the read site under P1 or P2; no new shape predicate or walker; no Q5 counter rises). |
| Q13, with a condition | Q13's ruling line and P0.5: a `readonly` static read from several domains is the third cross-domain probe. |
| Q1 to Q6, Q8 to Q10, Q12, Q14 agreed as written | Each question in section 8 ends with "Ruling: AGREED (owner, 2026-12-17)"; the section heading and a status paragraph say all are answered; two "asks the owner" sentences in 2.5 and 2.6 updated. |

## Appendix B. Files of this lane

Under `/var/tmp/bezel-scratch/r47-f-design/`: `design-note.md` (this note);
`work/inv.txt` (definition and code consumers of each of the 81 identifiers),
`work/pred-all-idents.txt`, `work/returns-by-fn.txt`, and the scripts
`work/index.py`, `work/inv.py`, `work/spans.py`; `probes/*.bzl` with
`probes/out/` (compile logs, stdout, ASan stderr of the 12 probes of
revision 1); `probes/out-rev/` (my re-runs of 22 reviewer probes, whose
sources are in `/var/tmp/bezel-scratch/rev-f-design/probes/`, plus my `h12`
and `h13`); `probes/out-rev2/` (my re-runs of the four round-2 probes);
`design-note.v1.md`, `design-note.v2.md` and `design-note.v3.md` (revisions
1 to 3; revision 3 is the one the owner assessed).
