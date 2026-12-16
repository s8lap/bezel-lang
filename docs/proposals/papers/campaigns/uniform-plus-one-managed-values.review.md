# Non-author review: #9543 managed-value design note (r47-f-design)

Reviewer: rev-f-design (Claude Opus 5.5, read-only). Date 2026-12-17.
Under review: `/var/tmp/bezel-scratch/r47-f-design/design-note.md` (1,505 lines), base `r30-c1` @ `6eb9781cc`.
Method: `git archive 6eb9781cc src` into `/var/tmp/bezel-scratch/rev-f-design/base/`, my own comment/string
stripper (`strip.py`) and brace-depth function mapper (`fnmap.py`), written independently of the lane's
`work/*.py`. Probes ran on the published shared build `15b662259` (`--sanitize=address`, `detect_leaks=1`),
the same compiler the note used; staging tip `2fd6525d5` and `6eb9781cc` have no published build.
Scratch: `/var/tmp/bezel-scratch/rev-f-design/`.

## 1. MEASURED claims, re-measured

| Claim | Note | Mine | Agree? |
|---|---|---|---|
| predicate identifiers (ratchet grep) | 81 | 81 | yes |
| walkers / policies (ratchet grep) | 11 | 11 (same names) | yes |
| raw `bz_{string,closure,box}_{retain,release}` mentions | 427 (425 with `\b`) | 427 / 425 | yes |
| of which code (comments stripped) | 37 (19/4/5/3/5/1) | 37, identical per-symbol split | yes |
| wrapper call sites | 547 in 139 functions | 553 matches minus 6 in-class definitions = 547; my mapper attributes them to 139 buckets and the top-10 list is identical (`tryLowerCollectionInstanceCall` 66, `lowerStmt` 42, `lowerLambda` 23, `lowerExprInner` 23, `emitDisposals` 21, ...) | yes |
| `Disposal` rc-flag registrations | 81 over 15 flags | 81 over the same 15 flags (each matches) | yes, but the flag list is incomplete (1a) |
| `*Eligible_` sets | 26 | 26 | yes, but see 1b |
| consumer functions `isPlusOneStringProducer`/`Under` | 76 | 76 buckets (189 calls) | yes (±2: my mapper puts 5 in-class calls in one bucket and counts the predicate's self-recursion) |
| consumer functions `isPlusOneClosureProducer`/`PeelingBang` | 48 | 48 buckets | yes (same caveat) |
| `leaksAtLeast` uses | 62 | 62 mentions | the NUMBER agrees; its READING does not (1c) |
| `assertNoLeak` | 1,069 | 1,077 occurrences | close; not load-bearing |

### 1a. Two rc `Disposal` flags are missing from the 81
`Disposal::dictEntryKeyReleaseDeferred` (4 registrations; its declaration comment: "GEP field 0 +
bz_string_release before the cell free") and `Disposal::dictEntryForReleaseInFlightKey` (1 registration,
assigned from a bool, so a `= true` grep misses it) are string releases. Real total about 86. Neither is
scheduled for retirement by any step (S7c names the dict-entry predicates, not these flags).

### 1b. The 26 sets mix tiers, and 8 of them are in no step
10 of the 26 are owned-tier or capture-cell sets that this campaign KEEPS (`cellFreeEligible_`,
`borrowingArrayFreeEligible_`, `dictLiteralFreeEligible_`, `setLiteralFreeEligible_`, `groupingFreeEligible_`,
`groupByToArrayFreeEligible_`, `takeCurrentDictFreeEligible_`, `dictMaterializerFreeEligible_`,
`literalTreeAggregateEligible_`, and arguably `classCallResultWithRecordFieldEligible_`). So the proposed
`eligible_sets` counter has a floor of about 10, not 0; the note should say so or the ratchet lane will
read a stalled counter as stalled work. Rc sets that NO step names: `dictEntryKeyReleaseEligible_`,
`dictEntryValueReleaseEligible_`, `dictEntryKeyReassignReleaseEligible_`, `valueLikeChoiceStrReleaseEligible_`,
`classCallResultWithRecordFieldEligible_` (string-release suppression for a class local holding a record
field; set by `lowerLocalDecl` and by `collectRecordCallResultReleaseEligible`). The §1.6 item-1 list also
names `closureEscapingScopeEndRelease_`, which does not match `*Eligible_` (the count is right, the list
is not the 26).

### 1c. "62 `leaksAtLeast` uses pin a known leak" (§4 baselines, Q7) is wrong
Of the 62 mentions, about 10 are per-file helper DEFINITIONS (`bool leaksAtLeast(...)`), most of the rest
are comments, and only about 10 are assertions, 2 of them `EXPECT_FALSE(leaksAtLeast(...))` (an
absence check). Known-leak pins through `leaksAtLeast` number about 8. The note misses the surface that
matters much more for row flips: `scripts/gate/sanitizer_leak_exempt.txt`, 177 rows, of which 148 are
`status:residue` (each citing an OPEN tracker) and 1 `status:defect`. A step that makes a residue row
clean does not turn the gate red (no stale-exemption check exists in `scripts/gate/sanitizer.py`), so
without a rule the exemptions and their 148 trackers rot silently. About 14 more rows assert a
`LeakSanitizer` report is PRESENT (`find("...LeakSanitizer") != npos`). Q7 and the per-step row-flip
accounting must cover all three surfaces.

### 1d. A finding about the ratchet lane's brief, caused by the note's wording
§1.1 says the 37 code mentions are "the `declareC` string literals". The f-ratchet brief's correction then
asks for raw_sites with "comments and string literals stripped ... expect about 37". MEASURED: with string
literals stripped, raw_sites is **0** (every code mention is a `declareC("bz_...")` literal). The ratchet
must strip comments only for that counter, or count `declareC` literals. Tell the ratchet lane.

### 1e. Predicate classification: sampled 18 RETIRE and 14 KEEP, read each one's code

RETIRE, read and agreed (each decides a retain/release of a string, function value or box, or caches
such a verdict; none gates a `diagnostics().report`): `isBoxBorrowPinSource`, `isBuiltinCollectionElementBorrowCall`
(`Peek` on `Stack`/`Queue`), `isFreshTempStringFieldRead`, `isConsoleNonRetainingArg`, `isSequenceEqualSpanNonRetainingArg`,
`isPlusOneBoxProducer`, `isFreshStringMember` (both static copies), `isClosureSlotProducer`, `isFreshClosureCellArg`,
`isNonEscapingCallArg` (inside `ParamEscapeWalker`), `isMixedConditionalBorrowArm`, `isAllBorrowConditionalOverFormal`,
`isFreshRecordConstructionOfExactType` (its `emitOwnedFieldDisposals` consumer only gates `emitRecordStringFieldReleases`),
`isFreshChoiceCaseConstruction`, `isFreshInlineArrayLiteralFactoryCall`, `isProvablyFreshRecordFactoryMethod`,
`isFreshDictEntryCtorLocal`, `isFreshDictEntryKeyReleaseTerminalLocal`.

KEEP, read and agreed (owned tier or type fact): `isDrainedEntryOwnedProducer`, `isFreshOwnedClassProducer` (wraps
`common::isFreshOwnedClassProducer`, shared with sema), `isFreshValue` (move-only forwarding), `isOrderedBorrowCallResult`,
`isBorrowingArrayLiteralLocal`, `isFreshOwnerlessArrayMaterializerExpr`, `isUnboundOwnedBorrowingArrayCallExpr`,
`isFreshOwnedClassArgProducer`, `isFreshGroupingTerminalLocal`, `isFreshTakeCurrentBuiltinArrayLocal`,
`isFreshTakeCurrentDictBackedLocal`, `isBorrowingArrayHead`, `isBorrowingListInterfaceName`, `isBorrowingSetRecv`.

Admission check (the amended plan's rule). No predicate in either bin decides admission. I checked it two ways:
(1) none of the 81 is read outside `src/codegen` except through `common::` facts that stay; (2) a window scan of
all 249 `diagnostics().report` sites in codegen finds no report gated by an rc predicate, walker or `*Eligible_`
set within 12 lines. The module masks (`valueParamNonEscapeMask`, `receiverNonEscaping`, `refParamStoreMask`) are
read only by codegen through `refstore::`, never by sema. So retiring the R set cannot change which programs compile.

Two classification notes, neither blocking:
- The 2 `K` rows are mis-described. `isCallBoundedClosureArgPosition` does not read `MethodOwnership::callBoundedScan`;
  it RE-DERIVES the §28.14 shape from the AST (its own comment calls it "the THIRD spelling-level gate on the same
  decision"), and `isAsyncCallBoundedArgPosition` reads `calleeFrameHoldsClosureParam`, a codegen type check. Both
  decide closure release / capture-cell placement: they are R predicates with a Q8 residual, not sema readers. The
  R43 census (issue comment of 2026-11-27) had them in its retire list for lanes D/F; the note silently moves them to
  KEEP. Say which.
- Producer predicates the name pattern misses (§1.6 item 3) also include `isTypeParamReturnCall` and
  `mintedBareTypeParamResult` (the bare-`T` mint rules, #9112 / #9007), and the async frame's param helpers
  `emitAsyncStringParamRelease` / `emitAsyncClosureParamRelease` and `emitTypeParamClosureCtorArgReleases`. None is
  scheduled.

### 1f. Appendix A8 is wrong as stated
`emitRecordStringFieldRetains` does not exist, but `emitRecordStringFieldRetains_impl` does and has 9 call sites
(element stores in `LlvmBackend_Layout.cpp`, closure env copies in `LlvmBackend_Exprs.cpp`, the dictionary arm in
`LlvmBackend_Calls.cpp`, nested records in `LlvmBackend_Disposal.cpp`, and others). Likewise `emitRecordStringFieldReleases_impl`,
`emitChoiceStringFieldRetains_impl`/`Releases_impl` and `emitInlineArrayString{Retains,Releases}_impl`. So "a record copy
bit-copies its string fields and takes no reference" is true only for SOME copy positions (a plain local copy and a
by-value argument), not for all. §1.6 item 10's list of nine helpers is incomplete (it should list the `_impl` six too,
P0.3 rewrites all of them), and A8's "two copy rules by leaf kind" should be restated as "copy rules differ by
POSITION". A8 is not new issue material as written.

## 2. Soundness of the API (§2, §3, §5)

Probe sources and ASan outputs: `/var/tmp/bezel-scratch/rev-f-design/probes/` (`run.sh` compiles with the shared
`15b662259` `bezelc --sanitize=address` and runs with `detect_leaks=1`; 200 iterations unless said). All the programs
below compiled, so they are admitted.

### H1 (BLOCKING). §2.5's hazard rule is false: a plain local CAN be overwritten inside a full expression in ways other than "the same call passes it by `ref`/`out`"

The note: "A plain local can be overwritten inside a full expression in exactly one way: the same call passes it by
`ref` or `out`." It then gives `fromSlot` Borrowed reads +0 except when THE call has a `ref`/`out` argument. MEASURED
counterexamples, all legal:

| Probe | Shape | Today on `15b662259` |
|---|---|---|
| `h2_nested_out_overwrites_borrowed_local` | `Use(s, Fill(out s, i))`: the `out` is in a NESTED call in a later argument | **heap-use-after-free** in `Use` (freed by `Fill`'s store) |
| `h6_nested_ref_overwrites_borrowed_local` | `Use(s, Bump(ref s, i))` | **heap-use-after-free** |
| `h7_fn_nested_out_overwrites_borrowed_local` | function-value twin: `Use(f, Fill(out f, i))` | **heap-use-after-free** (lane G's own scheme has this hole) |
| `h10_await_captured_local_written` | `Use(s, await w())`, `w` an async lambda that assigns the captured `s` while the caller is suspended | **heap-use-after-free** (freed in `bz$asynclam$0$Resume`, read in `Use`) |
| `h1_captured_local_written_by_callee` | `Use(s, lambda() => do s := ...; end)`, `Use` invokes the closure, then reads its first parameter | clean today (output 5690, correct); under the note's rule as written, `s` is a `fromSlot` Borrowed local read and this becomes a UAF |

The sibling rule in `buildOrderedArgs` does not see any of these: h2/h6/h7 have no `ref`/`out` in the outer call, and
h1/h10 have none at all. The design keeps three of today's UAFs and can add the h1 class. The fix to the note is a
rule, not a new mechanism: a local read may be Borrowed only if (a) the local is not captured by any closure (a
captured local lives in a cell; its read is a capture-cell read and is Owned, in the declaring body too), and (b) no
`ref`/`out` argument naming it (or, for an aggregate local, naming the aggregate whose component is read) appears
ANYWHERE in the same full expression, nested calls included. Otherwise Owned. `fromSlot` must also propagate
through a join and through a component read of an aggregate local (`Use(r.S, Reset(out r))`; #10656 and #10524 are
that shape for function components).

### H2 (BLOCKING). The proposed peepholes include a shape that is a UAF today
§2.5 and §6 list "an operand of a comparison" and "the callee of a direct call" as reads where "nothing can intervene",
"local, no analysis". MEASURED:
- `h9_compare_operand_field_overwritten`: `if h.S = h.Next(i) then ...`, `Next` overwrites `h.S`: **heap-use-after-free** today.
- `h5_field_read_then_callee_overwrites`: `Use(h.S, h.Reset(i))`: **heap-use-after-free** today (this is #9820).
- `h8_fn_field_callee_arg_overwrites`: `h.F(h.Reset(i))`, `Reset` overwrites `h.F`: clean today (output 20300, the old
  closure is called and alive), so today's code retains here; the peephole as written would remove that retain.
- `h11_record_receiver_field_overwritten`: `h.Rec.LenAfter(h, i)` where `LenAfter` overwrites `h.Rec` and then reads
  `S`: output correct (5690, the fixed receiver of §9.4 v0.361) and no UAF only because the displaced record's strings
  are never released (leaks 800 allocations; the plain overwrite `h11c` leaks 400). Once S7a/F3 release displaced
  leaves, a no-retain receiver peephole turns this into a UAF.

h5 and h9 are the strongest evidence FOR Q1's retain-on-load default; the note should cite them. But the peephole
condition must be "no operand evaluated after this load, in the same full expression, can run user code or store"
(no call, no `await`, no closure invocation), which is an analysis of the siblings, not "local, no analysis".

### H3 (BLOCKING). Deferred-activation bodies: "+0 guaranteed by the caller for the whole call" does not hold for async and iterator callees
The position table says a by-value parameter is +0 and "nobody" retains. An async method returns to its caller at its
first suspension and an iterator body runs after the call returns, so the caller's K8 boundary releases a temporary
argument while the frame still reads it. Today this is handled: `h3_iterator_param_temp_arg` (`Each(i.ToString() + "...")`
then enumerate) and `h4_async_param_temp_arg` (`await Len(i.ToString() + "...")` with a `Task.Delay` inside) are clean
and correct, because the frame takes its own reference (`emitAsyncStringParamRelease`, `emitAsyncClosureParamRelease`,
#2609's iterator frame hold). The note must state the rule (a state-machine frame STORES every managed parameter and a
managed-leaf value receiver: `retainForSlot` at frame construction, released at frame teardown) and list those helpers
in the inventory; otherwise P0.2/F2 can delete the only thing that makes h3/h4 safe.

### H4. `return local` forwarding out of the slot breaks a crossing `finally` and a capturing closure
S4: "`return local` forwards out of the slot"; §5 rule 3: "A `return e;` forwards `e` into the return slot ... before the
crossing `finally` bodies run". `c3_return_local_finally_reads_it` (`try return s; finally Total := Total + s.Length;`
and the variant where the `finally` calls a closure that captured `s`) is correct and clean today (7380 / 7380). If
forwarding nulls `s`'s slot (or its cell) before the `finally` runs, the `finally` reads null. Rule needed: move out of a
local only when no `finally` is crossed and the local is not captured; otherwise copy (retain).

### H5. Cleanup at most once: "release nulls the slot" must be an invariant, not a flag
The null-slot drop flag works only if every rc cleanup nulls its slot after releasing. Today that is
`Disposal::nullSlotAfterRelease`, opt-in. Three places need it unconditionally: (1) a join arm's cleanup slot that the
OTHER arm never stored keeps the previous loop iteration's pointer, and the K8 end releases it again; (2) §5 rule 4
releases every rc slot at frame teardown, so a temporary released at its normal K8 end on an earlier iteration and
not nulled is released twice; (3) a `while` condition / guard re-entered each iteration (K8.2). State it in §2.4 as an
invariant of `pushCleanup`, and forbid `unwindOnly`, `releaseOnUnwindOnly` and `closureReleaseSkipOnUnwind` on rc
cleanups from P0.1 on (the note only says "the migration should end with none").

### H6. Teardown order is unspecified
§5 rule 4 releases every rc slot of an abandoned frame "unconditionally" and leaves `smIterCleanupAtState_` to replay
`finally` bodies. `c2_iter_finally_reads_local_abandoned` (a string local and a closure over it, read in the iterator's
`finally`, consumer `break`s) prints the right total today (7380), so the replayed `finally` reads the locals. The rule
must say: replay the pending `finally` bodies first, release the rc slots after. (Today that probe also leaks 1000
allocations: the closure local, consistent with A3; the `finally` does not change A3's class.)

### H7. "A transfer cannot be done twice" is not enforced by the API
`ManagedValue` is copyable and `deactivateCleanup` is a run-time null store. Two consumers that each `forward` the same
Owned value (two copies, or one copy forwarded on two paths that later merge) both get the pointer with one +1 between
them: an over-release. Nothing in §2.2–2.5 rejects that at emission time. The SIL model the note cites asserts on
forwarding a dead cleanup. Add an emission-time state per cleanup (active / dead, saved and restored across branches)
and make `forward` assert it is active and mark it dead; the census assertion mode in B3 should include it.

### H8. Forwarding into a consuming runtime helper that throws
The design has `retainForSlot` for container stores, but the container stores are runtime calls (`bz_array_set_disposing`,
dictionary add) that can throw after taking the value. MEASURED `c1d_dict_add_dup_throws_local_nocatchread`: a string
LOCAL added with a duplicate key (`d.Add("k", v)`, caught) leaks 400 allocations over 200 throws today (a 32-byte
object plus the string). The function-value twin `c1c` is clean. The note needs a contract: a runtime helper that
receives a +1 consumes it on every exit, its throw path included, or the forward happens only after the helper
succeeded. `retainForSlot(slotAddr, ...)` also cannot express these stores at all (they take a container and an index
or key, not a slot address, and release the displaced element inside the runtime); F5/S5 need a container variant.

### H9. Generic bodies are not all monomorphised
§2.6 rests on "Generics are monomorphised ... `emittingGenericTemplateBody_` marks the dead template". But
`emitVirtualGenericDispatch`'s caller says the dispatch "returns null rather than guessing ... and control then falls
through to exactly today's path", and the layout-identity test (`instanceLayoutDiffersFromErasedTemplate`) keeps the
vtable path for some instantiations. MEASURED `g1g_generic_virtual_local_arg`: `Picker<string>` with a block-bodied
`public virtual method Pick(a: T, b: T, c: bool): T` (returns a parameter), called with a heap string local: **SEGV on
an address that looks like a truncated pointer**; `g1i` (same, printing the result) aborts with
`refcount over-release (string)`; `g1f` with a literal argument and `g1e` with the method non-virtual are correct and
clean. Whatever the cause (erased template or a convention mismatch on the vtable path), §2.6 must name the virtual
path as a producer/consumer site and confirm that every LIVE body of a generic is a specialisation with a known
substitution. Related: #8908 (function-type instantiation, OPEN), #9921 (arrow body, CLOSED), #10478.

### What is sound
The core is right and I found no hole in it: ownership carried by the produced value, one cleanup stack walked by
every exit edge, null-slot drop flags, a full expression as a scope, the join rule, the position convention
(slots and returns +1, parameters +0) and the per-leaf aggregate plan. `e01`/`e02` (string temp leaks on the
exception edge, function twin clean) reproduce exactly (7,290 B in 400 allocations; clean), and they do show the
point. Releases cannot re-enter user code (§28.9: no runtime-managed value owns a class instance), so a release
inside `retainForSlot` cannot observe a half-written slot. Refcounts are already atomic (`bz_string_retain` uses
`__atomic_add_fetch`).

## 3. Coexistence (§3): can the tree stay green after every step?

Mostly yes, and the register / adapter / census design is the right shape. `BEZEL_DUMP_IR` exists
(`LlvmBackend.cpp`, prints the module to stderr), so the "corpus IR byte-identical" check of the neutral steps is
feasible. Findings:

1. **Q4 is not a flag day, but it proposes machinery that already exists.** `ModuleMetadata.hpp` already has
   `kProducerContentRevision` (currently 6): the loader rejects an artifact stamped with another revision, with a
   diagnostic naming the dependency and the remedy, for exactly "changes in the importer-visible codegen ABI". The
   recompile-the-world model (§2.8.5) is already the rule. So: no new "convention-version field"; F3, S4 and S7b each
   bump `kProducerContentRevision`. Nothing in the tree ships prebuilt artifacts (no `.bezel.meta` or `.o` is tracked),
   so the bump breaks nothing.
2. **S2 is a kind-wide switch.** It turns on the corrective adapter rows for every legacy string consumer at once (76
   functions). It is bounded by S1's triage, so it is not blind, but it is one behaviour change across the whole
   string tier. Row 2 ("Owned declared, legacy believes +0: park it") is safe only for a legacy consumer that RETAINS
   what it stores when it believes +0. String locals do (`armStringLocalRefcount`, #429: "EVERY string local an
   independent +1 ... A BORROW initializer is RETAINED"); the census must record the consumer function so that any
   storing consumer that does not is found before S2. Recommend switching the corrective rows per consumer family
   (the `LegacyOwnership` guard can carry the flag), not per kind.
3. **The adapter's "legacy belief" is not one predicate.** Several consumers decide from a walker set
   (`stringReleaseEligible_`, the `StringEscapeWalker` verdicts) rather than from `isPlusOneStringProducer(e)`. §3.2's
   table should say which belief the adapter computes and that set-based consumers stay uncorrected until their own
   step.
4. **P0.4 edits all 76 string consumer functions in one commit.** Fine for a single-owner campaign, but it is the step
   that conflicts with every other lane; schedule it when no lane is in flight.
5. **The tests side is under-counted** (1c): the leak-exempt list, not `leaksAtLeast`, is where flips accumulate, and a
   clean residue row does not turn anything red. Without a rule the 148 residue rows and their trackers go stale.

## 4. Migration order (§4)

1. **Inverted dependency: S7c needs B2.** S7c retires `collectObjectStringReleaseEligible`, `objectStringReleaseEligible_`
   and `mintObjectReturnStringRef` (a string held in an `Object` slot), but `RcKind::ObjectView` gains its string
   referent only in B2 ("Completes `RcKind::ObjectView` for the box and string referents"). Move the string referent
   of ObjectView into S7c (or before it), or move the Object-held-string retirements to B2.
2. **Unscheduled: the bare-`T` convention.** Q10 says #9239 and A4 are "subsumed by named steps", but no step changes
   the callee side of a bare-`T` return at a managed substitution or retires `isTypeParamReturnCall` /
   `mintedBareTypeParamResult` / `genericMethodReturnsRuntimeManagedString` (the last only in S8's delete list). Add it
   to F1 (function substitutions) and S4 (string), or give it a step. H9 (the virtual generic path) belongs there too.
3. **Unscheduled sets and flags:** `dictEntryKeyReleaseEligible_`, `dictEntryValueReleaseEligible_`,
   `dictEntryKeyReassignReleaseEligible_`, `valueLikeChoiceStrReleaseEligible_`, `classCallResultWithRecordFieldEligible_`,
   and the `dictEntryKeyReleaseDeferred` / `dictEntryForReleaseInFlightKey` registrations (1a, 1b).
4. **"S1 may start while F is in progress" contradicts the note's own rule** that steps editing a hot dispatch
   function run one at a time: S1 adds declarations at 150–250 producer sites inside `lowerExprInner`,
   `lowerCallDispatch`, `tryLowerCollectionInstanceCall`, the same functions F1 edits.
5. **Not one lane each.** S4 (every string slot kind plus returns: the string twin of lane G, which took 75 commits)
   and F5 (five container protocols plus runtime, with TaskResult already refuted three times) should each be split
   into 2–3 steps; S5 already admits a split. Realistic count about 28.
6. **P0.5's precondition list is too narrow.** It gates S4 and B2; it should also gate F3/S7a (by-value aggregate
   copies) and F5/S5 (container stores), since each turns a today-leak into a today-UAF when a sink is unpaired, which
   is exactly what the function-value flip measured.
7. Otherwise the dependencies are right: P0.3 before F3, F3 before S7a, F6 before the S flip, S8 before B, census
   zero before each delete step.

## 5. The 10 owner questions (§8)

| Q | Recommendation sound? | Note |
|---|---|---|
| Q1 retain on load | **Yes**, and stronger than the note says: h5 (#9820) and h9 are UAFs today that only this rule closes | the peephole list must drop "comparison operand" and condition "direct callee" on its siblings (H2); captured-local reads and locals named by a `ref`/`out` anywhere in the full expression must be Owned too (H1) |
| Q2 owned tier later | Yes | |
| Q3 per-leaf retain on aggregate copy | Yes | §9.4's fixed receiver (v0.361) makes every method call on a field-held record a copy: name that hot case in the perf list |
| Q4 artifacts | The policy is right, the mechanism already exists | bump `kProducerContentRevision`; no new field (§3 item 1) |
| Q5 ratchet | Yes, with corrections | raw_sites must strip comments only (stripping literals gives 0); `eligible_sets` floor is about 10; add the two missing `Disposal` flags |
| Q6 perf | Yes | |
| Q7 leak pins | The ruling is right, the scope is wrong | about 8 `leaksAtLeast` pins, not 62; add `sanitizer_leak_exempt.txt` (148 residue rows) and the ~14 "LeakSanitizer present" asserts; rule that a step making a residue row clean removes the row and narrows or closes its tracker in the same commit, and add a stale-exemption check |
| Q8 capture cells | Yes | the 2 `K` predicates belong to this residual |
| Q9 bare `T` +1 | Yes | §28.3 row 5 (v0.361): "at value/runtime-managed substitutions no borrow ... any other value carries no constraint" supports it |
| Q10 subsumption | **Overstated** | #9239 / A4 have no step (§4 item 2); h2/h6/h7/h10/g1 are not in the list |

Missing questions:
- **Q11.** Today's UAFs found by this review (h2/h6/h7 nested `ref`/`out`, h10 await + captured local, h9 comparison
  operand, g1 virtual generic): the R47 direction says a UAF "still gets a narrow fix". Narrow fixes now, or fold them
  into named steps with frozen red rows?
- **Q12.** The throw contract of a consuming runtime helper (H8): consume-on-throw, or forward-after-success?
- **Q13.** Concurrency. The issue's own "Atomicity" risk is not discussed. Retain-on-load of a field another task can
  write is a load-then-retain race; the note should cite the §30 rule that excludes such writers (or say which
  positions need a different read).
- **Q14.** Is a generic body ever executed through the erased template (H9)? It decides whether `rcKindOf(T)` is
  always a compile-time fact.

## 6. Appendix A, re-measured

| # | Re-measured | Existing issue (`gh issue list --search`, mechanism words) |
|---|---|---|
| A1 | yes, 37 of 427; and 0 with literals stripped (1d) | n/a (ratchet) |
| A2 | yes: 7,290 B in 400 allocations; `e01c` clean; `e02` clean | none found; adjacent #5281 (borrowed-arg pin not dropped on throw) |
| A3 | yes: 15,200 B in 600; `i02c` clean; `i01` clean | adjacent #9090 (iterator frame's ref on a function-typed PARAMETER stranded on abandonment), not the local |
| A4 | 400 allocations (note says 398) for `t01`; 300 for `t02`; outputs 690 / 10300 | #4980 (bare-`T` field at T=string leaks the old value, OPEN), #9239 |
| A5 | the lane's `s01_temp_member_read.bzl` is not in `probes/` (only its outputs); my own `a5_temp_member_read` (`Mk(i).S.Length`, two string components) leaks 15,980 B in 800 allocations | none exact; fnrec family (#10505, #10473) for the function components |
| A6 | consistent with the code: `Disposal::recordClosureFields` is set only in `lowerLocalDecl` (2 sites) | QUOTED in the note; fine |
| A7 | the comment on `armStringLocalRefcount` says "An ESCAPING borrow local is retained but NOT released — its +1 leaks". The "three unwalked bodies" sentence is in its body comment ("unanalyzed is a destructor body, an expression-bodied lambda, and a ..."; also `LlvmBackend_impl.hpp` near the eligibility sets). Confirmed as read | design debt, no issue needed |
| A8 | **wrong** (1f) | do not file |
| A9 | `bz_string_retain_unless_dead` has 0 mentions in codegen, comments included; its one caller is runtime-side (`bezel_runtime_collections.cpp`, defined in `bezel_runtime_refcounting.cpp`) | it retires with the container work (S5 / F5), not S4; restate the step |
| A10 | yes, masks read only by codegen via `refstore::` | n/a |
| A11 | yes, `freshFnJoin_` (5 code mentions) | n/a |
| A12 | 63 `asyncHandlerSpillSlots_.push_back/emplace_back` code sites, not "about 40" | n/a |
| A13 | yes: no published build for `6eb9781cc` or for the current tip `2fd6525d5` | n/a |

New issue material from this review (re-search before filing):
- h2 / h6 / h7: a local read as a call argument dangles when a NESTED call in a later argument overwrites it through
  `out` / `ref` (string and function value). Adjacent, not the same: #9725, #10656.
- h10: a captured local read as a call argument dangles when an `await` in a later argument resumes an async lambda
  that assigns it. None found.
- h9: comparison-operand twin of #9820 (`h.S = h.Next(i)`); file as a #9820 comment.
- g1: `Picker<string>.Pick` virtual, block body returning a parameter, heap string argument: SEGV / string over-release.
  Adjacent #8908, #9921, #10478.
- c1d: `Dictionary<string,string>.Add` with a duplicate key leaks the string value (400 allocations / 200 throws).
  #3870 (CLOSED) was the KEY argument.

## Verdict

The architecture is right, and the inventory is accurate where it is measured: predicates, walkers, raw mentions, wrapper sites,
`Disposal` registrations and `*Eligible_` sets all reproduce. The classification also passes the admission rule. Three things need a revision before the
owner sees the note, because a 24-lane campaign would build on them:
1. §2.5's hazard rule is MEASURED false (H1). Replace it with the captured-local / whole-full-expression rule, and
   restate the peephole condition (H2).
2. §2.4 / §2.5 / §5 must add the missing invariants: frame stores of managed parameters (H3); copy, not move, for a
   `return local` that crosses a `finally` or is captured (H4); release-and-null as an invariant (H5); `finally` replay
   before rc teardown (H6); an emission-time "already forwarded" check (H7); the consuming-helper throw contract and
   a container-store API (H8); the virtual generic path in §2.6 (H9).
3. Correct A8, the Q7 baseline (62 → about 8, plus the leak-exempt list), Q4 (use `kProducerContentRevision`),
   the S7c/B2 inversion, the unscheduled bare-`T` step, the unscheduled sets and flags, and the S1-in-parallel
   contradiction. Add Q11–Q14.

VERDICT: REJECT design-note

---

# Round 2: revision 2 of the design note (2,102 lines; v1 kept as `design-note.v1.md`)

Method: I read the revision log, then the revised text of §1.1, §1.6, §2.2–2.6, §4 (P0.5, F5a–c, G1, S4a/b, S7a, S7c,
B2, order), §5 rule 4, §6, §8 Q4/Q7/Q11–Q14, and Appendix A14–A19. I re-ran h12 and h13, the lane's two new probes, and
wrote three more (h14, g2, g3). All on `15b662259` (ASan, 200 iterations), in `/var/tmp/bezel-scratch/rev-f-design/probes/`.

## R2.1 Each round-1 finding, checked in the TEXT

| Finding | Resolved in the text? |
|---|---|
| H1 Borrowed-local rule | **Yes.** §2.5 P1 uses the spec's *stable local* (§7.4 v0.361, line "not mutably captured …, is not named by a `ref` or `out` argument in the region, and is not a parameter that binds the caller's storage": I checked the quote). It is sharpened to "not captured by ANY closure" and "no `ref`/`out` anywhere in the full expression, nested calls included". `FullExprScope(e, root)` does the scan. `slotRoot` passes through joins and component reads. The parameter case is covered too: a parameter that the body assigns, captures or passes by `ref`/`out` is promoted to a +1 slot at entry (§2.3 table, S4a). This replaces `retainAssignedStringParams`, which S4a retires. |
| H2 peepholes | Partly. The comparison operand is dropped and the callee is withdrawn (see R2.2). The one peephole kept has a NEW hole (R2.3). |
| H3 deferred activation | **Yes.** There is a position-table row, P3, §5 rule 4 ("parameter holds included"), and §1.6 item 11 lists the helpers. S4a retires `emitAsyncStringParamRelease` "as a separate emitter; the hold stays". |
| H4 `return local` | **Yes.** P4: move only if not captured and no `finally` is crossed; a parameter is never moved. §6's "move at the last use of a local in its scope" should say it inherits P4's two exclusions (a note, not a hole). |
| H5 release-and-null | **Yes.** §2.4 invariants 1–3 apply from P0.1, and the three edge flags are forbidden on `pushCleanup` cleanups. |
| H6 teardown order | **Yes.** §5 rule 4 runs (i) pending `finally` bodies, (ii) owned-tier disposals, (iii) every rc slot, (iv) the frame. Note: it does not say what happens if a replayed `finally` THROWS during teardown. Step (iii) must still run on that edge, or the frame's rc slots leak. One sentence is needed. |
| H7 forward once | **Yes.** `CleanupState` and `CleanupBranchScope` ("Forwarded on any path means Forwarded after the region"), invariant 4, and §7 item 9. This is conservative and sound: the runtime null flag still covers the path that did not forward. |
| H8 throwing helpers | **Yes.** P5 adds `passToStoringHelper` and `HelperContract`. The default `RetainsOnStore` means nothing needs undoing on a throw. P0.5 table 3 audits each helper. c1d is cited and filed as A17. |
| H9 generic bodies | Partly. §2.6 is rewritten honestly and the precondition is stated, but G1(a) enforces it on one entry path only (R2.4). |
| 1a / 1b / 1c / 1d / 1f | **Yes, all five.** 86 registrations over 17 flags, which matches my count. Sets are 17 rc and 9 stay, which matches mine once `classCallResultWithRecordFieldEligible_` counts as rc; the counter floor is 9. The flip-surface table has 8 pins, 14 leak-present asserts and the 177/148 leak-exempt rows, plus §7 item 10. raw_sites strips comments only (37; 0 with literals stripped). A8 is withdrawn, and item 10 lists the six `_impl` helpers. |
| 1e the two K predicates | **Yes.** They are reclassified as rc with a Q8 residual and drop their release role in F6. Totals 44 + 26 + 11 = 81. `isTypeParamReturnCall` and `mintedBareTypeParamResult` are scheduled in G1 (function arms) and G2 (string and box). |
| Order | **Yes.** S7c adds the string referent of ObjectView and needs F4; B2 adds only the box referent and needs S7c. The inversion is gone. S1 is serial. F5 is split in 3, S4 in 2 and S5 in 2. P0.5 has four tables and gates F3, F5a–c, G1, S4a/b, S5a/b, S7a and B2. The unscheduled sets and flags are now in S7a and S7c (checked by grep). |
| Step count | The order list has P0.1–P0.5 (5), F1–F6 with F5a–c and G1 (9), S1–S8 with S4a/b, S5a/b, S7a–c and G2 (13), and B1–B3 (3): **30**. |
| Q4 | **Yes.** It bumps `kProducerContentRevision` at F3, S4b and S7b, with no new field. |
| Q11–Q14 | **Yes.** All four are added. Q11 names the filed issues, and I checked them: #10762 and #10763 are OPEN with campaign labels, and #9820 has the h9 comment. It asks that each narrow fix be "the smallest instance of the rule", which is a good acceptance condition. Q13 cites §30.13/§30.14 and asks P0.5 to probe the two cross-domain slots (mutable statics, `Locked<T>` interior). |

## R2.2 The author's claim (1): the direct-callee peephole is WITHDRAWN. Correct and well-founded.
`h12_fn_field_self_overwrite`: `h.F(h, i)`, whose running closure assigns `q.F` and then reads its own capture `tag`. It
is clean and correct today (25,590 = Σi + Σ|tag|), so today's code keeps the callee alive across its own call. A
sibling test cannot see this, because the write happens inside the invoked body. Withdrawing the peephole, and not
conditioning it, is the right call, and the safe default is a retain for the duration of the call.

## R2.3 NEW HOLE: the one peephole kept has the same defect h12 found, through the argument position
P2 keeps one peephole: "the read may be Borrowed when nothing evaluated between the load and the last use of the
loaded value ... can run user code or store", and §6 says "no SIBLING evaluated after it". It names `h13`
(`Use(h.S, i)`) as "the shape it admits". In h13 the loaded value's use IS a user call. The callee runs user code
while the +0 argument is live, and by the convention a parameter is "+0, guaranteed by the caller for the whole call".
That is h12's reasoning applied to arguments. MEASURED, `h14_callee_overwrites_borrowed_field_arg`:
`h.UseAndReset(h.S, i)`, where `UseAndReset(a, n)` assigns `S` and then reads `a`. There are no siblings that run code, so
the peephole as written admits it. Today it is clean and correct (25,590) because today's code retains. Under the
peephole it becomes a use-after-free. Fix (wording only): the peephole applies only when every use of the loaded value
is a listed non-storing runtime primitive (comparison with no user operator, `Length`, concatenation, `Console`
write). It never applies when the value is passed to a user method, a property or indexer setter, a closure, or a
`ref`/`out`. Then h13's `Use(h.S, i)` row is NOT admitted, but its `if h.S = "zz"` row still is. The safe default is
unchanged.

## R2.4 The author's claim (2): G1 makes "every live generic body is a specialisation" an enforced precondition. The precondition is right; the enforcement covers one path.
- G1(a) is worded for "a virtual call on a generic-class instance". MEASURED, `g3_generic_virtual_methodref`: a METHOD
  REFERENCE to the same virtual generic method (`var f := p.Pick; f(x, "zz", c)` at `Picker<string>`) gets **SEGV on
  a truncated-pointer address**, exactly like g1g. The non-virtual method-reference twin `g3b` is clean (1245).
  Interface dispatch (`g2_generic_iface_dispatch`, `IPick<string>` over `Picker<string>`) is clean (1245). So the
  thunk path (`makeMethodThunk` / `makeGenericMethodThunk` over a vtable slot) is a second live entry into the erased
  template. P0.5 table 4 ("every call path that can reach the erased template") would find it, but G1(a)'s text
  must name the method-reference path. Add g3 to #10763.
- "Enforced" needs a mechanism that outlives G1: an emission-time internal error whenever a call or thunk targets
  the erased template `bz$<Class>$<Method>` at a substitution whose storage type or `rcKindOf` differs from the
  placeholder's. Otherwise a later lane can reintroduce a fall-through silently.
- §2.6 says "the call site must fail to compile, never fall through" as the alternative to dispatching. For a legal
  program that is a NEW REJECTION. Today these programs compile (and crash), so this is better than a SEGV, but it
  changes which programs compile. State it as an interim internal error with a tracking issue, not as a design option.

## R2.5 Totals and S7c, re-checked
44 + 26 + 11 = 81 (✓). 86 registrations over 17 flags: ✓ (my 81 + 4 `dictEntryKeyReleaseDeferred` + 1
`dictEntryForReleaseInFlightKey`). Sets 17 / 9: ✓. 30 steps, all serial, are in the order list: ✓. S7c needs F4,
and B2 needs S7c: ✓. The inversion is resolved.

## Round 2 verdict

Every round-1 finding is resolved in the text, not just listed in the revision log. I re-measured the new totals and
they are right. The two claims beyond my review are both sound in what they assert (h12 reproduces, and the G1 precondition is the
right rule). There is one new hole, in an OPTIONAL peephole with a stated safe default, plus one incomplete
enforcement path. Both are wording-level fixes the author can make without another review round:
1. P2 / §6: the peephole never applies when the loaded value is passed to user code (h14). Strike h13's `Use(...)` row from "admits".
2. G1(a): name the method-reference / thunk path (g3). Add an emission-time internal error as the enforcement. Restate
   "fail to compile" as an interim internal error.
3. One sentence each: a throwing replayed `finally` during teardown still runs step (iii), and §6's last-use move inherits P4's exclusions.

VERDICT: ACCEPT-W-NOTES design-note-v2
