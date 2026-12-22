#include <llvm/ADT/ScopeExit.h>
#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/TypeIdentity.hpp"

#include <set>

#include "common/AwaitScan.hpp"
#include "sema/Sendability.hpp"  // #5305: isAggregateChannelElement — §30.14 aggregate channel element

namespace bezel::codegen {

// ===========================================================================
// §30 async/await state-machine codegen (Phase 2b).
//
// Layers the task-driver shape on top of the kind-agnostic suspend/resume
// scaffolding extracted in Phase 2a (LlvmBackend_Iterators.cpp). The async
// path mirrors the iterator (`Yield`) path with smKind_ == Await:
//
//   - The original method (declared `async`, returning Task / Task<T> /
//     OwningTask<T>) becomes the ENTRY function. It allocates the outer Task,
//     calloc's the heap frame, spills the captures (`this` + params) and the
//     outer-task pointer into the frame, then invokes the Resume function once.
//     Because the runtime's bz_task_then has an already-done fast path and the
//     synchronous prefix runs inline (§30.1: "begins execution synchronously …
//     until the first await of an incomplete task"), a body whose awaited tasks
//     are all already-complete runs to completion within this single inline
//     drive. The entry returns the outer Task pointer.
//
//   - A Resume(void* completedTask, void* frame) continuation matches the
//     bz_task_then ABI. It restores the captures from the frame and runs the
//     resume dispatch (LlvmBackend_Iterators.cpp emitResumeDispatch). Each
//     `await` suspend point (LlvmBackend_Exprs.cpp lowerAwait) spills the
//     suspend-locals, registers Resume on the awaited task, and returns; the
//     resume re-enters at the next state block and reads the awaited result.
//     `return e;` completes the outer task (LlvmBackend_Stmts.cpp ReturnStmt,
//     gated on smKind_ == Await).
//
// #438: `await` inside a loop body (while / range-for / nested) is supported.
// Loop-carried and pre-/post-loop locals are frame-backed allocas (the iterator
// path's spill/restore machinery, reused), and fixupSuspendDominance handles the
// remaining anonymous cross-suspend temporaries (e.g. the left operand of
// `total + await f()`).
//
// #439-followup: those anonymous cross-suspend temporaries now live in the HEAP
// FRAME, not a function-local stack slot, so they survive a REAL cross-thread
// suspend. fixupSuspendDominance demotes the offending values and then
// promoteDemotedSlotsToFrame moves each into a side spill area pointed to from
// the frame (asyncSpillPtrField_) — reached through the single `state` pointer
// bz_task_then carries to the worker — and freed on the terminal paths
// (emitFreeSpillArea). This makes `var x := total + await f()` (and the
// loop-carried / multi-await variants) correct across a thread hop, where a
// stack slot held garbage on the worker's fresh stack.
//
// Deferred to later increments (not emitted here): await inside try/catch/
// finally (resuming into the right handler scope — rejected with a §30.9
// diagnostic), §30.9 faulting re-raise beyond the basic check, async iterators
// (IAsyncEnumerable / `await for`), Task.FireAndForget, and `await using`.
// ===========================================================================

// fix #3587 (CLAUDE.md §6 dedup) / #2251: thin wrapper over the ONE
// both-sources await-site walk (src/common/AwaitScan.hpp). This used to be
// its own hand-written dynamic_cast chain covering 16 of the 32 `ast::*Expr`
// kinds — see AwaitScan.hpp's header for the full rationale, the measured
// per-copy counts, and the CaseExpr/BindExpr gaps this closes (CaseExpr was
// LIVE: MEASURED hangs, not latent).
bool Emitter::exprContainsAwait(const ast::Expr* e) {
    bool found = false;
    bezel::common::forEachAwaitSite(
        e, [&](const ast::UnaryExpr*) { found = true; });
    return found;
}


// fix #4461 (§30.5 Pattern A kind 1, §30.6, v0.306): narrow predicate for the
// Task-factory CallExpr shape that this fix's rejection fires on. Matches
// `Task.FromOwnedResult(...)` / `Task.FromResult(...)` / `Task.FromException(...)`:
// a `CallExpr` whose callee is a `MemberAccessExpr` on the bare identifier
// `Task` with one of the three factory member names. Every other `CallExpr`
// shape — `SomeFactory()` returning a fresh owned class value (a legitimate
// kind-1 return), an `await`-bound local's call, an instance-method call on
// `this`, etc. — is admitted unchanged, matching the narrow-to-known-shape
// discipline #4285's rejection set follows.
// // per §30.5 Pattern A, §30.6, v0.306
bool Emitter::isTaskFactoryCallExpr(const ast::Expr* valueExpr) {
    auto* call = dynamic_cast<const ast::CallExpr*>(valueExpr);
    if (!call) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id || id->name != "Task") return false;
    return ma->member == "FromOwnedResult" ||
           ma->member == "FromResult" ||
           ma->member == "FromException";
}


bool Emitter::containsAwait(const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
    for (const auto& s : stmts) {
        if (!s) continue;
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s.get())) {
            if (exprContainsAwait(ld->initializer.get())) return true;
        } else if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s.get())) {
            if (exprContainsAwait(lc->value.get())) return true;
        } else if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s.get())) {
            if (exprContainsAwait(as->value.get())) return true;
        } else if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s.get())) {
            if (exprContainsAwait(es->expr.get())) return true;
        } else if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s.get())) {
            if (exprContainsAwait(rs->value.get())) return true;
        } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s.get())) {
            // §30.7: an `await for` itself contains an await (MoveNextAsync).
            if (fs->isAwait) return true;
            // fix #3622 (§21.5 / §30.2 / §30.7, v0.286): `fs->iterable`
            // (`for x in EXPR do`) IS now scanned — it undercounted a genuine
            // `await` there (MEASURED: a cross-thread hang, `timeout 10` ->
            // exit 124, the #441/#2226 shape). Landing the count alone was
            // rejected once already (CLAUDE.md §6c): it traded the hang for a
            // NONDETERMINISTIC segfault/silent-wrong-value race, because the
            // awaited task's Pattern A result (#3070's `deferTaskFree`) was
            // freed at the iterable expression's own K8 full-expression
            // boundary — before the loop body ever read it. That is now
            // fixed too (`lowerAwait`'s `deferToScopeOnly`, gated on
            // `deferredRecvScopeBoundInit_`, LlvmBackend_Async.cpp): the
            // reclaim defers to the loop's own enclosing scope instead, so
            // both halves land together as CLAUDE.md §6c requires.
            if (exprContainsAwait(fs->iterable.get())) return true;
            if (containsAwait(fs->body)) return true;
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s.get())) {
            if (exprContainsAwait(ws->condition.get())) return true;
            if (containsAwait(ws->body)) return true;
        } else if (auto* ifs = dynamic_cast<const ast::IfStmt*>(s.get())) {
            if (exprContainsAwait(ifs->ifBranch.condition.get())) return true;
            if (containsAwait(ifs->ifBranch.body)) return true;
            for (const auto& el : ifs->elifBranches) {
                if (exprContainsAwait(el.condition.get())) return true;
                if (containsAwait(el.body)) return true;
            }
            if (ifs->hasElse && containsAwait(ifs->elseBody)) return true;
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s.get())) {
            if (containsAwait(db->body)) return true;
        } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s.get())) {
            // fix #3587: mirror countAwaits' TryStmt arm below (§30.9/#441)
            // — this bool sibling had NO TryStmt arm at all pre-fix, so any
            // caller gating on `containsAwait` (e.g.
            // `registerForLoopSpillSlots`, which decides whether a
            // loop-carried local needs frame-heap-backed spill storage to
            // survive a cross-thread suspend) would silently treat a
            // try-body-only await as "no await here" and skip the spill
            // registration — a stack-slot-across-suspend miscompile, not
            // merely a hang.
            if (containsAwait(ts->body)) return true;
            for (const auto& arm : ts->catches) {
                if (arm.guard && exprContainsAwait(arm.guard.get())) return true;
                if (stmtContainsAwait(arm.body.get())) return true;
            }
            if (ts->hasFinally && containsAwait(ts->finallyBody)) return true;
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s.get())) {
            // fix #2251 / #3587: statement-position `case` was ABSENT from
            // this walker entirely (no arm at all) — MEASURED live (a real
            // cross-thread hang) for an await in an arm's Statement-form
            // body; see countAwaits' CaseStmt arm below for the counting
            // twin and case_expr_await_uncounted_2251_test.cpp for the
            // expression-position sibling this mirrors.
            if (exprContainsAwait(cs->scrutinee.get())) return true;
            for (const auto& arm : cs->arms) {
                bool found = false;
                bezel::common::forEachAwaitSiteInCaseArm(
                    arm, [&](const ast::UnaryExpr*) { found = true; });
                if (found) return true;
                if (arm.bodyKind == ast::CaseArmBodyKind::Block &&
                    containsAwait(arm.stmts))
                    return true;
            }
        }
    }
    return false;
}


// §30.2: count the await suspend points in a body (drives the resume switch's
// state-block count, exactly like collectYields for the iterator path).
static unsigned countAwaits(const std::vector<std::unique_ptr<ast::Stmt>>& stmts);
static unsigned countAwaitsInStmt(const ast::Stmt* s);

// fix #3587 / #2251: thin wrapper over the shared walk (AwaitScan.hpp) — see
// Emitter::exprContainsAwait above for the rationale; same shape, counting
// instead of short-circuiting.
static unsigned countAwaitsInExpr(const ast::Expr* e) {
    unsigned n = 0;
    bezel::common::forEachAwaitSite(e, [&](const ast::UnaryExpr*) { ++n; });
    return n;
}

static unsigned countAwaits(const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
    unsigned n = 0;
    for (const auto& s : stmts) {
        if (!s) continue;
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s.get())) {
            n += countAwaitsInExpr(ld->initializer.get());
            // §28.12 / §30: `await using var` carries an implicit scope-end
            // `await DisposeAsync()` suspend point (counted here so the resume
            // switch has a state block for it — omitting it would leave the
            // dispose-await's state unreachable and hang cross-thread like #441).
            if (ld->isAwaitUsing) n += 1;
        }
        else if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s.get()))
            n += countAwaitsInExpr(lc->value.get());
        else if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s.get())) {
            n += countAwaitsInExpr(as->value.get());
        }
        // fix #2333: `_ := await …` parses as DiscardStmt, not AssignmentStmt;
        // the resume switch must count the await in its `value` or the post-
        // await continuation lands on the default (return) and the outer task
        // never completes — the same hang shape as #441 for try-body awaits.
        else if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(s.get()))
            n += countAwaitsInExpr(ds->value.get());
        else if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s.get()))
            n += countAwaitsInExpr(es->expr.get());
        else if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s.get()))
            n += countAwaitsInExpr(rs->value.get());
        else if (auto* ys = dynamic_cast<const ast::YieldStmt*>(s.get())) {
            // §30.7 (#437): `yield return await Expr` in an async iterator body
            // contains an `await` in its value expression. Count it so the resume
            // switch has the correct number of state blocks — omitting it would
            // leave the yield-return's post-yield state block missing, causing the
            // for-loop continuation (br incBB) to be emitted into the still-current
            // await.ok block (after its ret void terminator → IR verifier error).
            if (!ys->isBreak) n += countAwaitsInExpr(ys->value.get());
        }
        else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s.get())) {
            // §30.7: `await for` desugars to a loop whose head awaits the
            // enumerator's MoveNextAsync() each iteration — one suspend point
            // (the loop re-enters the same await.resume block). Count it so the
            // consuming method's resume switch has a state block for it. This
            // includes the `await for ... with token` form (#765): the `with`
            // clause is lowered the same way (the token is evaluated and then
            // discarded), so it carries the same single suspend point.
            if (fs->isAwait) n += 1;
            // fix #3622 (§21.5 / §30.2 / §30.7, v0.286): `fs->iterable` is
            // now counted too — see the `containsAwait` bool sibling above
            // for the full rationale, and `lowerAwait`'s `deferToScopeOnly`
            // for the accompanying lowering fix that makes counting it safe.
            n += countAwaitsInExpr(fs->iterable.get());
            n += countAwaits(fs->body);
        }
        else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s.get())) {
            n += countAwaitsInExpr(ws->condition.get());
            n += countAwaits(ws->body);
        } else if (auto* ifs = dynamic_cast<const ast::IfStmt*>(s.get())) {
            n += countAwaitsInExpr(ifs->ifBranch.condition.get());
            n += countAwaits(ifs->ifBranch.body);
            for (const auto& el : ifs->elifBranches) {
                n += countAwaitsInExpr(el.condition.get());
                n += countAwaits(el.body);
            }
            if (ifs->hasElse) n += countAwaits(ifs->elseBody);
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s.get())) {
            n += countAwaits(db->body);
        } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s.get())) {
            // §30.9 / #441: count awaits in the try BODY (the only position where
            // await is lowered — awaitInDeferredTryPosition rejects catch arms and
            // finally). Recurse into the try body so a nested compound statement
            // containing an await is counted; also recurse into catch/finally for
            // future-proofness (counting them is harmless — if they are ever
            // rejected by awaitInDeferredTryPosition the compile fails before
            // emitting the resume switch, so the extra states are never reached).
            // This fixes a HANG: without this case the try-body await is uncounted,
            // numAwaits is too small, the resume switch lacks the state for the
            // in-try await, and when a pool worker fires the continuation with that
            // state the switch hits its default (return) — bz_task_complete is
            // never called, so the outer Task never completes and
            // bz_task_await_sync hangs forever.
            n += countAwaits(ts->body);
            // §30.9 / §31.2 (#438): count awaits in catch arms (guard + body) and
            // the finally too — each is now a real suspend point (await-in-catch /
            // await-in-finally are supported), so each needs a resume-switch state.
            // A catch arm body is a single Stmt (a DoEndBlock for multi-statement
            // arms, or a bare expr/assign/local/return for one-liners); count
            // through any of those shapes. Undercounting here is the #441 hang: a
            // suspend with no resume state lands the switch on its default
            // (return), so the outer task never completes.
            for (const auto& arm : ts->catches) {
                if (arm.guard) n += countAwaitsInExpr(arm.guard.get());
                n += countAwaitsInStmt(arm.body.get());
            }
            // §31.2 (#438): lowerTry emits the finally body TWICE — once in the
            // normal-exit path (finNormalBB) and once in the exception-unwind path
            // (finUnwindBB) — because the finally runs on every completion path.
            // Each lowering of an in-finally `await` consumes its OWN resume state
            // (++smNextSuspendState_), so a finally with k awaits needs 2*k states.
            // Counting it once would leave the unwind-path finally's await without
            // a resume state → #441 hang on the faulted-body path.
            if (ts->hasFinally) n += 2 * countAwaits(ts->finallyBody);
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s.get())) {
            // fix #2251 / #3587: statement-position `case` — see the
            // `containsAwait` bool sibling above for the full rationale
            // (MEASURED live) and case_expr_await_uncounted_2251_test.cpp
            // for the expression-position sibling this mirrors.
            n += countAwaitsInExpr(cs->scrutinee.get());
            for (const auto& arm : cs->arms) {
                bezel::common::forEachAwaitSiteInCaseArm(
                    arm, [&](const ast::UnaryExpr*) { ++n; });
                if (arm.bodyKind == ast::CaseArmBodyKind::Block)
                    n += countAwaits(arm.stmts);
            }
        }
    }
    return n;
}

// §30.9 / §31.2 (#438): count awaits in a SINGLE statement — used for a catch
// arm body, which is one Stmt (a DoEndBlock for the multi-statement form, or a
// bare expr/assignment/local/return for the one-liner form). Recurses into the
// common shapes so an await anywhere in the arm body is counted.
static unsigned countAwaitsInStmt(const ast::Stmt* s) {
    if (!s) return 0;
    if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s))
        return countAwaits(db->body);
    if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s))
        return countAwaitsInExpr(ld->initializer.get());
    if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s))
        return countAwaitsInExpr(lc->value.get());
    if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s))
        return countAwaitsInExpr(as->value.get());
    if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s))
        return countAwaitsInExpr(es->expr.get());
    if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s))
        return countAwaitsInExpr(rs->value.get());
    return 0;
}


// §29.7 (#2574): the async counterpart of collectYieldStatesForOwnedLocals
// (LlvmBackend_Iterators.cpp, fix #2306). Same linear-scan contract — record
// per-LocalDecl the (establishedAtState, transferredAtState) window — but the
// async state machine numbers BOTH yields AND awaits as suspend states
// (smNextSuspendState_ is pre-incremented for each, §30.7), so the scan must
// advance `state` for awaits too. Without this, an await between a local's
// declaration and its transfer-yield shifts the actual runtime states, and the
// yield-only window would either miss a live await-state (leak) or over-fire
// (double-free). The scan counts awaits in every simple-statement expression
// position via countAwaitsInExpr, recurses through try bodies and do/end
// blocks (matching the sync version), and ABORTS on any non-linear shape
// (IfStmt / WhileStmt / ForStmt / lambdas), on `await using var` (its implicit
// dispose-await at scope-end is a suspend point whose position the linear walk
// cannot statically place), and on try statements with awaits in catch arms or
// finally (the finally body is lowered TWICE — normal exit + unwind — doubling
// its await count, making the linear scan's state numbering unreliable). A
// try with catches/finally that have NO awaits is safe: they consume zero
// suspend states, so the try body's yields+awaits fully determine the state
// counter for code after the try. Aborting leaves the legacy bounded leak in
// place rather than risking a double-free.
static void collectAsyncSuspendStatesForOwnedLocals(
    sema::SemaContext& ctx,
    const std::vector<std::unique_ptr<ast::Stmt>>& stmts,
    unsigned& state,
    std::unordered_map<const ast::LocalDecl*,
        std::pair<unsigned, unsigned>>& out,
    bool& ok) {
    // (decl → (establishedAtState, transferredAtState))
    for (const auto& s : stmts) {
        if (!s) continue;
        if (!ok) return;
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s.get())) {
            // `await using var` carries an implicit `await DisposeAsync()` at
            // scope end — a suspend point whose position depends on the scope
            // exit, not the linear walk. The linear scan cannot statically
            // place it, so abort to avoid a state-numbering mismatch. This MUST
            // precede the `isUsing` skip below: `isAwaitUsing` implies
            // `isUsing` (ast/Node.hpp), so checking `isUsing` first would
            // `continue` past this abort, silently mis-counting the scope-end
            // await instead of bailing out.
            if (ld->isAwaitUsing) { ok = false; return; }
            if (ld->isUsing || ld->autoDropAtScopeEnd) continue;
            auto oit = out.find(ld);
            if (oit != out.end()) { ok = false; return; }
            out[ld] = {state + 1, 0};
            // Count awaits in the initializer — they consume suspend states
            // BEFORE the next yield, advancing the state counter.
            state += countAwaitsInExpr(ld->initializer.get());
            continue;
        }
        // Simple statements whose expression positions may contain awaits.
        // Each await consumes a suspend state, advancing `state`.
        if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s.get())) {
            state += countAwaitsInExpr(lc->value.get());
            continue;
        }
        if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s.get())) {
            state += countAwaitsInExpr(as->value.get());
            continue;
        }
        // fix #2333: `_ := await …` parses as DiscardStmt, not AssignmentStmt.
        if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(s.get())) {
            state += countAwaitsInExpr(ds->value.get());
            continue;
        }
        if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s.get())) {
            state += countAwaitsInExpr(es->expr.get());
            continue;
        }
        if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s.get())) {
            state += countAwaitsInExpr(rs->value.get());
            continue;
        }
        if (auto* ys = dynamic_cast<const ast::YieldStmt*>(s.get())) {
            if (ys->isBreak || !ys->value) { ok = false; return; }
            // §30.7 (#437): `yield return await Expr` contains an await in the
            // value expression that suspends BEFORE the yield. Count it first.
            state += countAwaitsInExpr(ys->value.get());
            // Process the yield transfer (mirrors sync #2306).
            auto* id = dynamic_cast<const ast::IdentifierExpr*>(
                ys->value.get());
            if (id && (id->name == "this" || id->name == "base")) {
                ok = false; return;
            }
            sema::Symbol* sym = id ? ctx.exprSymbol(*id) : nullptr;
            auto* loc = dynamic_cast<sema::LocalSymbol*>(sym);
            if (id && (!loc || !loc->decl || loc->isUsing)) {
                ok = false; return;
            }
            if (loc && loc->decl) {
                auto* ldDecl = dynamic_cast<const ast::LocalDecl*>(loc->decl);
                if (!ldDecl) { ok = false; return; }
                auto oit = out.find(ldDecl);
                if (oit == out.end()) { ok = false; return; }
                if (oit->second.second != 0) { ok = false; return; }
                oit->second.second = state + 1;
            }
            ++state;
            continue;
        }
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s.get())) {
            // Recurse into the protected body only (§29.6 forbids `yield` in
            // catches / finally, so no yield-position transfer occurs there).
            collectAsyncSuspendStatesForOwnedLocals(
                ctx, ts->body, state, out, ok);
            if (!ok) return;
            // Catches and finally with awaits consume suspend states in a
            // non-linear order (the finally body is lowered TWICE, doubling
            // its await count). If any await is present, abort — the linear
            // scan's state numbering would be unreliable past this point.
            for (const auto& arm : ts->catches) {
                if (arm.guard && countAwaitsInExpr(arm.guard.get()) > 0) {
                    ok = false; return;
                }
                const ast::Stmt* ab = arm.body.get();
                unsigned armAwaits = ab
                    ? (dynamic_cast<const ast::DoEndBlock*>(ab)
                         ? countAwaits(
                               dynamic_cast<const ast::DoEndBlock*>(ab)->body)
                         : countAwaitsInStmt(ab))
                    : 0;
                if (armAwaits > 0) { ok = false; return; }
            }
            if (ts->hasFinally && countAwaits(ts->finallyBody) > 0) {
                ok = false; return;
            }
            continue;
        }
        if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s.get())) {
            collectAsyncSuspendStatesForOwnedLocals(
                ctx, db->body, state, out, ok);
            continue;
        }
        // IfStmt / WhileStmt / ForStmt / lambdas / anything else has
        // data-dependent state ordering — abort the linear scan.
        ok = false;
        return;
    }
}


// §30.9 / §31.2 (#438): detect an `await` in a STILL-DEFERRED try position — a
// catch arm (guard or body) or a `finally` body. An `await` in the try BODY is
// now supported: lowerTry lowers the body (and hence the await's resume block)
// inside the try's protected region, so the resume keeps the catch dispatch /
// finally as its unwind target — a faulted await (re-raised with the original
// exception object, §30.9) routes to the enclosing catch, and the finally runs
// on every completion path. What remains hard is resuming INTO a catch handler
// (re-establishing the caught-exception disposal scope + currentCaughtExc_
// across a suspend) or into a finally (the exit-mode re-dispatch across a
// suspend); those are rejected with a diagnostic + safe stub. We recurse into
// every compound statement — including a try BODY — so a deferred position
// nested inside a loop / if / do-block / inner try is still caught.
bool Emitter::awaitInDeferredTryPosition(
    const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
    for (const auto& s : stmts) {
        if (!s) continue;
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s.get())) {
            // §30.9 / §31.2 (#438): `await` in a catch GUARD remains deferred —
            // a guard runs DURING catch dispatch (before the arm is entered and
            // before currentCaughtExc_ / the caught-exc disposal scope are set
            // up), so suspending there would have to re-establish and re-run the
            // dispatch sequence at resume. `await` in a catch ARM BODY and in a
            // FINALLY are now supported (lowerTry frame-backs the handler-context
            // allocas and the in-flight exception across the suspend), so they are
            // NOT flagged here.
            for (const auto& arm : ts->catches) {
                if (arm.guard && exprContainsAwait(arm.guard.get()))
                    return true;
            }
            // The try BODY, catch arm bodies, and finally may each contain a
            // NESTED try whose catch GUARD awaits — recurse into all of them.
            if (awaitInDeferredTryPosition(ts->body)) return true;
            for (const auto& arm : ts->catches) {
                const ast::Stmt* ab = arm.body.get();
                if (auto* db = dynamic_cast<const ast::DoEndBlock*>(ab))
                    if (awaitInDeferredTryPosition(db->body)) return true;
            }
            if (awaitInDeferredTryPosition(ts->finallyBody)) return true;
            continue;
        }
        // Recurse into other compound statements so a deferred position nested
        // inside a loop, if, or do-block is still caught.
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(s.get())) {
            if (awaitInDeferredTryPosition(fs->body)) return true;
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s.get())) {
            if (awaitInDeferredTryPosition(ws->body)) return true;
        } else if (auto* ifs = dynamic_cast<const ast::IfStmt*>(s.get())) {
            if (awaitInDeferredTryPosition(ifs->ifBranch.body)) return true;
            for (const auto& el : ifs->elifBranches)
                if (awaitInDeferredTryPosition(el.body)) return true;
            if (ifs->hasElse && awaitInDeferredTryPosition(ifs->elseBody))
                return true;
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s.get())) {
            if (awaitInDeferredTryPosition(db->body)) return true;
        }
    }
    return false;
}


// §30.7 (#440): does a SINGLE statement contain a suspend point (a `yield` or an
// `await`)? Used by suspendInTryPosition to inspect a catch-arm body (which is a
// single Stmt, possibly a DoEndBlock). Recurses into the common compound shapes.
bool Emitter::stmtContainsSuspend(const ast::Stmt* s) {
    if (!s) return false;
    if (dynamic_cast<const ast::YieldStmt*>(s)) return true;
    if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s))
        return containsYield(db->body) || containsAwait(db->body);
    if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s))
        return exprContainsAwait(ld->initializer.get());
    if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s))
        return exprContainsAwait(es->expr.get());
    if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s))
        return exprContainsAwait(as->value.get());
    if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s))
        return exprContainsAwait(rs->value.get());
    return false;
}

// §29.6 / #554: does a SINGLE statement contain a `yield` (but not necessarily
// an `await`)? Used by suspendInTryPosition to check catch arm bodies and finally
// blocks, where only `yield` is forbidden (§29.6) — `await` in those positions
// is supported (§30.9 allows await in catch arm bodies and finally).
bool Emitter::stmtContainsYield(const ast::Stmt* s) {
    if (!s) return false;
    if (dynamic_cast<const ast::YieldStmt*>(s)) return true;
    if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s))
        return containsYield(db->body);
    return false;
}


// §30.9 / §31.2 (#438): does a single statement (a catch-arm body) contain an
// `await`? A catch arm body is one Stmt — a DoEndBlock for the multi-statement
// form, or a bare expr/assignment/local/return for the one-liner. Recurses into
// the common shapes. Unlike stmtContainsSuspend it does NOT report `yield`
// (irrelevant for the plain-async catch/finally path).
bool Emitter::stmtContainsAwait(const ast::Stmt* s) {
    if (!s) return false;
    if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s))
        return containsAwait(db->body);
    if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s))
        return exprContainsAwait(ld->initializer.get());
    if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s))
        return exprContainsAwait(lc->value.get());
    if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s))
        return exprContainsAwait(as->value.get());
    if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s))
        return exprContainsAwait(es->expr.get());
    if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s))
        return exprContainsAwait(rs->value.get());
    return false;
}


// §30.7 v0.137 (#655): detect an `await` inside a `finally` block anywhere in
// the body.  Forbidden in async iterators because the Dispose path (§29.7) runs
// synchronously — when a consumer abandons iteration early there is no async
// driver, so a suspension inside a `finally` would have nowhere to resume; the
// continuation would be silently discarded.
//
// This check is ONLY for async iterators.  Ordinary async methods may await in
// their `finally` (§30.9); emitAsyncMethod must not call this function.
//
// Recurses through compound statements (loops, if, do-blocks, nested try bodies
// and catch arm bodies) but not into nested try's finally blocks visited via
// the top-level (they are found when we descend into that TryStmt).
bool Emitter::awaitInFinallyPosition(
    const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
    for (const auto& s : stmts) {
        if (!s) continue;
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s.get())) {
            // Check: is there an await directly in this try's finally body?
            if (containsAwait(ts->finallyBody)) return true;
            // Recurse into the try body and catch arm bodies for nested try stmts.
            if (awaitInFinallyPosition(ts->body)) return true;
            for (const auto& arm : ts->catches) {
                const ast::Stmt* ab = arm.body.get();
                if (auto* db = dynamic_cast<const ast::DoEndBlock*>(ab)) {
                    if (awaitInFinallyPosition(db->body)) return true;
                }
            }
            // Recurse into this finally for nested try statements inside it
            // (a try/finally nested inside a finally).
            if (awaitInFinallyPosition(ts->finallyBody)) return true;
            continue;
        }
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(s.get())) {
            if (awaitInFinallyPosition(fs->body)) return true;
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s.get())) {
            if (awaitInFinallyPosition(ws->body)) return true;
        } else if (auto* ifs = dynamic_cast<const ast::IfStmt*>(s.get())) {
            if (awaitInFinallyPosition(ifs->ifBranch.body)) return true;
            for (const auto& el : ifs->elifBranches)
                if (awaitInFinallyPosition(el.body)) return true;
            if (ifs->hasElse && awaitInFinallyPosition(ifs->elseBody)) return true;
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s.get())) {
            if (awaitInFinallyPosition(db->body)) return true;
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s.get())) {
            // fix #3587: a Block-form (`do … end`) arm body can nest a
            // try/finally just like any other compound-statement position
            // above — this recursive descent had no CaseStmt arm at all
            // pre-fix, so a §30.7-forbidden `await` nested inside a
            // statement-`case` arm's finally would have been silently
            // ADMITTED instead of rejected (the async iterator's `finally`
            // runs synchronously via Dispose, §29.7, so that await's
            // continuation would be silently discarded at runtime — the
            // exact hazard this function exists to reject at compile time).
            // Widening-only: can only turn a prior silent accept into this
            // function's existing loud rejection, never the reverse.
            for (const auto& arm : cs->arms)
                if (arm.bodyKind == ast::CaseArmBodyKind::Block &&
                    awaitInFinallyPosition(arm.stmts))
                    return true;
        }
    }
    return false;
}


// §29.6 / §30.7 (#554): detect a FORBIDDEN suspend position in an async
// iterator body. The spec (§29.6) allows `yield return` / `yield break` inside a
// `try` body whose surrounding statement has ONLY a `finally` (no catch arms) —
// the same rule that governs synchronous iterators. For async iterators (§30.7),
// `await` in the try body, a catch arm body, and a finally is also allowed (§30.9
// plain-async rule applies here too). The FORBIDDEN positions are:
//
//   • yield inside a `try` body whose surrounding `try` has any catch arms.
//   • yield inside a catch arm body (§29.6: "yield inside a catch arm: forbidden").
//   • yield inside a `finally` block (§29.6: "yield inside finally: forbidden").
//   • await inside a catch GUARD (`catch E when await ...`) — the guard runs
//     during catch dispatch before the handler scope exists; §30.9 deferred.
//
// Everything else is allowed: yield or await in a try body with only finally
// (§29.6 "allowed"), await in catch arm bodies and finally bodies (§30.9).
// Recurses into nested compound statements so a forbidden position nested inside
// a loop / if / do-block / outer try is still caught.
bool Emitter::suspendInTryPosition(
    const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
    for (const auto& s : stmts) {
        if (!s) continue;
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s.get())) {
            const bool hasCatch = !ts->catches.empty();

            // §29.6: yield in a try body WITH catch arms is forbidden.
            if (hasCatch && containsYield(ts->body)) return true;

            // §29.6: yield inside a catch arm body is forbidden (regardless of
            // whether the outer try also has a finally).
            for (const auto& arm : ts->catches) {
                if (stmtContainsYield(arm.body.get())) return true;
                // §30.9: await in a catch GUARD is still deferred (runs during
                // dispatch before the handler scope exists).
                if (arm.guard && exprContainsAwait(arm.guard.get())) return true;
            }

            // §29.6: yield inside a finally block is forbidden.
            if (containsYield(ts->finallyBody)) return true;

            // Recurse into the try body for NESTED try statements.
            if (suspendInTryPosition(ts->body)) return true;
            // Recurse into catch arm bodies for nested try.
            for (const auto& arm : ts->catches) {
                const ast::Stmt* ab = arm.body.get();
                if (auto* db = dynamic_cast<const ast::DoEndBlock*>(ab)) {
                    if (suspendInTryPosition(db->body)) return true;
                }
            }
            // Recurse into the finally for nested try.
            if (suspendInTryPosition(ts->finallyBody)) return true;
            continue;
        }
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(s.get())) {
            if (suspendInTryPosition(fs->body)) return true;
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s.get())) {
            if (suspendInTryPosition(ws->body)) return true;
        } else if (auto* ifs = dynamic_cast<const ast::IfStmt*>(s.get())) {
            if (suspendInTryPosition(ifs->ifBranch.body)) return true;
            for (const auto& el : ifs->elifBranches)
                if (suspendInTryPosition(el.body)) return true;
            if (ifs->hasElse && suspendInTryPosition(ifs->elseBody)) return true;
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s.get())) {
            if (suspendInTryPosition(db->body)) return true;
        } else if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s.get())) {
            // fix #3587: see the identical CaseStmt arm in
            // awaitInFinallyPosition above — same widening-only rationale,
            // for the §29.6 yield-in-forbidden-try-position sibling check.
            for (const auto& arm : cs->arms)
                if (arm.bodyKind == ast::CaseArmBodyKind::Block &&
                    suspendInTryPosition(arm.stmts))
                    return true;
        }
    }
    return false;
}


// §30.5 / #1503: classify `taskTypeRef` (the FULL declared/annotated async
// return type, e.g. `Task<Config>` or `OwningTask<Token>` — NOT just the
// generic argument T) and return the per-T disposer thunk iff it names
// Pattern A `Task<T:class>`. Task<T> always owns its produced class-typed
// result directly: every await and every `.Result` read only ever produces a
// BORROW (§30.5 "Consumer-side rules" / §30.3), never a consuming move, so
// the task itself — not any particular consumer — is the one place that can
// discharge the result's disposal. Returns null for:
//   - `Task` (no generic arg — no result to dispose);
//   - `Task<T>` where T is not class/interface (§30.5: "no ownership
//     obligation crosses the await boundary" for value/string/runtime-managed
//     T);
//   - `OwningTask<T>` (Pattern B) — an unconsumed OwningTask<T> result is the
//     CONSUMER's disposal responsibility at its `using var` scope end (§30.5
//     "Disposing an unconsumed OwningTask<T>"), wired separately via
//     bz_task_set_result_disposer in LlvmBackend_Disposal.cpp's `using var`
//     Task-disposal block — attaching it here too would be redundant, not
//     unsound (bz_task_free's guard already tolerates a second identical
//     set), but the two call sites would then disagree about WHO owns the
//     decision, so this function deliberately excludes it.
// Shared by emitAsyncMethod and emitAsyncLambda.
// §30.5 / #2279 (v0.236): when T is itself an INTRINSIC COLLECTION
// (Array<T>/Set<T>/Dictionary<K,V>/LinkedList<T>/Stack<T>/Queue<T>/
// OwningBuffer<T>/Owning* collections), the task owns the collection's
// backing storage directly — the elementPolicyFor path returns a null
// per-element disposer (the element is a value/string/etc., not a class),
// so the produced collection was never reclaimed at task disposal (an
// LSan leak of the bz_array_t*/bz_dict_t*/bz_llist_t* header+data —
// #2279's repro leaks 104 bytes from bz_array_alloc per async_body exit).
// patternAResultCollectionDisposer (declared in impl.hpp, defined in
// Disposal.cpp alongside the matching `using var` collection path) fills
// that gap with a per-collection-kind free thunk.
llvm::Function* Emitter::patternAResultDisposerFor(
    const sema::TypeRef* taskTypeRef) {
    // isTaskTypeName is the established Task/OwningTask recognizer (used by
    // taskTypeOfLocal for `using var` locals) — it handles both shapes a
    // builtin task TypeRef can take: no declaration at all (name read from
    // astNode), or a declaration with no user TypeDecl (name read from
    // declaration->name). Reuse it rather than re-deriving the check.
    if (!taskTypeRef || !isTaskTypeName(taskTypeRef)) return nullptr;
    std::string_view name;
    if (!taskTypeRef->declaration)
        name = taskTypeRef->headName();
    else if (!taskTypeRef->declaration->decl)
        name = taskTypeRef->declaration->name;
    if (name != "Task") return nullptr;  // excludes OwningTask (Pattern B)
    if (taskTypeRef->genericArgs.empty() || !taskTypeRef->genericArgs[0])
        return nullptr;
    const sema::TypeRef* tElem = taskTypeRef->genericArgs[0];
    // #2279: try the intrinsic-collection result path first. If T is a
    // recognized intrinsic collection, the per-collection-kind free thunk
    // frees it at task disposal (with the right per-element disposer
    // internally). Returns null when T is not an intrinsic collection, in
    // which case we fall through to the existing class-instance path.
    if (llvm::Function* collDisp = patternAResultCollectionDisposer(tElem))
        return collDisp;
    // fix #1889 element-half / #776 + #777 regression guard: a nested Task-
    // family result (`Task<Task<U>>`, `Task<OwningTask<U>>`) is BORROWED, not
    // OWNED — `Task<U>` does not own its U, so the outer `Task<Task<U>>`'s
    // fire-and-forget cascade MUST NOT dispose the inner task (it must
    // transfer the inner task pointer to the awaiter; disposing here is a
    // double-free / UAF when the awaiter subsequently awaits the inner task).
    // Before #1889 elementPolicyFor returned the Value row for a Task-family
    // tElem (no class declaration ⇒ falls through), so the disposer was null
    // and transfer worked. With #1889 the Task-family branch now classifies
    // the inner task ClassOwned and returns taskElementDisposerThunk — which
    // is correct for an OWNING COLLECTION element (#1889's main case) but
    // wrong here, where the outer Task's fire-and-forget is the call site.
    // Exclude nested Task-family results explicitly so the two policies stay
    // disjoint. // per §30.5 (Task<T> doesn't own its T)
    if (isTaskTypeName(tElem)) return nullptr;
    // §30.3 / §28.9 (v0.361): a `Task<string>` result is a RUNTIME-MANAGED
    // reference (§28.9), and its slot's reference is the PRODUCER's to give
    // (the return edge's `bz_task_str_result_prepare`), NOT this function's
    // to classify. §30.5's Pattern-A rows are about a CLASS-typed result the
    // task OWNS and DISPOSES at its teardown; a `string` is not a class, and
    // the Pattern-A rejection this function's answer keys on (#4285 / #6306)
    // must not fire for it — an async `Task<string>` may `return` a storage
    // read (`return xs[0];`, `return k.V;`) like any other value (MEASURED,
    // fix-forward of #10771: arming the disposer HERE made those valid
    // programs fail to compile).
    //
    // So the string row is NOT here: the answer stays "no Pattern-A
    // disposer", and the producer arms the string-element release thunk on
    // its OWN task, at the return edge (the slot's reference of its own,
    // §28.9 *Held while referenced*, given back at the task's teardown).
    // fix #5949 (§30.5, v0.338): `Task<Object>` is Pattern A and the task owns
    // an `Object` instance result; elementPolicyFor has no `Object` row.
    if (isPlainObjectRef(tElem)) return objectReclaimThunk();
    ElementPolicy pol = elementPolicyFor(tElem, /*owningFamily=*/true);
    return pol.cat == ElementPolicy::Category::ClassOwned ? pol.disposerThunk
                                                           : nullptr;
}


// fix #5949 follow-up (§30.5 kind 1 / §28.3, v0.338). `Task<Object>`'s per-T
// disposer (objectReclaimThunk) may be attached ONLY for a result the task
// provably owns. §30.5 kind 1: "a fresh owned value (a `return` of an owned
// expression — a fresh producer, or a named owned binding of the body, a plain
// owned local or an `owned` parameter, consumed marker-free at the return ...):
// the task owns the result and its destructor disposes it directly". Under
// `Task<Object>` the operand's static type says nothing about that — the slot
// can equally hold a borrow of the caller's object (`return p;`), an upcast of
// a binding the frame disposes itself (`return p as Object;`), or a
// runtime-managed box / `string` ("kind 1 below with nothing for the teardown
// to dispose"). Attaching the disposer to any of those reads or frees memory
// the task does not own: the heap-use-after-free the first #5949 cut shipped.
//
// The proof comes from the ownership pass, which alone knows the operand's
// flow state: `ownershipProvedOwned` is `ReturnStmt::asyncResultIsOwnedObject`.
// The one shape decided here is the literal `new Object()`, which needs no flow
// state and also occurs where that pass does not dataflow (a lambda body, an
// expression body). A `return await ...` is not this function's business: its
// kind (2 chained / 3 borrowed) is detectAsyncPatternAKind's.
//
// Returns true when the current body's disposer is the `Object` thunk and this
// non-`await` return must NOT attach it — the "teardown disposes nothing"
// outcome, i.e. exactly what a `Task<Object>` return did before #5949.
bool Emitter::asyncObjectResultNotProvablyOwned(const ast::Expr* valueExpr,
                                                bool ownershipProvedOwned) {
    if (!valueExpr || !asyncPatternAResultDisposer_ || !objectReclaimThunk_ ||
        asyncPatternAResultDisposer_ != objectReclaimThunk_)
        return false;
    if (auto* un = dynamic_cast<const ast::UnaryExpr*>(valueExpr))
        if (un->op == "await") return false;
    if (ownershipProvedOwned) return false;
    const ast::Expr* x = valueExpr;
    while (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(x))
        x = p->operand.get();
    if (x && dynamic_cast<const ast::NewExpr*>(x) &&
        isPlainObjectRef(resolveTypeParamRef(ctx_.exprType(*x))))
        return false;
    return true;
}


// #9543 lane D (§28.9 / §30.5, v0.361): the `Task<Object>` result as a
// PAIRED function-value slot (`FnSlotSink::TaskResult`, census S30). §30.5
// Pattern A: "the task owns any class-typed result it produces" and every
// awaiter borrows it; under the uniform protocol a slot that holds a function
// value holds a reference of its own. So the async `return` leaves the result
// one wherever the value is alive by construction at that point
// (`emitAsyncObjectResultTake`) and the task's teardown gives it back
// (`emitAsyncObjectResultGiveBack`). Any other `return` is untouched: the
// result borrows, as it always did. Read in the lowering of the body, with
// its `asyncResumeFn_` current and its result type and disposer set.
bool Emitter::asyncObjectResultTakesFnval() const {
    if (!isFnSlotSinkPaired(FnSlotSink::TaskResult)) return false;
    if (!asyncResumeFn_ || currentFn_ != asyncResumeFn_) return false;
    if (!objectReclaimThunk_ ||
        asyncPatternAResultDisposer_ != objectReclaimThunk_)
        return false;
    return isPlainObjectRef(resolveTypeParamRef(asyncResultSemaType_));
}

// #9543 lane D: is `e` a read of a FUNCTION-typed field of a class instance?
// Such a field holds a counted reference of its own (its store retains, a
// displacement and the holder's disposal release), so the value it yields is
// live at the read. Nothing weaker is asked: an `Object`-typed field, a
// property, a record's field or a local may hold a value nothing keeps (the
// unpaired sinks of the census).
bool Emitter::isCountedFnFieldRead(const ast::Expr* e) const {
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e);
    // The holder is a NAME (a local, a parameter): a temporary holder is
    // reclaimed with the expression, before anything here could retain.
    if (!ma || !ma->target ||
        !dynamic_cast<const ast::IdentifierExpr*>(ma->target.get()))
        return false;
    auto* fs = dynamic_cast<const sema::FieldSymbol*>(ctx_.exprSymbol(*ma));
    if (!fs || fs->posParam || isStaticField(fs)) return false;
    // SEAM-DEBT: #10235 a `Task<Object>` fn-slot FieldDecl read (#9543 lane D): read off the sema symbol, not its AST decl.
    auto* fd = dynamic_cast<const ast::FieldDecl*>(fs->decl);
    const sema::TypeRef* dt =
        (fd && fd->type) ? ctx_.resolvedType(*fd->type) : nullptr;
    if (!dt || dt->kind != sema::TypeRef::Kind::Function || dt->nullable)
        return false;
    const sema::TypeRef* ft = ctx_.exprType(*ma);
    if (!ft || ft->kind != sema::TypeRef::Kind::Function || ft->nullable)
        return false;
    const sema::TypeRef* ht = ctx_.exprType(*ma->target);
    return ht && !ht->nullable && ht->kind == sema::TypeRef::Kind::Named &&
           ht->declaration &&
           ht->declaration->kind == ast::TypeDeclKind::Class;
}

// #9543 lane D: the RETURN PIN. `var o: Object := h.cb;` in an async
// `Task<Object>` body that returns `o`: the local takes a reference of its
// own to the function value at the bind, where the field read proves it live
// (`isCountedFnFieldRead`), keeps it in a hidden slot (frame-backed: it is held
// across the body's suspensions) and releases it at the local's scope end, on
// every exit. The pair is balanced whatever the body does in between, so
// nothing has to be proved about the holder (`h.Dispose()`, a displaced field,
// an inner scope ending) for the value to be live at the `return`.
void Emitter::armAsyncObjectReturnPin(const ast::Node* declNode,
                                      const ast::Type* declType,
                                      const ast::Expr* init, llvm::Value* v) {
    // LOCALDECL-ONLY: a §21.1 `const` local is not admitted; it takes no pin and its `return` takes nothing, as before (never a release under a holder)
    auto* ld = dynamic_cast<const ast::LocalDecl*>(declNode);
    if (!ld || !init || !v || !v->getType()->isPointerTy()) return;
    if (!asyncObjectReturnedLocals_.count(ld)) return;
    if (ld->isUsing || ld->isBindAtomClause) return;
    if (!asyncObjectResultTakesFnval() || emittingDisposerBody_ ||
        disposeStack_.empty())
        return;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return;
    const sema::TypeRef* ty = declType ? ctx_.resolvedType(*declType)
                                       : ctx_.exprType(*init);
    if (!isPlainObjectRef(resolveTypeParamRef(ty))) return;
    const ast::Expr* x = init;
    for (;;) {
        if (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(x)) {
            x = p->operand.get();
            continue;
        }
        if (auto* tt = dynamic_cast<const ast::TypeTestExpr*>(x))
            if (tt->op == "as" && tt->operand) {
                x = tt->operand.get();
                continue;
            }
        break;
    }
    if (!isCountedFnFieldRead(x)) return;
    llvm::AllocaInst* pin = allocCleanupSlot();
    builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), pin);
    // The local holds the cell's object view; anything else (null) pins
    // nothing, and the `return` then takes nothing.
    auto* doBB = llvm::BasicBlock::Create(llvm_, "fnvalpin.do", currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "fnvalpin.cont", currentFn_);
    auto* fnvalFn = runtime_.declare("bz_obj_is_fnval", i32(), {ptrTy()});
    llvm::Value* isFnval = builder_.CreateCall(fnvalFn, {v}, "fnvalpin.isfnval");
    builder_.CreateCondBr(builder_.CreateICmpNE(isFnval, builder_.getInt32(0)),
                          doBB, contBB);
    builder_.SetInsertPoint(doBB);
    refs_->emitClosureRetain(v);
    builder_.CreateStore(v, pin);
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
    asyncObjectReturnPins_[ld] = pin;
    Disposal d{pin, nullptr};
    d.objectFnvalRelease = true;
    disposeStack_.back().push_back(d);
}

// #9543 lane D: the TAKE half for an operand that is NOT function-typed (an
// `Object` / `Object?` value; a function-typed operand reaches the result on
// the `return` edge's own closure mint). The result holds a reference only
// where the value is LIVE BY CONSTRUCTION at the `return`, and the answer
// says which reference it is (`AsyncResultRef`):
//   Existing - one the result has always kept: the operand carries the one
//     reference there is. A +1 closure producer (`return (lambda() => 1) as
//     Object;`) and the #8743 handover of a local's reference
//     (`asyncReturnTransfersClosureLocal`). Nothing is retained.
//   Added - a NEW reference of the result's own, on top of the one a counted
//     holder has (until now the result merely borrowed the holder's): a read
//     of a counted field (`return h.cb as Object;`), or a PINNED local
//     (`armAsyncObjectReturnPin`) iff the value returned IS the pinned one
//     (the local may have been rebound since) - a run-time test whose outcome
//     is left in `*takenSlot` (the value taken, or null) for the give-back.
//   None - every other operand, left as before: a call or an `await`, a
//     parameter, an unpinned local, an `Object`-typed field. What such an
//     operand holds may be a value nothing keeps any more (a holder disposed
//     since the bind, an unpaired `Object` slot), and no reference can be
//     taken to that.
Emitter::AsyncResultRef Emitter::emitAsyncObjectResultTake(
        llvm::Value* v, const ast::Expr* valueExpr,
        llvm::AllocaInst** takenSlot) {
    using R = AsyncResultRef;
    if (takenSlot) *takenSlot = nullptr;
    if (!v || !valueExpr || !v->getType()->isPointerTy() ||
        !asyncObjectResultTakesFnval())
        return R::None;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return R::None;
    const sema::TypeRef* ty = resolveTypeParamRef(ctx_.exprType(*valueExpr));
    if (!isPlainObjectRef(ty)) return R::None;
    const ast::Expr* x = valueExpr;
    for (;;) {
        if (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(x)) {
            x = p->operand.get();
            continue;
        }
        if (auto* tt = dynamic_cast<const ast::TypeTestExpr*>(x))
            if (tt->op == "as" && tt->operand) {
                x = tt->operand.get();
                continue;
            }
        break;
    }
    if (!x) return R::None;
    if (asyncReturnTransfersClosureLocal(valueExpr)) return R::Existing;
    // A new reference is taken only on the edge that goes straight on to
    // complete the task (the caller passes `takenSlot`). A `return` routed
    // through a `finally` may never deliver its result (the `finally` can
    // throw), and a reference added there would have no one to give it back.
    if (!takenSlot) return R::None;
    if (isCountedFnFieldRead(x)) {
        emitObjectSlotFnvalOp(v, /*retain=*/true);
        return R::Added;
    }
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(x);
    if (!id) return R::None;
    auto* ls = dynamic_cast<const sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    // LOCALDECL-ONLY: only a `var` local is ever pinned (armAsyncObjectReturnPin); a §21.1 `const` operand takes nothing, as before
    auto* ld = ls ? dynamic_cast<const ast::LocalDecl*>(ls->decl) : nullptr;
    auto it = ld ? asyncObjectReturnPins_.find(ld) : asyncObjectReturnPins_.end();
    if (it == asyncObjectReturnPins_.end() || !it->second ||
        it->second->getFunction() != currentFn_)
        return R::None;
    llvm::AllocaInst* taken = allocCleanupSlot();
    builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), taken);
    llvm::Value* pinned =
        builder_.CreateLoad(ptrTy(), it->second, "fnvalres.pinned");
    llvm::Value* same = builder_.CreateAnd(
        builder_.CreateIsNotNull(pinned, "fnvalres.haspin"),
        builder_.CreateICmpEQ(v, pinned, "fnvalres.ispinned"));
    auto* takeBB = llvm::BasicBlock::Create(llvm_, "fnvalres.take", currentFn_);
    auto* contBB =
        llvm::BasicBlock::Create(llvm_, "fnvalres.taken", currentFn_);
    builder_.CreateCondBr(same, takeBB, contBB);
    builder_.SetInsertPoint(takeBB);
    refs_->emitClosureRetain(v);
    builder_.CreateStore(v, taken);
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
    *takenSlot = taken;
    return R::Added;
}

// #9543 lane D: the GIVE-BACK half. Attaches the release of the result's
// reference to the outer task iff the returned value is a function value:
// always, for a non-null `knownFnval` operand; otherwise iff its run-time
// occupant is one (null, then `string`, then `bz_obj_is_fnval`, as
// `emitObjectSlotFnvalOp`). Every other occupant leaves the task's disposer as
// the §30.5 decision left it. Which release depends on the reference:
//   Existing - the TaskResult sink's thunk (`fnSlotReleaseThunk`, the #8743
//     `bz_task_fnval_result_release`). Until now this reference was never
//     released, so a reader could keep the pointer for ever; a read that may
//     keep it therefore still DISOWNS the release, as before (the same
//     bounded leak), and only a read that keeps nothing lets it run.
//   Added - `bz_task_fnval_result_release_own`, which no read disowns. The
//     reference is one the task took on top of the holder's, so giving it
//     back at teardown restores exactly the count the body found, whatever a
//     reader did with the pointer in between: the value is alive wherever it
//     was alive before, and through the task's lifetime besides.
// Emitted before `emitAsyncComplete` (bz_task_complete may let a racing
// thread free the outer task).
void Emitter::emitAsyncObjectResultGiveBack(llvm::Value* v, bool knownFnval,
                                            AsyncResultRef how,
                                            llvm::AllocaInst* takenSlot) {
    if (how == AsyncResultRef::None) return;
    if (!v || !v->getType()->isPointerTy() || !asyncObjectResultTakesFnval())
        return;
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    if (!bb || terminatorOrNull(bb)) return;
    if (takenSlot) {  // a pinned local: what the take took, or null
        v = builder_.CreateLoad(ptrTy(), takenSlot, "fnvalres.tookv");
        knownFnval = true;
    }
    auto mk = [&](const char* n) {
        return llvm::BasicBlock::Create(llvm_, n, currentFn_);
    };
    auto* nonNullBB = mk("fnvalres.nonnull");
    auto* setBB = mk("fnvalres.set");
    auto* contBB = mk("fnvalres.cont");
    builder_.CreateCondBr(builder_.CreateIsNotNull(v, "fnvalres.notnull"),
                          nonNullBB, contBB);
    builder_.SetInsertPoint(nonNullBB);
    if (knownFnval) {
        builder_.CreateBr(setBB);
    } else {
        auto* isStrFn =
            runtime_.declare("bz_obj_is_string", i32(), {ptrTy(), ptrTy()});
        llvm::Value* isStr = builder_.CreateCall(
            isStrFn, {v, vtableTablePtr()}, "fnvalres.isstr");
        auto* vtBB = mk("fnvalres.vt");
        builder_.CreateCondBr(
            builder_.CreateICmpNE(isStr, builder_.getInt32(0)), contBB, vtBB);
        builder_.SetInsertPoint(vtBB);
        auto* fnvalFn = runtime_.declare("bz_obj_is_fnval", i32(), {ptrTy()});
        llvm::Value* isFnval =
            builder_.CreateCall(fnvalFn, {v}, "fnvalres.isfnval");
        builder_.CreateCondBr(
            builder_.CreateICmpNE(isFnval, builder_.getInt32(0)), setBB,
            contBB);
    }
    builder_.SetInsertPoint(setBB);
    llvm::Value* otField = builder_.CreateStructGEP(
        smStateStruct_, smSelf_, asyncOuterTaskField_);
    llvm::Value* outerTask =
        builder_.CreateLoad(ptrTy(), otField, "fnvalres.outer");
    auto* setDisposerFn =
        runtime_.declare("bz_task_set_result_disposer", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), ptrTy()});
    llvm::Value* release =
        how == AsyncResultRef::Added
            ? static_cast<llvm::Value*>(
                  runtime_.declare("bz_task_fnval_result_release_own",
                                   llvm::Type::getVoidTy(llvm_), {ptrTy()}))
            : fnSlotReleaseThunk(FnSlotSink::TaskResult);
    builder_.CreateCall(setDisposerFn, {outerTask, release});
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
}


// #9543 lane D (§28.9 / §30.5, v0.361): the READER's own reference. §30.5
// Pattern A: "every awaiter receives a borrow" of a result the task owns, and
// §28.2 keeps an explicit `Dispose()` of the borrowed-from task permitted
// while that borrow lives; §28.9 makes the function value itself runtime-
// managed. So a reader never lives on the TASK's reference to a function-value
// result: the task can be disposed while the reader still holds the value, by
// this frame (`tk.Dispose()`), by an enclosing one (an async lambda over a
// captured task local) or by whoever else can reach the task (an alias, a
// field, a collection). A reader either
//   * SHARES: `var o := await <task>` whose every use is an inspection or the
//     operand of a callee cast (`collectSharedObjectAwaitReads`). The read
//     takes a reference of the reader's own (`bz_task_share_fnval_result`),
//     keeps it in a hidden slot, and releases it at the local's scope end, on
//     the normal and the unwind exit alike. The task keeps and releases its
//     own, so neither order of the two releases matters; or
//   * DISOWNS, as before (`bz_task_await_sync`): the task's reference is left
//     to whatever the reader hands the value to (the bounded leak, never a
//     release under a holder).
// This is the SHARING read's slot: a hidden entry slot, frame-backed in a
// state machine (the reference is held across the body's later suspensions).
// Null until the read stores into it; `bz_task_share_fnval_result` stores null
// when the task holds no reference to share.
llvm::AllocaInst* Emitter::sharedObjectAwaitReadSlot(const ast::UnaryExpr& un) {
    if (!isFnSlotSinkPaired(FnSlotSink::TaskResult)) return nullptr;
    if (!sharedObjectAwaitReads_.count(&un)) return nullptr;
    if (!currentFn_ || emittingDisposerBody_) return nullptr;
    llvm::AllocaInst* slot = allocCleanupSlot();
    sharedObjectAwaitSlots_[&un] = slot;
    return slot;
}

// #9543 lane D: the scope-end release of the sharing read's reference (see
// `sharedObjectAwaitReadSlot`), registered where `var <ld> := await <task>`
// declares the local, so it runs with the local's scope on every exit. A slot
// the read left null releases nothing.
void Emitter::armSharedObjectAwaitPin(const ast::Node* declNode,
                                      const ast::Expr* init) {
    if (sharedObjectAwaitSlots_.empty() || !declNode || !init) return;
    const auto* un = dynamic_cast<const ast::UnaryExpr*>(init);
    if (!un) return;
    auto it = sharedObjectAwaitSlots_.find(un);
    if (it == sharedObjectAwaitSlots_.end()) return;
    llvm::AllocaInst* slot = it->second;
    sharedObjectAwaitSlots_.erase(it);
    // A slot of another function (the node lowered again elsewhere), or no
    // scope to register in: the reference stays unreleased (a bounded leak).
    if (!slot || disposeStack_.empty() || !currentFn_ ||
        slot->getFunction() != currentFn_)
        return;
    sharedObjectAwaitPinSlots_[declNode] = slot;  // #10006 fix-forward
    Disposal d{slot, nullptr};
    d.objectFnvalRelease = true;
    disposeStack_.back().push_back(d);
}


// fix #3096 / §30.5 "Pattern A result slots are of three kinds", kind 2 —
// *Chaining from a scope-bound source* (v0.252). Returns the `LocalDecl` of the
// task local a `return await <operand>` chains FROM, when this async body OWNS
// that local's task frame; null otherwise (including for every kind-3 BORROWED
// source, which transfers nothing).
//
// §30.5 kind 2: "When the source is a `using var`/`await using var` local —
// which §28.3 forbids moving — no move occurs: the source's slot already lives
// in the enclosing state-machine frame, and the chained-slot arrangement
// **defers its disposal** from the frame's scope end to the outer task's
// teardown … On both paths the source task is disposed exactly once — by the
// outer task's destructor, transitively."
//
// Two predicates are ASKED rather than re-derived, which is what keeps this from
// drifting away from the code it must agree with:
//
//  (1) `patternAResultDisposerFor` — the one function that decides "disposing
//      this task disposes its result" (#1503, and the gate #3070/#3099 use).
//      It is null for `Task<value/string/runtime-managed T>` (no borrow is
//      produced, so the source's ordinary scope-end disposal is already
//      correct) and for `OwningTask<T>` — Pattern B, where the await TAKES the
//      result and the outer task owns it directly (kind 1), so chaining the
//      source would be wrong. Restricting to this row keeps the change to
//      exactly the shape that has two owners today.
//
//  (2) `taskLocalOwnsFrame` (LlvmBackend_Setup.cpp) — THE owns-the-frame test,
//      and the same function BOTH `d.task` registration sites are gated on.
//      That sharing is the point, and it is a correction: #3096 first shipped
//      this arm reading `ld->isUsing` alone, which is NOT the registration
//      test, because registerUsingDisposal returns before registering anything
//      when `ld->usingVarSourceIsBorrow` is set. A §28.10 borrow PIN
//      (`using var t2 := task;`, or a task-typed field read) therefore looked
//      owned here while owning nothing, and the chain handed the outer task's
//      teardown a frame this body never held — a double free of the
//      `bz_task_t*` plus a second cascade through the #1503 result disposer.
//      Asking one function makes "the obligation moved is the obligation
//      registered" structural: a local with no `d.task` is a BORROW, it is
//      §30.5 kind 3, and its real owner must keep disposing it.
const ast::LocalDecl* Emitter::chainedReturnOwnedTaskSource(
    const ast::Expr& operand) {
    const auto* id = dynamic_cast<const ast::IdentifierExpr*>(&operand);
    if (!id) return nullptr;
    auto* ls = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    if (!ls) return nullptr;
    const auto* ld = dynamic_cast<const ast::LocalDecl*>(ls->decl);
    if (!ld) return nullptr;
    const sema::TypeRef* taskTy = taskTypeOfLocal(ld);
    if (!taskTy) return nullptr;
    if (!patternAResultDisposerFor(taskTy)) return nullptr;   // (1)
    return taskLocalOwnsFrame(ld) ? ld : nullptr;             // (2)
}
// fix #3126 (§30.5 "Pattern A result slots are of three kinds", kind 2 —
// *Chaining from a scope-bound source*, MOVE-OUT HALF, v0.254): the
// `ParameterSymbol` of the `owned` parameter a `return await <operand>` chains
// FROM. The sibling of `chainedReturnOwnedTaskSource` for parameters — a kind 2
// source is one or the other, never both, because an identifier resolves to
// exactly one symbol kind.
//
// §30.5 kind 2 (move-out half): "When the source of `return await <source>`
// is an `owned` parameter of the enclosing async method, the transfer into the
// chained slot is an ordinary §28.3 **move-out** of the parameter: it is
// thereby moved out, so §30.1's dispose-at-terminal-state rule for not-moved-
// out `owned` parameters does not apply to it — the outer task's teardown
// disposes the chained task instead."
//
// Two predicates are ASKED rather than re-derived, mirroring the local arm so
// the two agree:
//   (1) `taskFamilyTypeFromParam` + `patternAResultDisposerFor` — the same
//       Task-family + Pattern-A classification. A non-`Task` parameter, a
//       `Task<value/string/runtime-managed T>` parameter (no borrow), or an
//       `OwningTask<T>` parameter (Pattern B — await takes the result, kind 1
//       owns it) is NOT chainable.
//   (2) The parameter is an `owned` parameter (a borrow parameter would be
//       §30.5 kind 3, no transfer possible). The ownership pass sets
//       `iteratorAutoDispose` for every `owned` parameter whose body never
//       discharges it on any path; the chained-edge suppression below (via
//       `nullStateMachineOwnedParamCapture`) is the per-edge "moved-out"
//       flag — null-guarded in `emitAsyncOwnedParamAutoDispose` (#3125) —
//       that converts that undischarged flag into the §30.5 move-out half
//       specifically on this return edge, exactly as the local arm's nulled
//       local-slot does.
//
// THE DEFECT fixed here (#3126). Pre-fix the kind-2 move-out half was never
// detected for an `owned` parameter source — this function returned null — so
// `lowerStmt(ReturnStmt)` kept the kind-1 disposer attach path. The outer task
// then OWNED the borrowed result through BOTH the §30.1 auto-drop (which now
// correctly routes Task-family to `bz_task_free` after #3125, freeing the
// chained Cell) AND the kind-1 per-`T` disposer (attached to the outer task
// at the same return site), so the outer task's destructor freed the SAME Cell
// a second time — measured on the §30.5 kind 2 repro as
// `heap-use-after-free in bz$async$Main$Resume`, freed by the #1503 per-T
// disposer. After #3125's routing fix removed the wild-jump, the SEGV went
// away but the semantic double-owner remained; this fix removes the second
// owner by chaining the parameter (kind 2) and nulling its frame slot, so the
// outer task owns the source task transitively and the §30.1 auto-drop no
// longer fires for this parameter on this edge.
//
// Returns null for every kind-3 BORROWED source (a plain non-`owned`
// parameter — its frame slot is never in this auto-drop set, and chaining it
// would dispose a frame the body never owned); this is recorded and not a
// defect. // per §30.5 kind 2, v0.254
sema::ParameterSymbol* Emitter::chainedReturnOwnedTaskParamSource(
    const ast::Expr& operand) {
    const auto* id = dynamic_cast<const ast::IdentifierExpr*>(&operand);
    if (!id) return nullptr;
    auto* ps = dynamic_cast<sema::ParameterSymbol*>(ctx_.exprSymbol(*id));
    if (!ps || ps->modifier != "owned") return nullptr;
    const sema::TypeRef* taskTy = taskFamilyTypeFromParam(ps);
    if (!taskTy) return nullptr;
    if (!patternAResultDisposerFor(taskTy)) return nullptr;   // (1)
    return ps;
}
// Not admitted here:
//   - every kind-3 BORROWED source (a plain borrow parameter, a `using var` pin,
//     a field read, a static task field, etc.) — fixed by `chainedReturnBorrowed
//     TaskSource` below (#3125), a sibling predicate that admits every Pattern A
//     source this body does NOT own.
//   - an `owned` PARAMETER source — fixed by `chainedReturnOwnedTaskParamSource`
//     (#3126), a sibling predicate that admits exactly that row and suppresses
//     the §30.1 frame auto-drop on the chained edge.
//
// fix #3125: §30.5 Pattern A **kind 3** — `return await <borrowed source>`.
//
//   "When the source is a **borrow** — an admitted static task field or
//    property, an `owned` field of `this` read without `move`, an owning-
//    collection slot, a borrowing-iteration variable, or any other admitted
//    borrowed operand — no ownership transfers: the outer task's result
//    slot records a **borrow through the source task**, and the outer task's
//    teardown disposes **nothing** on that link."
//
// Companion to chainedReturnOwnedTaskSource (kind 2): that one returns non-null
// only when the body OWNS the source's frame; this one returns true only when
// the body has a BORROW of a Pattern A source — i.e. the operand's static type
// is a `Task<T:class>` the body does not own. Mutual exclusion is what makes
// the same return-statement site able to call exactly one of three arms
// (kind 1 disposer attach / kind 2 chain / kind 3 dispose-nothing) without
// any overlap.
//
// Both predicates MUST agree on what "Pattern A" means, so they share the
// single source of truth — patternAResultDisposerFor. Asking it directly is
// what keeps this from drifting away from chainedReturnOwnedTaskSource's
// decision (which itself asks it the same way). The two complementary
// predicates therefore cover exactly the rows where an `await` inside a
// `Task<T:class>`-returning async method can appear:
//
//   chainedReturnOwnedTaskSource:   CallExpr (anonymous producer)        → kind 2
//                                  IdentifierExpr + owns-the-frame local → kind 2
//                                  (Owned parameter source: still unfixed #3126/#3157.)
//
//   chainedReturnBorrowedTaskSource: anything else whose type is Pattern A → kind 3
//   (this function)
//
// Everything else (Task<value/string/runtime-managed> T, or OwningTask<T>):
// the `else if (asyncPatternAResultDisposer_)` arm in
// emitAsyncPatternAResultDecision is null, so no kind-1 disposer attaches —
// either because there is no result to dispose (value/string/runtime-managed)
// or because the await itself takes ownership (OwningTask<T>, Pattern B).
//
// Note the deliberate asymmetry: chainedReturnOwnedTaskSource returns the
// `LocalDecl*` because chainedReturnOwnedTaskSource's caller uses it to NULL
// the source's slot at scope-end deferral (Stmts.cpp ~2075). This function
// only needs a yes/no — the kind-3 path emits nothing on the outer task at
// all, so there is no source-slot to coordinate with.
bool Emitter::chainedReturnBorrowedTaskSource(const ast::Expr& operand) {
    const sema::TypeRef* ty = ctx_.exprType(operand);
    if (!patternAResultDisposerFor(ty)) return false;  // not Pattern A
    // Anonymous producer — kind 2 chained (handled by chainedReturnOwnedTaskSource).
    if (dynamic_cast<const ast::CallExpr*>(&operand)) return false;
    // Owned named local — kind 2 chained (handled by chainedReturnOwnedTaskSource).
    if (chainedReturnOwnedTaskSource(operand)) return false;
    // Everything else whose type is Pattern A is a borrow: a plain (non-owned)
    // parameter, an `owned` field of `this` read without `move`, a borrow
    // field, an owning-collection slot, a borrowing-iteration variable, an
    // admitted static task field/property, a §28.10 borrow PIN
    // (`using var t2 := task;` — registered no `d.task`, so this body never
    // owned the frame), or any other admitted borrowed operand.
    return true;
}


// fix #3960 (§30.5 "Pattern A result slots are of three kinds", v0.295):
// shared kind-1/2/3 DETECTION for the value expression that completes an
// async body. Extracted from lowerReturnStmt's inline detection (added by
// #3096/#3125/#3126/#3129), which read `rs->value` — the block body's
// `return <expr>;` operand. An expression-bodied async lambda/method has NO
// ReturnStmt node at all: §30.6 treats the WHOLE body expression as the
// implicit return value, so `lam.exprBody.get()` is the exact analogue of
// `rs->value.get()` here.
//
// THE DEFECT this closes (#3960). `emitAsyncLambda`'s expression-body
// completion branch (below, in the `if (lam.exprBody)` arm) called
// `emitAsyncComplete` directly and never called this detection OR
// `emitAsyncPatternAResultDecision` at all — so a §30.5 kind-1 "fresh owned
// class value" (`async lambda() => new Widget()`) attached NO result
// disposer, while the byte-for-byte equivalent block body
// (`async lambda() => do return new Widget(); end`) attached one. MEASURED
// (BEZEL_DUMP_IR=1, an explicit `() -> Task<Widget>` call-site annotation so
// both bodies derive the SAME declaredTaskTy, isolating this from the
// separate declaredTaskTy-derivation gap #3960 also named): the block form
// emits one `call void @bz_task_set_result_disposer`; the expression form
// emits zero.
//
// Sets asyncChainedReturn_ / asyncBorrowedReturn_ exactly as the pre-#3960
// inline block did (pure extraction for the existing ReturnStmt call site —
// no behavior change there); `valueExpr` may be null (a bare `return;`, never
// true for an expression body), a no-op then. MUST be called BEFORE
// lowerExpr(valueExpr) is invoked on the same expression: lowerAwait reads
// asyncChainedReturn_ to decide whether to suppress the source task's
// immediate free, and that decision has to be in place before the await
// lowers.
void Emitter::detectAsyncPatternAKind(const ast::Expr* valueExpr) {
    // Guard: asyncResultTy_ is a pointer type (class/string, not int/bool/struct).
    if (!valueExpr || smKind_ != SuspendKind::Await || !smStateStruct_ ||
        !asyncResultTy_ || !asyncResultTy_->isPointerTy())
        return;
    const auto* awaitUE = dynamic_cast<const ast::UnaryExpr*>(valueExpr);
    if (!awaitUE || awaitUE->op != "await" || !awaitUE->operand) {
        // fix #4285 (§30.5 "Pattern A result slots are of three kinds", kind
        // 1, v0.298): a non-`await` return in a Pattern-A `Task<T:class>`
        // body falls through to `emitAsyncPatternAResultDecision`'s kind-1
        // arm (LlvmBackend_Stmts.cpp), which attaches the per-T disposer to
        // EVERY such return UNCONDITIONALLY — nothing upstream ever verified
        // the operand is actually OWNED. §30.5 kind 1 is explicit that it is
        // not: "A fresh owned value (a `return` of an owned expression): the
        // task owns the result and its destructor disposes it directly" —
        // the parenthetical is the operative word, and neither kind 2 nor
        // kind 3 admits a bare (non-`await`) return at all.
        //
        // Per §28.3 *Producers*, a field/property/indexer read is ALWAYS a
        // borrow, with no exception for an `owned` field read without
        // `move`: "Field access `obj.f` where `f` is not `owned`: Borrowed
        // (source: `obj`)" and "Field access `obj.f` where `f` is `owned`:
        // Borrowed (source: `obj`)" (only "`move obj.f` where `f` is
        // `owned`" is Owned) — so `return h.item;` mints a Pattern-A task
        // whose destructor disposes a value it never owned. MEASURED
        // (`scripts/agent_check.sh --probe --asan`, #4285's repro, 300
        // iterations): heap-use-after-free in `bz$elemDispose`, called from
        // `bz_task_free` (bezel_runtime_concurrency.cpp:1156), freed earlier
        // by the value's real owner's own explicit `.Dispose()`.
        //
        // Reject the shapes the Producers table classifies as an
        // UNCONDITIONAL borrow (MemberAccessExpr / NullCondMemberExpr /
        // IndexExpr at the TOP LEVEL of the return value — `move` wraps the
        // operand in a UnaryExpr, so a genuinely-transferred `move obj.f`
        // does not match here and is left alone). An IdentifierExpr is
        // deliberately NOT flagged: it may name a genuinely-owned local or
        // `owned` parameter (a legitimate kind-1 return per §28.3 *Factory
        // methods and sourceless returns*'s admitted-source list, "an owned
        // frame local or `owned` parameter"), and proving that case needs
        // the ownership pass's own per-local flow state — deliberately out
        // of scope here to avoid a duplicated, drifting classification
        // (LANE_RULES §6) and a false-reject regression on that shape.
        // // per §30.5 kind 1, §28.3 Producers, v0.298
        // fix #4461 (§30.5 Pattern A kind 1, §30.6, v0.306): a Task-factory
        // `CallExpr` (`Task.FromOwnedResult(...)`, `Task.FromResult(...)`,
        // `Task.FromException(...)`) on a Pattern A `Task<T:class>` non-await
        // return returns a Task pointer whose value (a `bz_task_t*`, the
        // inner OwningTask/Task struct, NOT the class value T) lands in the
        // result slot the kind-1 result disposer reads as a T pointer — a
        // type-mismatch SEGV at the first Dispose (#1503's measurement path,
        // reproduced on this tree, probe1 from cycle-13 L6: 5/5 plain runs
        // SIGSEGV). The existing #4285 rejection set above covers the borrow-
        // shaped expressions the §28.3 Producers table marks as UNCONDITIONAL
        // borrows (MemberAccessExpr / NullCondMemberExpr / IndexExpr); extend
        // it to cover this Task-factory CallExpr shape with the same diagnostic,
        // since the diagnostic gates the codegen module from being produced
        // (`return nullptr` on `hasErrors()` in `generateModule`,
        // LlvmBackend_impl.hpp ~908) — the same mechanism #4285's existing
        // rejection set uses. Restricted to Task-factory members (not every
        // CallExpr) so genuine kind-1 factory calls that return a fresh owned
        // class value (`=> SomeFactory()` where SomeFactory returns a Widget,
        // NOT a Task<Widget>) continue to compile, matching the
        // narrow-to-known-shape discipline #4285's own set follows.
        // // per §30.5, §30.6, v0.306
        // narrow #5949 (§30.5, v0.338): under `Task<Object>` the member /
        // indexer shapes below are not rejected here. A value-typed or
        // `string` read (`return h.count;`, `return names[0];`) is boxed or
        // runtime-managed at the return - "no borrow and is not reached" -
        // and whether an `Object`-typed one is reached is #6050. Either way
        // the return attaches no disposer (asyncObjectResultNotProvablyOwned),
        // as before `Task<Object>` had one.
        const bool objectResultRuntimeManagedOperand =
            objectReclaimThunk_ &&
            asyncPatternAResultDisposer_ == objectReclaimThunk_ &&
            !isTaskFactoryCallExpr(valueExpr);
        if (asyncPatternAResultDisposer_ && !objectResultRuntimeManagedOperand &&
            (dynamic_cast<const ast::MemberAccessExpr*>(valueExpr) ||
             dynamic_cast<const ast::NullCondMemberExpr*>(valueExpr) ||
             dynamic_cast<const ast::IndexExpr*>(valueExpr) ||
             isTaskFactoryCallExpr(valueExpr))) {
            ctx_.diagnostics().report(
                Severity::Error, valueExpr->span.begin,
                "an async method returning a class-typed `Task<T>` (§30.5 "
                "Pattern A) may only `return` an OWNED expression on a "
                "non-`await` return path — §30.5 kind 1: \"a `return` of an "
                "owned expression: the task owns the result and its "
                "destructor disposes it directly.\" "
                "`Task.FromOwnedResult(...)` (and `Task.FromResult(...)`, "
                "`Task.FromException(...)`) returns an `OwningTask<T>` / "
                "`Task<T>` value whose Task pointer would land in the "
                "result slot the kind-1 disposer reads as a T pointer, a "
                "use-after-free once any consumer's `await` reads it. Add "
                "`await` (e.g. `=> await Task.FromOwnedResult(new T())`); "
                "for a block-bodied method use `return await "
                "Task.FromOwnedResult(...);` (§30.6, §30.5)");
        }
        return;
    }
    // §30.5 kind 2 (chained) — an anonymous producer, an OWNED LOCAL source,
    // or an OWNED PARAMETER source (#3126) transfers the source task into
    // the outer task's chained slot.
    if (dynamic_cast<const ast::CallExpr*>(awaitUE->operand.get()) != nullptr ||
        chainedReturnOwnedTaskSource(*awaitUE->operand) != nullptr ||
        chainedReturnOwnedTaskParamSource(*awaitUE->operand) != nullptr) {
        asyncChainedReturn_ = true;
        return;
    }
    // fix #3125: §30.5 Pattern A **kind 3** — every other Pattern A
    // `Task<T:class>` source this body does NOT own. Without this flag,
    // `emitAsyncPatternAResultDecision`'s `else if (asyncPatternAResultDisposer_)`
    // arm fires and attaches the kind-1 disposer, giving the borrowed result
    // TWO owners — heap-use-after-free + double free. Mutual exclusion with
    // kind 2 is structural: all three predicates share
    // patternAResultDisposerFor as their Pattern-A source of truth, so only
    // one can fire on any given operand.
    if (chainedReturnBorrowedTaskSource(*awaitUE->operand))
        asyncBorrowedReturn_ = true;
}

// fix #3960 companion: the kind-2 CHAINED deferral half, extracted from the
// two (pre-existing, already byte-for-byte identical) copies in
// lowerReturnStmt — the finally-routed branch and the non-finally branch.
// Null the source's own scope-end disposal slot so the ordinary scope-end /
// auto-drop disposal that runs immediately AFTER this call does not
// double-dispose the task this edge is about to move into the outer task's
// chained slot (§30.5: "the chained-slot arrangement defers its disposal
// from the frame's scope end to the outer task's teardown"). The caller must
// gate this on its own `chainedReturn` flag (as both existing call sites do)
// and pass the SAME valueExpr given to detectAsyncPatternAKind.
void Emitter::deferChainedAsyncReturnSource(const ast::Expr* valueExpr) {
    const auto* awaitUE = dynamic_cast<const ast::UnaryExpr*>(valueExpr);
    if (!awaitUE || awaitUE->op != "await" || !awaitUE->operand) return;
    if (const ast::LocalDecl* srcLd =
            chainedReturnOwnedTaskSource(*awaitUE->operand)) {
        auto sit = locals_.find(srcLd);
        if (sit != locals_.end()) {
            llvm::Type* sety = nullptr;
            llvm::Value* saddr = boxedStorage(sit->second, sety);
            builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                 saddr);
        }
    } else if (chainedReturnOwnedTaskParamSource(*awaitUE->operand)) {
        // fix #3126 (§30.5 kind 2, v0.254): the MOVE-OUT HALF — `await
        // <owned parameter>`. The dispensation targets the FRAME capture
        // slot (the §30.1 auto-drop reads it), not a local slot.
        nullStateMachineOwnedParamCapture(awaitUE->operand.get());
    }
}


void Emitter::emitAsyncMethod(sema::MethodSymbol* ms, llvm::Function* fn,
                              const CallableInfo& ci) {
    if (!ci.stmts) return;
    // fix #6837/#6838 (§9.4, §30.1, v0.340): the Resume/MoveNext bodies of an
    // async/iterator member on an enum (or an extension over one) are emitted
    // here, not in emitFunctionBody, so `this` needs the same CG30 enum-receiver
    // wiring (enumTypeOf): without it `int(this)` read an unsigned-backed
    // value as signed and `case this` arms could not resolve.
    const sema::TypeSymbol* savedEnumRecv_ = currentEnumMethod_;
    if (!symbol_queries::isStaticMethod(ms)) {
        if (ms->parent && ms->parent->kind == ast::TypeDeclKind::Enum) {
            currentEnumMethod_ = ms->parent;
        } else if (isExtensionMethod(ms) && ms->extensionDecl &&
                   ms->extensionDecl->targetType) {
            if (auto* ert = ctx_.resolvedType(*ms->extensionDecl->targetType))
                if (ert->declaration &&
                    ert->declaration->kind == ast::TypeDeclKind::Enum)
                    currentEnumMethod_ = ert->declaration;
        }
    }
    auto restoreEnumRecv_ = llvm::make_scope_exit(
        [&] { currentEnumMethod_ = savedEnumRecv_; });
    // fix #2895 (§29.3 / §30.1 / §30.7, v0.240): retract the entire
    // suspend/resume frame on every exit (including the diagnostic early
    // returns below). Replaces the partial clear inside the Resume body
    // block, which left smStateGEP_/smKind_/smStateBBs_/smDoneBB_/
    // smNextSuspendState_/smForInSrcFields_ live for the next function.
    StateMachineFrameScope smFrameScope(*this);
    // fix #3705 (§27.5 / §28.9 / §28.11 / §30.2, v0.286): the two save/restore
    // halves this emitter never had. `emitAsyncMethod` re-establishes the §27.5
    // capture-cell family AND the borrowing-collection reclaim family for
    // `resumeFn` in the pre-scan block below (since #1416/#1418 and
    // #2132/#2142/#2143 respectively), but is ALSO reached mid-emission of an
    // OUTER body by `buildSpecializedMethodFn` (LlvmBackend_Calls2.cpp ~L12080)
    // when a generic async method is monomorphized inside one. That site saves
    // the unwind, string and closure-release sets — it never grew a save for
    // either of these two families, which is exactly the asymmetry the #3500
    // comment on `CaptureReclaimSetScope` names ("which `emitAsyncMethod`
    // already trips over today") and which issue 3705 asked this lane to audit.
    //
    // MEASURED on r12-cycle-1 (`bezelc --sanitize=address`, LSan on, 200
    // activations), a generic async method specialised inside an outer async
    // body that then declares one of its own:
    //   outer `var ys: Array<int> := [5, 6, 7]`      24000 B / 400 allocs
    //   outer `var g: () -> int := lambda() => k+1`    800 B / 200 allocs
    // Both are the outer body's OWN reclaims silently going un-registered
    // because its five/four gate tokens still name the specialisation's
    // resumeFn. Direction is a LEAK in both cases; RESTORING a saved set can
    // only put back a registration the outer body would have made anyway — it
    // cannot arm a disposal that was not already armed before this emitter ran.
    // // per §27.5, §28.9, §28.11
    CaptureReclaimSetScope captureReclaimScope(*this);
    BorrowingReclaimSetScope borrowingReclaimScope(*this);
    // fix #3699 (§15.3 / §29.7 / §30.2, v0.286): and the same half for the
    // §15.3 (#747) move-only inline-array TRANSFER set, whose re-establishment
    // for `resumeFn` this commit adds in the pre-scan block below.
    MoveOnlyArrayTransferScope moveOnlyArrayScope(*this);
    smKind_ = SuspendKind::Await;
    // fix #8867 (§28.14 / §28.9 / §30.1, v0.359): save/restore the closure-pin
    // publication around this emission. `emitAsyncMethod` is re-entered by a
    // NESTED emission — a generic async method monomorphized inside this body
    // (buildSpecializedMethodFn) — and that nested emission publishes ITS
    // frame's hold in the same two members. Without the save/restore the
    // nested emission would take this frame's hold away from this frame's
    // teardown (its terminal edge would then release the OUTER frame's
    // closure against the NESTED frame's field index — a wild release), or
    // leave this frame's +1 unreleased (a leak). Restoring at the end keeps
    // each frame's hold its own.
    const StateMachineFrame* savedAsyncClosurePinFrame_ = asyncClosurePinFrame_;
    std::vector<unsigned> savedAsyncClosurePinFields_;
    savedAsyncClosurePinFields_.swap(asyncClosurePinFields_);
    // fix #8954 (§30.1 / §28.9, v0.359): the STRING pin needs the SAME
    // save/restore — it is the same publication, reached through the same
    // nested emission (a generic async method monomorphized inside this
    // body), but it had the plain CLEAR at the end of this function instead.
    //
    // WHY THE STRING PIN IS THE WORSE HALF. The closure twin's release reads
    // the field indices through the PUBLISHED frame's own struct type
    // (`asyncClosurePinFrame_->structTy`), so a stale publication can only
    // mis-release a closure. The string twin's release GEPs the field indices
    // through `smStateStruct_` — the CURRENTLY emitting method's struct type —
    // while the field indices belong to the frame that PUBLISHED them. So a
    // nested emission that inherits the enclosing method's indices releases
    // the ENCLOSING frame's word against the NESTED frame's layout: a wild
    // pointer, dereferenced by `bz_string_release` (§28.9) — the SEGV of
    // #8954.
    //
    // Swapping the list out makes the nested emission's own list start EMPTY
    // (exactly as the closure pin's swap above does), so the indices cannot
    // mix; and RESTORING the enclosing publication at the end keeps the
    // enclosing frame's own +1 reachable by the enclosing frame's teardown
    // (without the restore, the enclosing frame's hold leaks).
    const StateMachineFrame* savedAsyncStringPinFrame_ = asyncStringPinFrame_;
    std::vector<unsigned> savedAsyncStringPinFields_;
    savedAsyncStringPinFields_.swap(asyncStringPinFields_);

    // §30.9 / §31.2 (#438): `await` is now supported in a try BODY, a catch ARM
    // BODY, and a FINALLY (lowerTry lowers each handler's resume block in place
    // and frame-backs the handler-context allocas + the in-flight exception so
    // they survive a cross-thread suspend). The ONE remaining deferred position is
    // an `await` in a catch GUARD (`catch E when await ...`): the guard runs
    // during catch DISPATCH, before the arm scope / caught-exception state exist,
    // so resuming there would have to re-run the dispatch sequence. Reject that
    // sub-case with a clear diagnostic + safe stub so no malformed IR escapes.
    if (awaitInDeferredTryPosition(*ci.stmts)) {
        ctx_.diagnostics().report(
            Severity::Error,
            ms->decl ? ms->decl->span.begin : SourceLocation{},
            "not yet implemented: `await` inside a catch GUARD (`catch ... when "
            "await ...`) — the guard runs during catch dispatch, before the "
            "handler scope exists, so resuming there is a deferred increment "
            "(`await` in a try BODY, a catch arm body, or a `finally` is "
            "supported) (§30.9)");
        // Emit a minimal well-formed body so no malformed IR escapes: alloc the
        // task, complete it with a zero/default result, and return it (or the
        // exit code for async Main). The diagnostic above fails the compile.
        emitAsyncStub(ms, fn, ci);
        return;
    }

    // Determine the result element type T from the return type's generic arg.
    //   Task           → no result value (asyncResultTy_ = null)
    //   Task<T>        → T
    //   OwningTask<T>   → T (Pattern B; ownership transfer is the awaiter's job)
    llvm::Type* resultTy = nullptr;
    const sema::TypeRef* resultSemaTy = nullptr;
    const sema::TypeRef* declaredTaskTy = nullptr;
    if (ci.returnType) {
        auto* retRef = ctx_.resolvedType(*ci.returnType);
        declaredTaskTy = retRef;
        if (retRef && !retRef->genericArgs.empty() && retRef->genericArgs[0]) {
            resultSemaTy = retRef->genericArgs[0];
            resultTy = lowerTypeRef(resultSemaTy);
        }
    }
    asyncResultTy_ = resultTy;
    // §30.1 / §7.2 (#493): keep the sema TypeRef for T so emitAsyncComplete
    // can detect a nullable value type and wrap the returned plain value.
    asyncResultSemaType_ = resultSemaTy;
    // fix #10810 (§30.3, §28.9, §14.1, v0.363): a GENERIC async method is
    // emitted once per instantiation, and its `Task<T>` result is a
    // `Task<string>` when the active substitution binds a bare `T` to
    // `string`. Every consumer of this field (the return edge's
    // `bz_task_str_result_prepare` arming, the #9726 / #9756 mints) keys on
    // a literal `string`, so record the SUBSTITUTED type: the generic body
    // then takes the slot's reference of its own exactly as the non-generic
    // `Task<string>` body does. Without it the slot held the returned
    // by-value parameter's borrow bare (MEASURED: `G<T>(x: T): Task<T>`
    // returning `x` at T=string, a heap-use-after-free on the first
    // `.Result` read). Only the `string` binding is substituted here.
    if (resultSemaTy && !resultSemaTy->nullable &&
        isBareTypeParamRef(resultSemaTy) &&
        stringUnderActiveSubst(resultSemaTy))
        asyncResultSemaType_ = resolveTypeParamRef(resultSemaTy);
    // §30.5 / #1503: Pattern A (Task<T:class>) always owns its produced
    // result directly; compute the per-T disposer once here from the
    // declared return type. lowerStmt(ReturnStmt) attaches it to the outer
    // task at each non-chained `return <owned>` site. Null for `Task`,
    // `Task<non-class T>`, and `OwningTask<T>` (Pattern B).
    asyncPatternAResultDisposer_ = patternAResultDisposerFor(declaredTaskTy);
    // §30.3 / §28.9 (v0.361): a `Task<string>` result is a RUNTIME-MANAGED
    // reference (§28.9 *Held while referenced*) and the slot's reference is
    // the PRODUCER's to give back — but the give-back is NOT this field's
    // business. `asyncPatternAResultDisposer_` is the §30.5 Pattern-A
    // CLASSIFICATION (the task owns a class-typed result and disposes it at
    // its teardown), and the #4285 / #6306 rejection keys on it: a non-null
    // answer there refuses an async `Task<string>` that `return`s a storage
    // read (`return xs[0];`, `return k.V;`) — programs that are valid and
    // that the base compiles (MEASURED, fix-forward of #10771: arming the
    // disposer here made them fail to compile).
    //
    // So the string's give-back is armed at the RETURN EDGE instead, on the
    // producer's own task, through the runtime's `bz_task_str_result_prepare`
    // (the slot's reference of its own, §28.9, given back at the task's
    // teardown) — see the async return edge in LlvmBackend_Stmts.cpp. The
    // Pattern-A classification is untouched.

    // Build the kind-agnostic frame with three trailing async fields:
    //   [.. ] outerTask (ptr), [.. ] pendingTask (ptr), [.. ] spillArea (ptr).
    // Layout: { ptr vtable, i32 state, captures..., locals...,
    //           ptr outer, ptr pending, ptr spill }
    // §30.2 / §30.13 (#439-followup): `spill` points at a SEPARATELY-calloc'd
    // heap region holding the anonymous cross-suspend temporaries that
    // fixupSuspendDominance would otherwise leave in function-local stack slots
    // (e.g. the pre-suspend operand of `total + await f()`). Those slots are
    // garbage after a real cross-thread resume (the worker has a fresh stack), so
    // such temporaries must round-trip the HEAP frame like named locals do. The
    // spill area is appended as a side region (rather than grown into this struct,
    // whose body is already finalized) and pointed-to from a frame field so the
    // single `state` pointer that bz_task_then carries across the thread boundary
    // reaches it. It is lazily calloc'd on the first resume entry (see
    // fixupSuspendDominance) and stays null when the body has no such temporary.
    StateMachineFrame frame = buildStateMachineFrame(
        ms, *ci.stmts, {ptrTy(), ptrTy(), ptrTy()},
        std::string("async.") + std::string(ms->name));
    auto* stateStructTy = frame.structTy;
    const unsigned STATE_FIELD = frame.stateField;
    const unsigned OUTER_TASK_FIELD = frame.currentValField;        // first trailing
    const unsigned PENDING_TASK_FIELD = frame.currentValField + 1;  // second trailing
    const unsigned SPILL_PTR_FIELD = frame.currentValField + 2;     // third trailing
    asyncOuterTaskField_ = OUTER_TASK_FIELD;
    asyncPendingTaskField_ = PENDING_TASK_FIELD;
    asyncSpillPtrField_ = SPILL_PTR_FIELD;
    // §30.1 (#1521): publish this frame so emitAsyncComplete (every normal
    // completion site) and the async.fault boundary below can dispose any
    // `owned`/move-only-value parameter Ownership.cpp flagged
    // iteratorAutoDispose (never discharged on any path) — the frame-transfer
    // + terminal-state auto-dispose §30.1 requires. Cleared at the end of
    // this function.
    asyncOwnedParamFrame_ = &frame;

    bool isInstance = !symbol_queries::isStaticMethod(ms);
    // fix #3536: qualify with the owning class — see the identical rationale
    // at the sync-iterator mint (LlvmBackend_Iterators.cpp, `emitIteratorMethod`).
    std::string prefix = std::string("bz$async$") +
                         [this, ms]() -> std::string {
                             // fix #3639: see LlvmBackend_Iterators.cpp
                             // `emitIteratorMethod`'s identical lambda for the
                             // full rationale. The body MUST stay identical
                             // at all three emit sites (iterator + async
                             // method + async iterator) — these three sites
                             // are the "one qualifier" the issue itself names,
                             // and a future extraction to a single header-side
                             // shared authority is a local rename rather
                             // than a three-site audit only if they stay in
                             // lock-step today.
                             if (isExtensionMethod(ms)) {
                                 const ast::ExtensionDecl* ed = ms->extensionDecl;
                                 if (ed && ed->targetType) {
                                     if (const sema::TypeRef* rt = ctx_.resolvedType(*ed->targetType);
                                         rt && rt->declaration)
                                         return type_identity::mangledTypeName(rt->declaration);
                                     if (ed->targetType->name && !ed->targetType->name->parts.empty())
                                         return std::string(ed->targetType->name->parts.back());
                                 }
                                 return "";
                             }
                             return type_identity::mangledTypeName(ms->parent);
                         }() +
                         "$" + std::string(ms->name) + "$";

    // --- Resume(ptr completedTask, ptr frame) -> void ---
    // The bz_task_then continuation ABI is void(void* task, void* state); the
    // frame is the state.
    auto* resumeTy = llvm::FunctionType::get(
        llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}, false);
    auto* resumeFn = llvm::Function::Create(
        resumeTy, llvm::Function::InternalLinkage, prefix + "Resume",
        module_.get());
    asyncResumeFn_ = resumeFn;

    // --- ENTRY (= the original method body): alloc task + frame, drive once ---
    {
        currentFn_ = fn;
        currentThis_ = nullptr;
        locals_.clear(); paramSlots_.clear(); refParams_.clear();
        disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
        propagateBB_ = nullptr; unwindTarget_ = nullptr;
        currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0;
        pendingArgsDisposal_.reset();
        llvm::AllocaInst* asyncMainArgsSlot = nullptr;  // fix #6231
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
        builder_.SetInsertPoint(entry);
        // fix #633 / §33.4: async Main(args: Array<string>) has C ABI signature
        // `i32(i32 argc, ptr argv)`.  Build Array<string> before spilling params
        // into the heap frame so the frame capture gets the real pointer.
        if (isMain(ms) && !ms->params.empty()) {
            auto argIt = fn->args().begin();
            llvm::Value* argc = &*argIt++;
            llvm::Value* argv = &*argIt;
            auto* bz_args_fn = runtime_.declare("bz_args_array", ptrTy(), {i32(), ptrTy()});
            llvm::AllocaInst* argsSlot = entryAlloca(ptrTy());
            builder_.CreateStore(
                builder_.CreateCall(bz_args_fn, {argc, argv}, "main.args"),
                argsSlot);
            paramSlots_[ms->params[0]] = argsSlot;
            // fix #6231 (§33.4 / §28.3, v0.338): the args array is freed HERE,
            // in `main`, after the Main task settles (below) — not through
            // pendingArgsDisposal_. The body lowers in Resume, whose root
            // dispose frame is pushed by hand and never drains that pending
            // Disposal, so it stayed armed: the args array leaked, and the
            // first nested body that opened a root scope (a block lambda, a
            // `Domain.Spawn` body) drained it and emitted a free of THIS
            // function's alloca ("Referring to an instruction in another
            // function!").
            asyncMainArgsSlot = argsSlot;
        } else {
            bindParameters(fn, isInstance, &ms->params);
        }

        // outerTask = bz_task_alloc()
        auto* allocFn = runtime_.declare("bz_task_alloc", ptrTy(), {});
        llvm::Value* outerTask = builder_.CreateCall(allocFn, {}, "async.task");

        // frame = calloc(1, sizeof(Frame))
        uint64_t stSz = module_->getDataLayout().getTypeAllocSize(stateStructTy);
        auto* callocFn2 = runtime_.declare("calloc", ptrTy(), {i64(), i64()});
        llvm::Value* st = builder_.CreateCall(
            callocFn2, {builder_.getInt64(1), builder_.getInt64(stSz)},
            "async.frame");

        // state = 0
        llvm::Value* stateField =
            builder_.CreateStructGEP(stateStructTy, st, STATE_FIELD);
        builder_.CreateStore(builder_.getInt32(0), stateField);
        // outerTask field
        llvm::Value* otField =
            builder_.CreateStructGEP(stateStructTy, st, OUTER_TASK_FIELD);
        builder_.CreateStore(outerTask, otField);
        // fix #3460 (§28.3 / §30.1): the heap frame holds a strong reference to
        // its own outerTask for the frame's lifetime. The retain runs BEFORE
        // the synchronous drive (which may immediately call emitAsyncComplete
        // and free the frame on a body with no awaits) and BEFORE the entry
        // returns outerTask to the caller (whose bz_task_free from `using var`
        // scope-end can otherwise race the worker's resume continuation). The
        // matching release is in emitAsyncComplete and the fault-boundary
        // block (just before `free(self)`). Without this retain the worker's
        // `mov OUTER_TASK_FIELD, %rdi` would be a use-after-free when the
        // caller's release wins the race against the resume — the
        // `heap-use-after-free in bz$async$M.C$Fill$Resume` of #3460.
        auto* retainFn = runtime_.declare("bz_task_retain",
                                          llvm::Type::getVoidTy(llvm_), {ptrTy()});
        builder_.CreateCall(retainFn, {outerTask});
        // fix #3460 (§28.3 / §30.1): for an INSTANCE method, the heap frame
        // also holds a *borrow* on `this` for the frame's lifetime. Classes
        // in Bezel are single-owner (no per-class refcount), so a borrowed
        // `this = c` cannot keep c alive through refcounting alone. The
        // borrow tracker (runtime side table) lets the OWNER's dispose site
        // (`using var c := new C()` scope-end) block until the frame's
        // emitAsyncComplete has run and released the borrow — closing the
        // race where main's `free(c)` wins against the worker's resume read
        // of `this._h` (the 24-byte-block UAF of #3460). The borrow is
        // unconditional for instance methods; a method whose body never
        // suspends registers + immediately releases inside emitAsyncComplete,
        // leaving the OWNER's wait a no-op.
        if (isInstance) {
            // fix #3460 (§28.3 / §30.1): register the borrow ONLY when
            // currentThis_ is set — this matches the three release sites
            // (emitAsyncComplete, named-method fault, lambda fault) all of
            // which gate on `if (currentThis_)`. The earlier
            // `arg_begin()`-fallback form was asymmetric: it would register
            // against the wrong pointer for an `isInstance` method that
            // reached this site without currentThis_ bound (e.g. an extension
            // method lowered as an instance shape, or a builder that
            // populated the frame before bind-this ran) and the OWNER's
            // `bz_wait_for_borrows(this)` would then block on the wrong
            // address forever. With this gate the register/release pair is
            // symmetric: any frame that registers a borrow releases the
            // borrow, the OWNER's wait unblocks, and a frame whose body has
            // no `this` simply does not touch the side table at all.
            if (currentThis_ && currentThis_->getType()->isPointerTy()) {  // #6837: a scalar enum/primitive `this` has no borrow to track
                auto* registerBorrowFn =
                    runtime_.declare("bz_register_borrow",
                                     llvm::Type::getVoidTy(llvm_), {ptrTy()});
                builder_.CreateCall(registerBorrowFn, {currentThis_});
            }
        }
        // captures (this + params)
        emitFrameCaptureStores(frame, st);

        // fix-forward #5262-ff (§30.1 "Borrowed parameters, `this`, and
        // captures are held until settlement" / §4.6 / §28.9, v0.313): retain
        // every by-borrow `string`/`string?` formal INTO the async frame.
        //
        // §30.1 states the rule this implements verbatim: "An async method's
        // plain (non-`owned`) parameters of class or interface type, its `this`
        // receiver, and an `async` lambda's captures are borrows captured into
        // the state-machine frame — held not for the duration of the
        // synchronous call but until the task SETTLES."
        //
        // #5262's pin is a CALLER-side retain released on the call's
        // normal-return edge. For an async callee that edge arrives at the
        // FIRST SUSPENSION — the call returns its `Task` there (§30.1: the
        // method "suspends and returns its `Task` to the caller"), while the
        // body resumes later in `bz$async$…$Resume` on another frame. So the
        // caller's +1 is gone before the resumed body reads the parameter, and
        // a callee that stored over the aliased field in between has freed it.
        // MEASURED (v1 review, r23-c28 d68dab26): `c.TwiceAsync(c.Val,
        // "q"+i)` with an `await Task.Delay(0)` between the stores and the
        // read SEGVs in `bz_string_to_utf8z` with frame #1
        // `bz$async$M.C$TwiceAsync$Resume` on thread T3 via `domain_drain`.
        //
        // The retain is taken HERE, in the entry function, before the frame is
        // driven even once, so it is live across every suspension; the
        // matching release is at frame teardown (both terminal edges — the
        // success edge in `emitAsyncComplete` and the fault boundary). The
        // same `isStringPinFormalType` predicate the caller's pin uses
        // applies, so the two agree on which arguments are pinned; a null
        // `string?` retains and releases nothing (§28.9: `bz_string_retain`
        // and `bz_string_release` are both no-ops on null).
        //
        // Deliberately NOT gated on whether the body assigns to the parameter:
        // `retainAssignedStringParams` (Setup.cpp) mints a +1 per ACTIVATION
        // for a parameter the body assigns to, which is a different quantity
        // (it pairs with the drop-on-overwrite release, so it must scale with
        // activations). This is the frame-lifetime half §30.1 asks for, and
        // the two are additive — a surplus retain leaks, never over-releases.
        for (sema::Symbol* sym : ms->params) {
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(sym);
            if (!ps || !ps->modifier.empty()) continue;
            const sema::TypeRef* pty =
                ps->resolvedDeclType
                    ? ps->resolvedDeclType
                    : (ps->declType ? ctx_.resolvedType(*ps->declType)
                                    : nullptr);
            // fix #10810 (§30.1, §28.9, §14.1, v0.363): read the formal at the
            // ACTIVE substitution (the iterator frame's twin,
            // isIteratorFrameStringPinCapture, already does), so a generic
            // async method's `x: T` at T=string is held by the frame too.
            // Unresolved, the frame held the caller's argument raw and the
            // body resumed after the caller had released it (MEASURED:
            // `G<T>(x: T): Task<T>` with `await Task.Delay(0); return x;`
            // at T=string, a heap-use-after-free).
            if (!isStringPinFormalType(resolveTypeParamRef(pty))) continue;
            auto it = paramSlots_.find(sym);
            if (it == paramSlots_.end() || !it->second) continue;
            llvm::Value* v =
                builder_.CreateLoad(ptrTy(), it->second, "async.pinparam");
            refs_->emitStringRetain(v);
            // Record the frame capture field holding this parameter, so
            // emitAsyncStringParamRelease drops the SAME value at teardown.
            // The capture list is `this` followed by the params, in the order
            // emitFrameCaptureStores walked them, so the field index is
            // captureStart + the parameter's position in that list.
            for (std::size_t ci = 0; ci < frame.captures.size(); ++ci) {
                if (frame.captures[ci].first != sym) continue;
                asyncStringPinFields_.push_back(
                    frame.captureStart + (unsigned)ci);
                break;
            }
        }
        // fix #8867 (§28.14 *Call-bounded × deferred activation*, shape (1)
        // "Frame residence" / §28.9 / §30.1, v0.359): the same hold for a
        // PLAIN (call-bounded) function-typed PARAMETER.
        //
        // §28.14 states it: "A callee whose call mints a deferred-activation
        // frame (the kinds of §28.3 *Deferred-activation callees*: an `async`
        // callee's task; …) holds a plain function-typed parameter in that
        // frame, and frame residence is not an escape sink: the
        // deferred-activation return type is the signature-level announcement
        // of the retention. The bound is the frame's life (K6.1): a task's
        // settlement (§30.1)." So the async method's frame takes its OWN +1
        // on the closure cell here, and the terminal edge drops exactly that
        // +1 — the async twin of the async ITERATOR's capture-store retain
        // (#2609, below) and of the borrowed-string-parameter hold above.
        //
        // WHY THE FRAME MUST HOLD IT. The callee's body runs after the call
        // returns its Task (§30.1), possibly after a suspension on another
        // thread, so the closure must stay alive until the task settles. The
        // caller's producer +1 is dropped at the call site (the call-bounded
        // arm of `prepareCallClosureArgRelease`), so without this retain the
        // frame would hold a raw pointer to a freed cell — a use-after-free
        // when the resumed body invokes the callback — and the producer's +1
        // would leak (the defect #8867 reports: 64 B per call, MEASURED).
        //
        // bz_closure_retain is null-safe, so a nullable function-typed formal
        // is safe to hold.
        for (std::size_t ci = 0; ci < frame.captures.size(); ++ci) {
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                frame.captures[ci].first);
            if (!ps) continue;                   // 'this' capture — skip
            // Only a PLAIN (empty-modifier) formal is call-bounded (§28.14):
            // a `scoped` formal is storage-bounded (the callee may store the
            // callback, and owns it), an `owned` formal transfers ownership
            // in, and a `ref`/`out` formal aliases the caller's location.
            // Each of those has its own discharge; none of them is this hold.
            if (!ps->modifier.empty()) continue;
            sema::TypeRef* pt = paramTypeOf(ps);
            if (!pt || pt->kind != sema::TypeRef::Kind::Function) continue;
            unsigned fieldIdx = frame.captureStart + (unsigned)ci;
            llvm::Value* fptr =
                builder_.CreateStructGEP(frame.structTy, st, fieldIdx);
            llvm::Value* cl =
                builder_.CreateLoad(ptrTy(), fptr, "async.clcap");
            refs_->emitClosureRetain(cl);
            asyncClosurePinFields_.push_back(fieldIdx);
        }
        // fix #7841 (§30.1, §26.7, §28.9, v0.355): the same hold for the
        // `this` of an `extension string` member. §30.1 names "its `this`
        // receiver" beside the plain parameters as a borrow "held ... until
        // the task SETTLES", and such a receiver is a borrowed `string`
        // exactly like the formals pinned above — but the loop above walks
        // `ms->params` only, so the frame held the caller's pointer raw and
        // a resumed body (`await Task.Delay(1); return this.Length;`) read a
        // string the caller had already released. The `this` capture is the
        // frame capture whose symbol is null (emitFrameCaptureStores).
        // The retain reads the value back from that frame field, so it is
        // the very pointer the teardown release will load.
        if (isStringExtensionMethod(ms)) {
            for (std::size_t ci = 0; ci < frame.captures.size(); ++ci) {
                if (frame.captures[ci].first != nullptr) continue;
                const unsigned fi = frame.captureStart + (unsigned)ci;
                if (fi >= frame.structTy->getNumElements() ||
                    !frame.structTy->getElementType(fi)->isPointerTy())
                    break;
                refs_->emitStringRetain(builder_.CreateLoad(
                    ptrTy(), builder_.CreateStructGEP(frame.structTy, st, fi),
                    "async.pinthis"));
                asyncStringPinFields_.push_back(
                    frame.captureStart + (unsigned)ci);
                break;
            }
        }
        // Publish the frame for the teardown release. Cleared at the end of
        // this function alongside asyncOwnedParamFrame_, so a nested emission
        // that completes its own frame cannot reach this one.
        asyncStringPinFrame_ = asyncStringPinFields_.empty() ? nullptr : &frame;
        // fix #8867: the same publication for the plain function-typed
        // formal's hold (the closure twin of the string pin above).
        asyncClosurePinFrame_ =
            asyncClosurePinFields_.empty() ? nullptr : &frame;

        // §22.7 / §22.13 / §24 (#1502): run the entry-point static-init
        // prologue BEFORE driving the state machine. emitFunctionBody's async
        // routing returns before its own inline prologue site, so without this
        // an async Main never allocated the static event sources (nor ran the
        // SerializationException vtable init / non-lazy static ctors) — a
        // subscribe/raise on a static event inside an async method reached a
        // null source and silently dropped every handler. currentFn_ is the C
        // `main` here, whose propagateBB routes an uncaught static-init fault to
        // bz_unhandled_exception (§33.3), exactly as in the synchronous path.
        if (isMain(ms))
            emitMainStaticInitPrologue();
        // §22.13: a static async method's declaring type initializes before its
        // body runs; the body lowers in Resume, so trigger the lazy ensureinit
        // here in the entry (the synchronous path does this at method-body entry
        // for every static method — emitFunctionBody, `emitEnsureStaticInit`).
        //
        // fix #10743 / §22.12 rule 1 / §22.13 (v0.361): for a SPECIALIZED
        // static method of a GENERIC class the guard to run here is the
        // PER-INSTANTIATION one — the SAME guard the SYNCHRONOUS path runs
        // (fix #7635: `pendingGenericInstInit_`, armed by
        // buildSpecializedMethodFn) — and NOT the per-TYPE one.  The two are
        // SEPARATE guards (§2.8.3 rule 4: "each distinct instantiation has its
        // own static state") and each runs the type's static initializer body,
        // so running BOTH ran the initializer TWICE — against §22.12 rule 1
        // ("a type's static initializer runs exactly once process-wide").
        //
        // MEASURED on the base (r30-c1): `G<int>.Run()` — an async static
        // method of a generic class whose static field's initializer prints
        // "init" — printed "init" / "boom" / "init" / "9": the per-TYPE guard
        // at this entry ran the TEMPLATE's initializer ("init"), and the body's
        // own static-field access then ran the PER-INSTANTIATION one ("init"
        // again).  With the per-instantiation guard here, the program prints
        // "init" / "boom" / "9" — once, before the body.
        //
        // The fallback (no pending per-instantiation guard — a NON-generic
        // class, or an instantiation whose type arguments are not concrete)
        // keeps the per-TYPE guard: the base's behaviour, unchanged.
        if (symbol_queries::isStaticMethod(ms) && ms->parent) {
            if (pendingGenericInstInit_ &&
                pendingGenericInstInit_->first == ms->parent) {
                emitEnsureGenericInstStaticInit(*pendingGenericInstInit_);
                pendingGenericInstInit_.reset();
            } else {
                emitEnsureStaticInit(ms->parent);
            }
        }

        // §30.13 (#439): start the runtime thread pool before driving an async
        // Main. The pool's worker threads run the continuations of genuinely-
        // incomplete tasks (Task.Delay, and any task whose producer suspends),
        // resuming the state machine across the thread boundary. Starting it in
        // the Main prologue (a single program-wide root, §22.7 / §33.2) means the
        // pool is up before any await that might suspend. A purely synchronous /
        // already-done body never touches the pool (each await hits the fast path
        // and runs inline), so the threads simply idle until shutdown — but
        // starting them is cheap and keeps the cross-thread path correct. For a
        // non-Main async method the pool is initialized lazily by the runtime
        // (bz_task_delay / bz_task_schedule) on first use. bz_scheduler_init is
        // idempotent (a no-op if already started), so a lazy init that already ran
        // is harmless.
        if (isMain(ms)) {
            auto* schedInitFn = runtime_.declare("bz_scheduler_init",
                                                 llvm::Type::getVoidTy(llvm_), {i32()});
            // A small fixed pool (4 workers) — enough to run nested/concurrent
            // continuations without unbounded thread growth (§30.13).
            builder_.CreateCall(schedInitFn, {builder_.getInt32(4)});
        }

        // Drive the state machine once synchronously (§30.1 synchronous prefix).
        builder_.CreateCall(resumeFn, {llvm::ConstantPointerNull::get(ptrTy()), st});

        if (isMain(ms)) {
            // §33.2: async Main. The C entry `main` returns i32 — block for the
            // task's completion (bz_task_await_sync; already-done returns
            // immediately) and use its result as the process exit code. A
            // `Task<int>` yields the int; a bare `Task` yields 0 (§33.3 normal
            // completion).
            auto* awaitFn = runtime_.declare("bz_task_await_sync", ptrTy(), {ptrTy()});
            llvm::Value* resPtr =
                builder_.CreateCall(awaitFn, {outerTask}, "main.result.ptr");
            // §33.3 / §30.9: a faulted Main task is an uncaught exception at the
            // process boundary — surface it (stderr + non-zero exit) rather than
            // dereferencing the null result buffer.
            auto* isErrFn = runtime_.declare("bz_task_is_error", i1(), {ptrTy()});
            llvm::Value* mainErr =
                builder_.CreateCall(isErrFn, {outerTask}, "main.faulted");
            auto* errBB = llvm::BasicBlock::Create(llvm_, "main.fault", fn);
            auto* okBB = llvm::BasicBlock::Create(llvm_, "main.ok", fn);
            builder_.CreateCondBr(mainErr, errBB, okBB);
            builder_.SetInsertPoint(errBB);
            // §33.3 / §30.9 (fix #1609, superseding #1366): report the REAL fault
            // exception at the async-Main no-handler boundary, matching the
            // synchronous path (LlvmBackend_Disposal.cpp propagateBB). The outer
            // task carries the fault exception OBJECT in its error_obj slot — the
            // async.fault boundary stored it there via bz_task_complete_error_obj
            // (from the body's in-flight bz$exc, itself an awaited task's re-raised
            // error_obj or a synchronous throw). It is STILL LIVE here: bz_task_free
            // frees only result/error_msg, never error_obj (§30.9 fault ownership),
            // and an UNCAUGHT async fault has no catch arm to run the deferred
            // dispose — so the object survives, un-disposed, to this process-exit
            // boundary exactly as the synchronous in-flight exception does. Passing
            // it (with the built-in exception vtable table, so §31.4 field reads are
            // gated to that layout) makes the runtime print the §33.3 type / message
            // / CauseChain instead of the previous bare "Unhandled exception" header.
            // #1366's earlier "not live here" note was overcautious — no fault path
            // between async.fault and this boundary disposes error_obj.
            auto* errObjFn = runtime_.declare("bz_task_error_obj", ptrTy(), {ptrTy()});
            llvm::Value* faultObj =
                builder_.CreateCall(errObjFn, {outerTask}, "main.fault.exc");
            auto* unhandledFn = runtime_.declare("bz_unhandled_exception",
                                                 llvm::Type::getVoidTy(llvm_),
                                                 {ptrTy(), ptrTy()});
            unhandledFn->setDoesNotReturn();
            builder_.CreateCall(unhandledFn,
                {faultObj, builtinExcVtableTablePtr()});
            builder_.CreateUnreachable();
            builder_.SetInsertPoint(okBB);
            llvm::Value* res = nullptr;
            if (resultTy && resultTy->isIntegerTy()) {
                res = builder_.CreateLoad(resultTy, resPtr, "main.result");
                if (resultTy != i32()) res = builder_.CreateTruncOrBitCast(res, i32());
            }
            // §30.13 (#439): shut the thread pool down cleanly before Main
            // returns so the process exits without hung worker threads (and
            // leak-clean under LSan: the pool's threads + queue are joined and
            // freed). This runs AFTER bz_task_await_sync(outerTask) above, so the
            // outer task is already complete — every continuation has either run
            // or is the one that completed it; shutdown drains the queue and joins
            // each worker, so no continuation is still in flight when we free the
            // task below. bz_scheduler_shutdown is a no-op if the pool was never
            // started (a purely synchronous body that lazily-init'd nothing).
            // fix #9377 (§30.13, v0.359, ruling B): Main returns here, so the startup
            // thread releases the main domain's claim for good (it took the
            // claim back when bz_task_await_sync returned). This must precede
            // the shutdown: work still queued on the main domain gets its
            // drain now, and the pool joins only after running it.
            builder_.CreateCall(runtime_.declare("bz_startup_claim_exit",
                                                 llvm::Type::getVoidTy(llvm_), {}),
                                {});
            auto* schedShutdownFn = runtime_.declare("bz_scheduler_shutdown",
                                                     llvm::Type::getVoidTy(llvm_), {});
            builder_.CreateCall(schedShutdownFn, {});
            // §30.5 (minimal): reclaim the outer task (its result buffer) on the
            // normal completion path so the process is leak-clean. The frame was
            // already freed by the completing resume (emitAsyncComplete). Safe
            // here: the outer task is complete and the pool is shut down, so no
            // continuation is still in flight referencing the task.
            auto* freeTaskFn = runtime_.declare("bz_task_free", llvm::Type::getVoidTy(llvm_),
                                                {ptrTy()});
            builder_.CreateCall(freeTaskFn, {outerTask});
            // fix #6231 (§33.4, v0.338): free `args` (and release each string
            // element) once, after the task settled and the pool is joined, so
            // no continuation can still read it. The fault edge above exits
            // through bz_unhandled_exception's `_exit`, like the synchronous
            // path's process-boundary exit.
            if (asyncMainArgsSlot) {
                llvm::Value* arr = builder_.CreateLoad(
                    ptrTy(), asyncMainArgsSlot, "main.args.free");
                llvm::Value* disp = stringElementReleaseThunk();
                builder_.CreateCall(
                    runtime_.declare("bz_array_free", llvm::Type::getVoidTy(llvm_),
                                     {ptrTy(), ptrTy()}),
                    {arr, disp ? disp
                               : llvm::cast<llvm::Value>(
                                     llvm::ConstantPointerNull::get(ptrTy()))});
            }
            builder_.CreateRet(res ? res : builder_.getInt32(0));
        } else {
            // Return the outer task pointer (the method's Task / Task<T> result).
            builder_.CreateRet(outerTask);
        }
    }

    // --- Resume: the state machine body ---
    {
        currentFn_ = resumeFn;
        currentThis_ = nullptr;
        locals_.clear(); paramSlots_.clear(); refParams_.clear();
        disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
        propagateBB_ = nullptr; unwindTarget_ = nullptr;
        currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0;
        // #422 / §27.5 / §28.9 (#488 follow): a `var` CLOSURE local in an async
        // method body — e.g. the canonical async-lambda form `var f := async …`
        // (§30.6) — must be released at scope end, exactly like in a synchronous
        // method. The async routing in emitFunctionBody returns BEFORE that pass's
        // collectClosureReleaseEligible / eligible-fn setup runs, so without this
        // the closure cell (+ its env block) leaks. Compute eligibility for the
        // async body here and key it to the resume fn (where the body lowers); the
        // release registers in the resume's disposeStack_ and emitAllDisposals
        // (run on every async `return` / fall-off before emitAsyncComplete) frees
        // it.
        collectClosureReleaseEligible(*ci.stmts);
        closureReleaseEligibleFn_ = resumeFn;
        // fix #1896 / §28.3 "Exception-path discharge" / §30.1: compute the
        // unwind-disposal eligibility of the async body's plain owned locals and
        // key it to the RESUME fn (where the body lowers). registerUnwindOwnedLocal
        // gates on `currentFn_ == unwindIneligibleFn_` (so a body whose moves/
        // disposes were not analyzed cannot register a double-dispose); without
        // this the resume body's currentFn_ (resumeFn) never matched the stale
        // unwindIneligibleFn_ left by the last synchronous method, so EVERY plain
        // `owned` local in an async body was silently skipped — never registered
        // for the exception-path (`unwindOnly`) disposal — and leaked when an
        // operation threw before the local's normal-path discharge (the #1896
        // leak). emitThrowValue / emitPendingCheck already emit emitUnwindDisposals
        // on the throw edge; they simply had nothing registered to dispose. Mirror
        // the synchronous emitFunctionBody setup (Setup.cpp ~3318). The unwindOnly
        // disposal is skipped on the normal edge (§28.3: normal-exit discharge is
        // sema-enforced), so no double-free on the non-throwing path. // per §28.3
        unwindIneligibleFn_ = resumeFn;
        collectUnwindIneligible(*ci.stmts);
        // fix #3699 (§15.3 / §15.1.1 / §28.10 / §29.7 / §30.7, v0.286): the
        // §15.3 (#747) move-only owning inline-array TRANSFER analysis must
        // describe the RESUME fn (where the async body lowers) too. `registerInlineOwnedArrayDisposal`
        // (LlvmBackend_Setup.cpp) opens with
        //
        //     if (currentFn_ != moveOnlyArrayTransferredFn_) return true;
        //
        // and `moveOnlyArrayTransferredFn_` was assigned in exactly two places
        // (`emitFunctionBody` and the constructor-body setup, both in
        // LlvmBackend_Setup.cpp), both keyed to the ENTRY fn. A state-machine
        // body lowers with `currentFn_ == resumeFn`, so the gate was false for the
        // WHOLE body and §15.1.1's "the array's auto-dispose pass disposes each
        // non-null slot ... For locals, this happens at scope end" never
        // happened in ANY state machine: the elements' DESTRUCTORS never ran.
        // That is an observable semantic defect, not only a leak — measured
        // with a `Cell` whose ctor/dtor bump a static counter, 200 activations
        // of `var a: [2 owned]Cell? := [new Cell(1), new Cell(2)];`, full drain:
        //
        //   plain method (control)   total=600 n=0     clean
        //   sync iterator            total=600 n=400   6400 B / 400 allocs
        //   async method             total=600 n=400   6400 B / 400 allocs
        //   async iterator           total=600 n=400   6400 B / 400 allocs
        //
        // `n=400` is 200 rounds x 2 slots whose destructors never ran.
        //
        // NO NEW PREDICATE (LANE_RULES §6): `collectMoveOnlyArrayTransferred`
        // already computes the whole fact — it was simply never asked about this
        // body. One call clears and re-populates the set over THESE statements;
        // re-pin the token to resumeFn. Re-running the analysis over the SAME body is
        // load-bearing and not merely re-pointing the token: the set is what
        // suppresses disposal for a local whose slots were MOVED OUT, so a
        // re-pointed-but-stale set would double-free a transferred array.
        //
        // ABANDONMENT (§29.7) / THROW. A plain `inlineOwnedArray` Disposal is
        // neither `caughtException` nor `unwindOnly` and is NOT on the §27.5
        // exclusion list in LlvmBackend_Stmts.cpp's yield handler (`closureRelease
        // || boxedCellFree || boxedCellFreeDeferred || inlineOwnedArrayCell` —
        // the NEIGHBOURING `inlineOwnedArrayCell`, which disposes elements
        // THROUGH a capture cell, is excluded; the plain kind is not), so it now
        // enrols in the `smIterCleanupAtState_` snapshot Dispose replays. That
        // comment's own note — "gated on moveOnlyArrayTransferredFn_, a token
        // this commit does not touch, so it is as inert in an iterator body after
        // this change as it was before" — describes the state THIS commit ends:
        // the entry is live for the first time. It runs exactly once for the
        // reason every other entry in that snapshot relies on: Dispose stamps the
        // DISPOSED sentinel (-2) before running the stack, exhaustion parks -1
        // and the throw edge parks -1 (#3531), and neither state has a case in
        // the resume switch. Both edges are probed at 200 activations under
        // ASan/LSan as rows of the regression test, together with the
        // transferred-out shape that must NOT be disposed here at all.
        //
        // ⚠ THE TWO LAMBDA VENUES ARE DELIBERATELY NOT FIXED HERE, and both are
        // filed with measured repros. The SYNC lambda keeps the "safe leak,
        // never a double-free" the guard's own comment documents (its body is
        // lowered inline by `lowerLambda`, which has no emitter of its own).
        // The ASYNC lambda leaks the same 6400 B / 400 — but for a DIFFERENT
        // reason: `emitAsyncLambda`'s body block pushes a dispose scope and pops
        // it with NO `emitDisposals` between, so NOTHING it registers is ever
        // emitted on the normal edge (a `using var` and an `Array<T>` literal
        // leak there too, while the async-METHOD twin of each is clean).
        // Establishing this pass for its resume fn was measured to have ZERO
        // effect and was reverted rather than shipped unprovable — issue 3728
        // carries the root cause and the fix pointer.
        // // per §15.3, §28.10, §29.7
        collectMoveOnlyArrayTransferred(*ci.stmts);
        moveOnlyArrayTransferredFn_ = resumeFn;
        // #1416 / #1418 / §27.5 / §28.9: the CAPTURE CELL of a frame-local that a
        // lambda captures (the `calloc` from boxLocalSlot) is freed at scope end by
        // the same boxedCellFree / deferred-cell-free machinery as in a synchronous
        // method — but ONLY if its cell-free-eligibility pre-scans run and are keyed
        // to the resume fn (where the body lowers). emitFunctionBody's async routing
        // returned before Setup's collectBoxCaptureLocals / collectCellFreeEligible
        // ran, so previously an async method leaked every captured local's cell (a
        // plain capture cell for a value local — #1418 — or the 8-byte cell holding
        // a captured `using var`/event-subscription closure's target — #1416).
        // Mirror the synchronous setup here so lowerLambda records the cells in
        // lastLambdaCapturedCells_ and lowerLocalDecl registers their frees.
        boxCaptureLocals_.clear();
        singleCaptureLocals_.clear();
        assignedCaptureVars_.clear();  // fix #2706
        returnedCaptureVars_.clear();  // fix #4198
        definitelyEscapingLambdas_.clear();
        boxCaptureLocalsFn_ = resumeFn;
        cellFreeEligible_.clear();
        unwindUnsafeCellFree_.clear();  // fix #2334
        sharedCellEnvdtorFreeOwner_.clear();  // fix #3426
        cellFreeEligibleFn_ = resumeFn;
        collectBoxCaptureLocals(*ci.stmts);
        collectDefinitelyEscapingLambdas(*ci.stmts);
        // Must run AFTER collectClosureReleaseEligible (uses its result).
        collectCellFreeEligible(*ci.stmts);
        // fix #2132 / #2142 / #2143 / #1871 / #1003 / #1028 / #1930 / §28.9 /
        // §28.11: the scope-end reclaim of a plain `var` borrowing-`Array<T>` /
        // `Set<T>` / `Dictionary<K,V>` LITERAL (its backing is "reclaimed with
        // the instance"), of a `var` fresh borrowing-array / dict / grouping
        // MATERIALIZER, must be re-established for the RESUME fn too — the
        // registration sites in lowerLocalDecl gate on `currentFn_ ==
        // borrowingArrayFreeEligibleFn_` (and the dict/grouping/set-literal/
        // dict-literal analogues), but the async body lowers with currentFn_ ==
        // resumeFn while emitFunctionBody pinned these to the ENTRY fn
        // (Setup.cpp), so every such reclaim was silently skipped and the
        // backing leaked across the async return edge (the #2132 drop-after-
        // await leak: `var xs := [ … ]; await …;` — the array is spilled/
        // restored fine now, but never freed; #2142/#2143 found the Set/Dict
        // literal shapes leaked in BOTH sync and async — they were never
        // registered in ANY eligibility set, entry or resume). One call
        // populates all five sets; re-pin all five fn keys to resumeFn. Mirrors
        // the closure/unwind/cell re-establishment above. // per §28.9, §28.11
        //
        // fix #8831 (§27.5 / §28.9, v0.359): the #7558 PREDICATE is enabled
        // here. `lambdaCaptureBorrow` lets the Array-literal candidates loop
        // (and the safe-view-alias walk it feeds) treat a SAFE READ of the
        // tracked local inside a lambda body as a borrow rather than an escape,
        // when `captureCellFreeNonEscaping` holds for it — i.e. when
        // collectCellFreeEligible (run immediately above, and AFTER
        // collectClosureReleaseEligible as that pass requires) proved every
        // lambda capturing the local is non-escaping, so the closure is
        // released before the owner's scope end and the env's alias of the
        // backing never outlives the scope-end free. The predicate is FALSE at
        // every other call site, which is why a method body reclaimed this
        // shape and an async-method body did not (issue #8831).
        //
        // The ORDER is load-bearing and already holds here: the walk consults
        // `cellFreeEligible_`, so collectBorrowingArrayFreeEligible must run
        // AFTER collectCellFreeEligible, and `currentFn_` is resumeFn here —
        // the same function the body lowers in — so the predicate's
        // `currentFn_ == cellFreeEligibleFn_` guard is satisfied.
        //
        // The fix-forward guards of #7558 are inherited unchanged: only a read
        // whose chain reaches a VALUE COPY is lifted (a `string` step is not a
        // copy, and a receiver read whose result is itself a borrow of the
        // array — `a.GetEnumerator()`, `a.AsReadOnlySpan()` — is not one), and
        // an async lambda's body is never lifted (its task may run after the
        // call that started it has returned).
        collectBorrowingArrayFreeEligible(*ci.stmts,
                                          /*yieldIsBorrowIterYield=*/false,
                                          /*lambdaCaptureBorrow=*/true);  // fix #8831
        borrowingArrayFreeEligibleFn_ = resumeFn;
        dictMaterializerFreeEligibleFn_ = resumeFn;
        groupingFreeEligibleFn_ = resumeFn;
        dictEntryKeyReleaseEligibleFn_ = resumeFn;  // fix #3720
        dictEntryValueReleaseEligibleFn_ = resumeFn;  // fix #6470
        setLiteralFreeEligibleFn_ = resumeFn;   // #2142
        dictLiteralFreeEligibleFn_ = resumeFn;  // #2143
        takeCurrentDictFreeEligibleFn_ = resumeFn;  // fix #3880
        // fix #2807 / #429 / §4.6 / §28.9 / §28.3 (v0.240): the `var` STRING-
        // local refcount analysis must describe the RESUME fn too. EVERY
        // consumer of the three string sets gates on `currentFn_ ==
        // stringReleaseEligibleFn_` — armStringLocalRefcount's bind-time retain
        // and its scope-end `Disposal{stringRelease}`, returnedStringLocalOwns
        // PlusOne's transfer-on-return, the two record-backed interface-property
        // retains (LlvmBackend_Assign.cpp / LlvmBackend_Exprs.cpp), and the
        // `:=` / §4.6 `+=` drop-on-overwrite release — and emitFunctionBody's
        // async routing returns BEFORE Setup's collectStringReleaseEligible
        // runs. The async body therefore lowered with currentFn_ == resumeFn
        // while the token still named the last SYNCHRONOUS method emitted, so
        // NO string local in ANY async body was ever retained OR released:
        // both allocations (bz_string header + payload) leaked, per local, per
        // call (#2807 — measured 1904 bytes / 80 allocations for 20 calls x 2
        // locals). Mirrors the closure / unwind / cell / borrowing-array
        // re-establishment above.
        //
        // The frame-spill dimension needs no extra machinery: collectSuspend
        // Locals (LlvmBackend_Iterators.cpp) gives EVERY LocalDecl in the body
        // a frame field, and emitAwaitSuspend spills / restores every mapped
        // alloca around each suspend, so the alloca the Disposal loads holds
        // the live value on whichever activation reaches the exit. The release
        // itself runs on exactly one edge per activation — emitAllDisposals on
        // an explicit `return`, emitDisposals on the fall-off, emitUnwind
        // Disposals on the throw edge — and a SUSPEND returns from resume
        // without touching disposeStack_, so a suspended local is released once,
        // by the activation that finally completes. // per §28.9, §30.2
        collectStringReleaseEligible(*ci.stmts);
        stringReleaseEligibleFn_ = resumeFn;
        // §30.9 / §31.2 (#438): start with no pending handler-context spill slots;
        // lowerTry registers them as it lowers any in-handler await.
        asyncHandlerSpillSlots_.clear();
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", resumeFn);
        builder_.SetInsertPoint(entry);

        // arg0 = completedTask (the task that fired this resume; unused on the
        //        initial drive and read via the frame's pendingTask slot at the
        //        await site instead), arg1 = frame.
        llvm::Value* self = resumeFn->getArg(1);

        // Restore captured params (this + params) from the frame.
        emitFrameCaptureRestores(frame, self);

        // fix #3466 (§27.5 / §30.1, v0.283): publish the per-parameter capture-
        // CELL fields for the fn the body actually lowers into (the resume, not
        // the entry). lowerLambda reads this when it boxes a captured parameter
        // and maps the fresh cell-HOLDER alloca to its field, so the existing
        // emitAwaitSuspend spill/restore carries the holder across every
        // suspension lowered after the capture site. Keyed by function because
        // paramSlots_/locals_ are rebuilt per emitted function and a nested
        // emission must not inherit this frame's field indices.
        smParamCellField_ = frame.paramCellFields;
        smLocalPreBoxField_ = frame.localPreBoxFields;
        smCellFrameFn_ = resumeFn;

        // fix #2807 / fix #2696 / §28.1 / §28.9 / §4.6 (v0.240): CO-GATE the
        // parameter retain with the parameter release the pin above just turned
        // on. lowerStringLocalReassign (and the §4.6 `+=` branch's `isLocal`)
        // admit ANY slot localSlot() resolves — which includes a `string`
        // PARAMETER, whose single reference belongs to the CALLER (§28.1: on a
        // `string`, "`owned` is a compile error: such values carry no disposal
        // obligation to transfer (§28.9)"). Enabling that release without the
        // paired bind-time retain frees the caller's borrow under it — exactly
        // the #2696 use-after-free — so the two predicates must move together,
        // which is the invariant retainAssignedStringParams' step 0 states.
        //
        // Emitted in the resume ENTRY block, which dominates every assignment
        // and re-runs on every activation, while a given activation can release
        // the incoming value at most once (after the first assignment the slot
        // holds a value this frame owns). So retains >= releases on every path:
        // a surplus retain leaks one reference per resume, it can never
        // over-release. (An async body's param slot is re-restored from the
        // frame capture on each activation and is NOT spilled back, so an
        // assignment to a `string` param does not survive a suspend — a
        // separate, pre-existing async defect this fix neither causes nor
        // fixes; the retain-per-activation is what keeps it leak-safe.)
        //
        // fix-forward #5410 (§28.9 / §4.6 / §30.1, v0.313): pass
        // armScopeEndRelease so the parameter's FINAL value gets a scope-end
        // release, exactly as the synchronous method body (Setup.cpp:10760) and
        // the generic specialization (Calls2.cpp:17140) already do. Without it
        // the retain above is a bare +1 whose only consumer is the
        // drop-on-overwrite release, so a body that assigns ONCE and then
        // settles leaks the assigned value per activation: `s := s + "-x"`
        // mints a fresh heap string in the resume, stores it in the slot, and
        // nothing ever releases it. MEASURED on the issue's own repro
        // (`scripts/agent_check.sh --probe --asan`, 10 awaited calls): 390 bytes
        // / 20 allocations, allocating frame #1 `bz$async$M.C$Take$Resume` —
        // 32 B header + 7 B payload per call, the width-1 concat result, not
        // the borrowed `h.Name` the frame-pin half (#5262-ff) already balances.
        // The synchronous twin of the same body (`static method Take`) does NOT
        // leak, which is what isolates this to the async routing.
        //
        // `!hasEnsuresClause(ms)` mirrors both existing call sites: the COMPILER
        // runs an `ensures` epilogue AFTER the body's scope-end disposals (spec
        // §22.16's normal-return-edge row and Appendix C.15 put it BEFORE — an
        // observable divergence, held as an open spec-question), so a parameter
        // it reads must keep its reference.
        retainAssignedStringParams(*ci.stmts, ms->params,
                                   /*setterValueAnchor=*/nullptr,
                                   /*armScopeEndRelease=*/!hasEnsuresClause(ms));
        // The queueing target differs from the synchronous paths: those bodies
        // are lowered through lowerScopedBlock, which drains
        // pendingChainOutDisposals_ into its ROOT scope (Setup.cpp:42564). An
        // async body is lowered through lowerBody, so nothing drains it and the
        // Disposal would be dropped when the resume's disposeStack_ frame pops.
        // The drain added at the body's disposeStack_.emplace_back() below is
        // the async counterpart; it must pair with the gate opened here.
        //
        // fix #4174 follow-up: the closure twin — see
        // retainAssignedClosureParams' own comment. Paired with this
        // function's own collectClosureReleaseEligible(*ci.stmts) /
        // closureReleaseEligibleFn_ = resumeFn pin above.
        //
        // fix #8764 (§28.9, v0.359): the scope-end release of the parameter's
        // final value — the closure twin of the string twin's own
        // `armScopeEndRelease` above. The drain added at the body's
        // disposeStack_.emplace_back() below is the async counterpart; it
        // must pair with the gate opened here. `!hasEnsuresClause(ms)`
        // mirrors both existing call sites: the COMPILER runs an `ensures`
        // epilogue AFTER the body's scope-end disposals (spec §22.16's
        // normal-return-edge row and Appendix C.15 put it BEFORE — an observable
        // divergence, held as an open spec-question), so a parameter it reads
        // must keep its reference.
        retainAssignedClosureParams(*ci.stmts, ms->params,
                                    /*armScopeEndRelease=*/!hasEnsuresClause(ms));

        // State field GEP — read by the resume dispatch, written at each await.
        llvm::Value* stateGEP =
            builder_.CreateStructGEP(stateStructTy, self, STATE_FIELD);

        unsigned numAwaits = countAwaits(*ci.stmts);

        // Emit the resume switch + state blocks. The async "done" / fall-off
        // return completes the outer task with no value (§30.1: falling off a
        // Task-returning async method == `return;`) and returns from resume.
        std::vector<llvm::BasicBlock*> stateBBs = emitResumeDispatch(
            frame, self, stateGEP, numAwaits,
            [&]() {
                emitAsyncComplete(/*value=*/nullptr);
                builder_.CreateRetVoid();
            });

        // §30.9 (basic): the async fault boundary. An uncaught throw in the
        // async body — a synchronous `throw`, or the await-faulted re-raise —
        // branches here (it is the resume function's default unwindTarget_). It
        // completes the OUTER task with an error so the awaiter observes the
        // fault, then returns from resume. A try/catch in the body installs its
        // own nearer unwindTarget_ via lowerTry, so handled throws never reach
        // here; only genuinely-uncaught faults do.
        //
        // §30.9: the in-flight exception object lives in the bz$exc global at this
        // point (a synchronous `throw` stored it there before branching to the
        // unwind target; a faulted-await re-raise — lowerAwait below — likewise
        // restores the awaited task's exception object into bz$exc before
        // branching here when no nearer handler exists). Carry that ORIGINAL
        // object through the outer task (bz_task_complete_error_obj) so the next
        // awaiter — including one inside its own try/catch — re-raises the real
        // exception type, not a reconstructed message. If bz$exc happens to be
        // null (a non-object fault), the awaiter's await.fault path falls back to
        // completing with no object (the unhandled boundary still exits non-zero).
        auto* faultBB = llvm::BasicBlock::Create(llvm_, "async.fault", resumeFn);
        unwindTarget_ = faultBB;
        {
            llvm::IRBuilder<>::InsertPointGuard guard(builder_);
            builder_.SetInsertPoint(faultBB);
            llvm::Value* otField = builder_.CreateStructGEP(
                stateStructTy, self, OUTER_TASK_FIELD);
            llvm::Value* outerTask = builder_.CreateLoad(ptrTy(), otField);
            llvm::Value* excObj =
                builder_.CreateLoad(ptrTy(), emitExcSlot(), "async.fault.exc");
            // fix #7943 (§30.9, v0.357): the escape boundary. The runtime
            // decides whether the task OWNS the instance or carries it as a
            // borrow of the task that owns it (bz_task_complete_escaped_fault).
            auto* completeErrObjFn = runtime_.declare("bz_task_complete_escaped_fault",
                                                      llvm::Type::getVoidTy(llvm_),
                                                      {ptrTy(), ptrTy()});
            builder_.CreateCall(completeErrObjFn, {outerTask, excObj});
            // The exception object's ownership transfers to the outer task's
            // awaiter (or the unhandled boundary); clear bz$exc so it is not
            // double-handled if this resume activation continues elsewhere.
            builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                 emitExcSlot());
            // §30.1 (#1521): the fault/cancellation completion edge — dispose any
            // never-discharged `owned` parameter before the frame is freed, exactly
            // as the success edge (emitAsyncComplete) does. Runs BEFORE the frame
            // free below so it can still read/GEP through `self`.
            emitAsyncOwnedParamAutoDispose(self);
            // fix-forward #5262-ff (§30.1 / §4.6 / §28.9, v0.313): the fault
            // edge's half of the borrowed-string-parameter hold — §30.1 holds
            // such a borrow "until the task settles", and a fault IS a
            // settlement. Without this the +1 taken at frame entry leaks on
            // every faulted task. Success and fault are mutually exclusive
            // terminal states, so the pair is exactly-once.
            emitAsyncStringParamRelease(self);
            // fix #8867 (§28.14 / §28.9 / §30.1, v0.359): the closure twin
            // of the string hold above — the fault edge's half of the plain
            // function-typed formal's frame hold. A fault IS a settlement
            // (§30.5), so the frame's +1 is dropped here.
            emitAsyncClosureParamRelease(self);
            // §30.5: the frame is dead on this terminal (fault) path — free it.
            // §30.13 (#439-followup): free the cross-suspend spill area first (if
            // any) — it is a side allocation pointed to from the frame.
            emitFreeSpillArea(self);
            // fix #3460 (§28.3 / §30.1): release the frame's strong reference
            // to outerTask (retained in emitAsyncMethod immediately after the
            // outerTask field was stored). Mirror of the success edge in
            // emitAsyncComplete; both terminal paths must release so the
            // refcount tracks the frame's lifetime.
            auto* releaseFn = runtime_.declare("bz_task_release",
                                               llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(releaseFn, {outerTask});
            // fix #3460: release the borrow on `this` (instance methods).
            // Mirrors emitAsyncComplete; both terminal paths must release so
            // the OWNER's `bz_wait_for_borrows(this)` unblocks.
            if (currentThis_ && currentThis_->getType()->isPointerTy()) {  // #6837: a scalar enum/primitive `this` has no borrow to track
                auto* releaseBorrowFn =
                    runtime_.declare("bz_release_borrow",
                                     llvm::Type::getVoidTy(llvm_), {ptrTy()});
                builder_.CreateCall(releaseBorrowFn, {currentThis_});
            }
            auto* freeFn2 = runtime_.declare("free", llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(freeFn2, {self});
            builder_.CreateRetVoid();
        }

        // Emit Resume body starting from state 0. The await suspend points and
        // ReturnStmt handlers (gated on smKind_ == Await) interrupt it to emit
        // the suspend transitions / task completion.
        builder_.SetInsertPoint(stateBBs[0]);
        disposeStack_.emplace_back();
        // fix-forward #5410 (§28.9 / §4.6 / §30.1, v0.313): drain the
        // scope-end string-param disposals retainAssignedStringParams queued
        // above into the resume's own method scope — the frame just pushed,
        // which is unambiguously the one whose body is about to lower. This is
        // the async counterpart of the ROOT-scope drain at Setup.cpp:42564,
        // which the synchronous method body reaches through lowerScopedBlock
        // and an async body (lowered through lowerBody) never reaches.
        //
        // The depth-1 guard is the SAME one the synchronous root drain uses
        // (Setup.cpp:42564), and for the same reason: only the function's OWN
        // outermost scope may absorb a Disposal queued for it, so a nested
        // emission can never register this frame's slots into an enclosing
        // body. MEASURED: making the drain unconditional instead (dropping
        // only the guard) is byte-for-byte identical on every row measured —
        // capture_cell_holder_validity_3484's five leaking rows keep their
        // exact 600/600/600/400/600 B on both variants — so the guard is kept
        // for the invariant it states rather than because it changes today's
        // output. It is the conservative direction either way: a skip leaves
        // the entry queued (a leak), never an over-release.
        if (disposeStack_.size() == 1 && !pendingChainOutDisposals_.empty()) {
            auto pending = std::move(pendingChainOutDisposals_);
            pendingChainOutDisposals_.clear();
            for (auto& d : pending) disposeStack_.back().push_back(d);
        }
        bool term = lowerBody(*ci.stmts);
        // §28.3 / §30.1 (#938): on NORMAL fall-off, dispose the async body's
        // method-level scope's owned locals (`using var` / owned) BEFORE
        // completing the task. Previously pop_back() discarded the scope's
        // registered disposals without emitting them, so a method-level
        // `using var c := new Cell()` (with no nested block, await, or explicit
        // return) leaked — only nested `do…end` scopes, which run their own
        // emitDisposals, were freed. A body that terminated (an explicit
        // `return`, which runs emitAllDisposals via the return handler) already
        // disposed them, so this is gated on the un-terminated fall-off path.
        if (!term && !terminatorOrNull(builder_.GetInsertBlock()))
            emitDisposals(disposeStack_.back());
        disposeStack_.pop_back();
        // If the body fell through without a terminator, complete with no value
        // and return (§30.1 fall-off == return;).
        if (!term && !terminatorOrNull(builder_.GetInsertBlock())) {
            emitAsyncComplete(/*value=*/nullptr);
            builder_.CreateRetVoid();
        }

        // §28.12 / §30 (`await using` state-block cleanup): any `await using var`
        // whose DisposeAsync was not found at registration time (sync fallback;
        // disposeAsyncFn == null) did NOT consume its pre-allocated state block.
        // countAwaits counted each `isAwaitUsing` as +1, so smStateBBs_ may have
        // blocks at indices > smNextSuspendState_ that are unterminated. Terminate
        // each with `br smDoneBB_` so the function is IR-valid (an unterminated
        // block fails LLVM's IR verifier). These blocks are dead code — the switch
        // has a case for each state, but the state is never stored in the frame
        // (the sync-fallback path never called bz_task_then with that state), so
        // the block is unreachable at runtime. `br smDoneBB_` makes it well-formed.
        if (smDoneBB_) {
            for (unsigned s = smNextSuspendState_ + 1; s < smStateBBs_.size(); ++s) {
                auto* orphanBB = smStateBBs_[s];
                if (orphanBB && !terminatorOrNull(orphanBB)) {
                    llvm::IRBuilder<> tmp(orphanBB);
                    tmp.CreateBr(smDoneBB_);
                }
            }
        }

        // §30.2 (#438): repair SSA dominance broken by awaits embedded in larger
        // expressions (e.g. the loop-carried `total := total + await f(i)`): a
        // temporary computed before the suspend but used in the resume block,
        // which the dispatch switch / loop back-edge re-enters. Named locals
        // already round-trip through the frame; this demotes the remaining
        // anonymous temporaries to stack slots so the resume function verifies.
        fixupSuspendDominance(resumeFn);

        // Clear state-machine state.
        smStateStruct_ = nullptr;
        smSelf_ = nullptr;
        smLocalFields_.clear();
        smAllocaToField_.clear();
        asyncResumeFn_ = nullptr;
        asyncResultTy_ = nullptr;
        asyncResultSemaType_ = nullptr;
        asyncPatternAResultDisposer_ = nullptr;
        // Clear the published owned-param frame ref so it does not dangle after
        // emitAsyncMethod returns — asyncOwnedParamFrame_ must be null outside an
        // emitting async method (the fault-boundary handler null-guards it; §30.1).
        // #1521.
        asyncOwnedParamFrame_ = nullptr;
        // fix-forward #5262-ff (§30.1 / §4.6 / §28.9, v0.313): the same
        // discipline for the borrowed-string-parameter frame — cleared
        // alongside asyncOwnedParamFrame_ so a nested async-lambda or lazy
        // generic-specialization emission completing its OWN frame cannot
        // release this frame's parameters, and so the field list cannot be
        // read against a frame that is no longer being emitted.
        //
        // fix #8954 (§30.1 / §28.9, v0.359): the publication is now RESTORED
        // to whatever the enclosing emission had (null at the top level — so
        // this is exactly the clear it replaces), instead of being cleared.
        // `emitAsyncMethod` is re-entered by a nested emission (a generic
        // async method monomorphized inside this body), and the nested
        // emission publishes ITS frame's hold in the same two members. The
        // plain CLEAR here was therefore doing two wrong things at once: it
        // took the ENCLOSING method's publication away, so the enclosing
        // frame's terminal edge dropped nothing and the borrowed `string`'s
        // +1 LEAKED; and it let the nested frame's terminal edge release the
        // ENCLOSING frame's field index against the NESTED frame's layout — a
        // wild release, a SEGV in `bz_string_release` (#8954). §30.1: the
        // frame "lives until the task settles", so the hold belongs to the
        // frame that took it and each frame's terminal edge drops exactly its
        // own.
        asyncStringPinFrame_ = savedAsyncStringPinFrame_;
        asyncStringPinFields_.swap(savedAsyncStringPinFields_);
        // fix #8867: the same discipline for the plain function-typed formal's
        // frame hold — the publication is RESTORED to whatever the enclosing
        // emission had (null at the top level), so a nested async-lambda or
        // lazy generic-specialization emission completing its OWN frame cannot
        // release this frame's parameters, and this frame's own teardown
        // cannot release a nested frame's parameters either.
        asyncClosurePinFrame_ = savedAsyncClosurePinFrame_;
        asyncClosurePinFields_.swap(savedAsyncClosurePinFields_);
    }
}


// §30.6 (#488): async-lambda state machine. See the impl-header doc comment.
//
// This is the LAMBDA analogue of emitAsyncMethod. The structural difference is
// the capture set: a named async method captures `this` + its method params; an
// async lambda captures its OWN user params (arriving as the entry fn's args
// 1..N, already bound into paramSlots_ by lowerLambda's prologue) PLUS the
// outer-scope variables it closes over (arriving via the env pointer, already
// bound into paramSlots_/locals_ as shared-cell holders — cellVars_ marks those
// slots) PLUS `this` (when the lambda was created inside an instance method).
// All of these are live across the lambda body's awaits, so all must round-trip
// the heap frame, exactly like a method's captures do. Everything else — the
// await suspend lowering, ReturnStmt completion, the fault boundary, the
// suspend-local spill/restore — is the kind-agnostic scaffolding, driven by the
// sm*_/async*Field_ state, identical to the method path.
void Emitter::emitAsyncLambda(const ast::LambdaExpr& lam, llvm::Function* fn,
                              const std::vector<sema::Symbol*>* paramSyms,
                              const sema::TypeRef* resultElemSemaTy,
                              const sema::TypeRef* declaredTaskTy) {
                                  LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    // `fn` is the closure entry; the builder is already positioned at its entry
    // block (lowerLambda's prologue), and currentFn_ == fn. We drive the entry
    // through builder_ / currentFn_, so `fn` itself is referenced only for the
    // contract (kept as a parameter for clarity / future use).
    (void)fn;
    // fix #2895 (§30.6 / §30.1, v0.240): retract the entire suspend/resume
    // frame at every exit (the partial clear at ~1977 left smKind_/smStateGEP_/
    // smStateBBs_/smDoneBB_/smNextSuspendState_/smForInSrcFields_/asyncOuter/
    // asyncPending/asyncSpillPtrField_ live for the next function compiled
    // into the module).
    StateMachineFrameScope smFrameScope(*this);
    smKind_ = SuspendKind::Await;

    // §30.6 result element type T (from the lambda's Task<T>/OwningTask<T> return
    // type; null for a no-value `Task`). Mirrors emitAsyncMethod's resultTy/
    // resultSemaTy setup (which reads it from the method's declared return type).
    llvm::Type* resultTy =
        resultElemSemaTy ? lowerTypeRef(resultElemSemaTy) : nullptr;
    asyncResultTy_ = resultTy;
    asyncResultSemaType_ = resultElemSemaTy;
    // fix #10810 (§30.3, §28.9, §14.1, v0.363): the async-lambda twin of
    // emitAsyncMethod's substitution: an async lambda inside a generic body
    // whose `Task<T>` binds a bare `T` to `string` records `string`, so
    // its block-body return edge arms the result slot's own reference.
    if (resultElemSemaTy && !resultElemSemaTy->nullable &&
        isBareTypeParamRef(resultElemSemaTy) &&
        stringUnderActiveSubst(resultElemSemaTy))
        asyncResultSemaType_ = resolveTypeParamRef(resultElemSemaTy);
    // §30.5 / #1503: Pattern A (Task<T:class>) result disposer, mirroring
    // emitAsyncMethod. `declaredTaskTy` is null when the caller had no
    // call-site annotation to derive it from (e.g. an IIFE-invoked async
    // lambda); in that case no disposer is attached here.
    asyncPatternAResultDisposer_ = patternAResultDisposerFor(declaredTaskTy);

    // ---- Snapshot the capture set bound by lowerLambda's prologue ----
    // A FrameCapture records how to spill (in the entry, from the current slot)
    // and restore (in the resume, into a fresh slot). `isThis` captures the
    // receiver by value; `isCell` captures a shared-cell POINTER (the lambda's
    // capture of an outer variable, §27.5) and must re-mark cellVars_ on restore
    // so body reads/writes route through the cell; otherwise it is a plain
    // by-value lambda param.
    struct FrameCapture {
        llvm::Type*          fieldTy;   // frame field type (value type, or ptr)
        llvm::Value*         spillVal;  // value to store into the frame (entry)
        const sema::Symbol*  paramSym;  // non-null → rebind paramSlots_[sym]
        const ast::Node*     localDecl; // non-null → rebind locals_[decl]
        llvm::Type*          cellValTy; // non-null → this is a shared cell (§27.5)
        bool                 isThis;
    };
    std::vector<FrameCapture> caps;

    // Lambda params + captured outer PARAMS live in paramSlots_. Distinguish a
    // by-value lambda param (no cellVars_ entry) from a captured outer-param cell
    // (cellVars_ entry present). The order is the iteration order of paramSlots_;
    // it is stable within this single emission (we snapshot now and rebuild the
    // same order in the resume).
    for (auto& [sym, slot] : paramSlots_) {
        FrameCapture fc{};
        fc.paramSym = sym;
        fc.localDecl = nullptr;
        fc.isThis = false;
        auto cv = cellVars_.find(slot);
        if (cv != cellVars_.end()) {
            // Captured outer param: slot holds the cell pointer (§27.5).
            fc.cellValTy = cv->second;
            fc.fieldTy = ptrTy();
            fc.spillVal = builder_.CreateLoad(ptrTy(), slot, "asynclam.cap.cell");
        } else {
            // By-value lambda param.
            fc.cellValTy = nullptr;
            fc.fieldTy = slot->getAllocatedType();
            fc.spillVal = builder_.CreateLoad(fc.fieldTy, slot, "asynclam.param");
        }
        caps.push_back(fc);
    }
    // Captured outer LOCALS live in locals_ (each a shared-cell holder).
    for (auto& [decl, slot] : locals_) {
        auto cv = cellVars_.find(slot);
        if (cv == cellVars_.end()) continue;  // a non-cell local is body-private
        FrameCapture fc{};
        fc.paramSym = nullptr;
        fc.localDecl = decl;
        fc.cellValTy = cv->second;
        fc.fieldTy = ptrTy();
        fc.spillVal = builder_.CreateLoad(ptrTy(), slot, "asynclam.cap.cell");
        fc.isThis = false;
        caps.push_back(fc);
    }
    // `this` (captured by value from the enclosing instance method, §27.5).
    llvm::Value* capturedThis = currentThis_;
    if (capturedThis) {
        FrameCapture fc{};
        fc.fieldTy = ptrTy();
        fc.spillVal = capturedThis;
        fc.paramSym = nullptr;
        fc.localDecl = nullptr;
        fc.cellValTy = nullptr;
        fc.isThis = true;
        caps.push_back(fc);
    }

    // ---- Build the state frame ----
    // Layout: { ptr vtable, i32 state, captures..., bodyLocals...,
    //           ptr outerTask, ptr pendingTask, ptr spill }. The three trailing
    //           async slots mirror emitAsyncMethod exactly.
    std::vector<std::pair<const ast::Node*, llvm::Type*>> bodyLocals;
    // §27.5 / §30 (#808 exposure): compute the lambda-captured locals of THIS
    // body first so collectSuspendLocals plans ptr-typed fields for cell-boxed
    // locals (see frameCapturedLocals_).
    if (!lam.exprBody) {
        computeFrameCapturedLocals(lam.stmts);
        collectSuspendLocals(lam.stmts, bodyLocals);
        // fix #4041 (§22.3/§22.4/§28.9/§30.1/§30.6, v0.294): `emitAsyncLambda`
        // is the FOURTH state-machine frame venue (fix #3499's own comment,
        // ~60 lines below) — the only one that builds its `StateMachineFrame`
        // by hand instead of calling `buildStateMachineFrame`
        // (LlvmBackend_Iterators.cpp), so fix #3981's reservation of a frame
        // field for an inline `out var`/`out using var` recipient — added
        // to `buildStateMachineFrame` itself — never ran here. Without a
        // reserved field, an out-var recipient bound before a real `await`
        // inside an async lambda body has its bare `entryAlloca` reset by the
        // next (resumed) activation before the deferred scope-end release
        // reads it: a null-pointer SEGV in the release path (`bz$asynclam$
        // N$Resume`), not merely a leak, because the recipient's storage is
        // reused by the SAME resume function on every activation (measured:
        // `AddressSanitizer: SEGV ... in bz$asynclam$0$Resume`, address
        // 0x8 — a garbage/null `bz_string` dereference). Mirrors
        // `buildStateMachineFrame`'s own `collectSuspendLocals` +
        // `collectOutVarSuspendLocals` pairing exactly; the four
        // `mapSuspendLocalSlot` call sites #3981 added
        // (registerOutVarStringRelease / registerCtorOutVarStringRelease /
        // ensureOutVarSlots / ensureCtorOutVarSlots) are venue-agnostic (they
        // read whatever `smLocalFields_` happens to hold, published from
        // `frame.localFields` below via `emitResumeDispatch`) and need no
        // change.
        collectOutVarSuspendLocals(lam.stmts, bodyLocals);
    } else {
        // fix #3499 (§27.5 / §30.6, v0.283): an EXPRESSION-bodied async lambda
        // runs neither walk, so all three sets would still describe the
        // ENCLOSING frame body — and the field reservation below keys frame
        // LAYOUT off them. A stale `frameCapturedParams_` entry cannot name one
        // of this lambda's own parameters (the symbols differ), so the surviving
        // hazard is a reserved-but-unused field rather than a mis-indexed one;
        // clear them anyway, because a layout decision must not depend on what
        // the previous frame happened to contain.
        frameCapturedLocals_.clear();
        frameCapturedParams_.clear();
        frameLocalPreBoxTy_.clear();
        // fix #4041 (§22.3/§22.4/§28.9/§30.1/§30.6, v0.294): the identical gap
        // reaches an EXPRESSION-bodied async lambda too — verified reachable,
        // not merely hypothetical (an earlier version of this comment block
        // assumed it could not happen): the `(var …)` binding atom rejects
        // `await` inside it (§17.15/v0.216, its own diagnostic), but the
        // `(if …)` expression atom does not, so
        // `(if W.Make(s, out var n) and await T() then n.Length else 0)` is
        // an ACCEPTED single-expression async lambda body that SEGVs
        // identically to the block-bodied shape without a reserved field.
        // `collectSuspendLocals` has no expression-entry point (an expr body
        // has no LocalDecl for it to find), but an inline out-var recipient
        // CAN be buried in this expression's CallExpr argument list, so the
        // expression-entry overload of `collectOutVarSuspendLocals`
        // (LlvmBackend_Iterators.cpp) is needed here on its own.
        collectOutVarSuspendLocals(lam.exprBody.get(), bodyLocals);
    }

    std::vector<llvm::Type*> fields;
    fields.push_back(ptrTy());          // vtable → 0 (unused; kept for layout parity)
    fields.push_back(i32());            // state  → 1
    const unsigned STATE_FIELD = 1;
    const unsigned CAPTURE_START = 2;
    for (auto& fc : caps) fields.push_back(fc.fieldTy);
    const unsigned LOCAL_START = (unsigned)(CAPTURE_START + caps.size());
    for (auto& [node, ty] : bodyLocals) fields.push_back(ty);
    const unsigned OUTER_TASK_FIELD = (unsigned)(LOCAL_START + bodyLocals.size());
    const unsigned PENDING_TASK_FIELD = OUTER_TASK_FIELD + 1;
    const unsigned SPILL_PTR_FIELD = OUTER_TASK_FIELD + 2;
    fields.push_back(ptrTy());          // outerTask
    fields.push_back(ptrTy());          // pendingTask
    fields.push_back(ptrTy());          // spill

    // fix #3499 (§27.5 / §30.6 / §30.1, v0.283): this is the FOURTH
    // state-machine frame venue and the only one that does not go through
    // buildStateMachineFrame, so #3466's and #3484's capture-CELL fields were
    // missing here. Reserve both, with exactly the shapes those two fixes
    // established, and append them AFTER the three trailing async fields so no
    // index computed above (OUTER_TASK_FIELD / PENDING_TASK_FIELD /
    // SPILL_PTR_FIELD, LOCAL_START, CAPTURE_START) moves.
    //
    //  (a) one POINTER field per lambda-captured PARAMETER, for the cell HOLDER
    //      a nested lambda's capture rebinds paramSlots_ to. Without it the
    //      holder was a bare entry-block alloca of the resume fn, re-nulled on
    //      every activation while the dispatch jumps past the capture site: the
    //      write after the `await` landed in the pre-boxing alloca (#3484's
    //      fall-back, admitted here because the restore loop below is
    //      unconditional) while the closure kept reading the cell — 7 where
    //      §27.5's "modifications ... are visible outside, and vice versa"
    //      requires 107. Ptr width, never the parameter's own type (#461/#808:
    //      an 8-byte cell pointer spilled into an i32 field overflows into its
    //      neighbour). A NEW field, never the parameter's capture field: that
    //      one carries the raw VALUE the restore loop copies back on every
    //      activation and that boxLocalSlot reads to seed the cell.
    //      `!fc.cellValTy` selects the plain by-value slots — a capture of an
    //      OUTER param already arrives as a cell pointer and is restored from
    //      its capture field unconditionally, so its holder needs nothing.
    //
    //  (b) one field per lambda-captured body LOCAL, of the local's PRE-BOXING
    //      type, because lowerLambda MOVES that local's #808-widened field onto
    //      the holder and leaves the pre-boxing alloca — #3484's fall-back
    //      address — with no field at all. Precise type, not ptr: a 12-byte
    //      record local spilled through a ptr-width field was measured leaking
    //      raw stack into the program's answer (#3484 follow-up / #461).
    std::unordered_map<const sema::Symbol*, unsigned> paramCellFields;
    for (auto& fc : caps) {
        if (!fc.paramSym || fc.cellValTy) continue;
        if (!frameCapturedParams_.count(fc.paramSym)) continue;
        if (paramCellFields.count(fc.paramSym)) continue;
        paramCellFields[fc.paramSym] = (unsigned)fields.size();
        fields.push_back(ptrTy());
    }
    std::unordered_map<const ast::Node*, unsigned> localPreBoxFields;
    for (auto& [node, ty] : bodyLocals) {
        (void)ty;
        // Deduped because §29.7 (#944) pushes a for-in iterable node into
        // bodyLocals TWICE — the same guard buildStateMachineFrame carries.
        if (localPreBoxFields.count(node)) continue;
        auto pit = frameLocalPreBoxTy_.find(node);
        if (pit == frameLocalPreBoxTy_.end()) continue;
        localPreBoxFields[node] = (unsigned)fields.size();
        fields.push_back(pit->second);
    }

    unsigned smId = synthSeq_.asyncLambdaSm++;
    auto* stateStructTy = llvm::StructType::create(
        llvm_, fields, "async.lambda." + std::to_string(smId));

    asyncOuterTaskField_ = OUTER_TASK_FIELD;
    asyncPendingTaskField_ = PENDING_TASK_FIELD;
    asyncSpillPtrField_ = SPILL_PTR_FIELD;

    // bodyLocal AST-node → frame field index (consumed by lowerLocalDecl's
    // frame-backing path, which keys off smLocalFields_).
    std::unordered_map<const ast::Node*, unsigned> localFields;
    for (unsigned li = 0; li < bodyLocals.size(); ++li)
        localFields[bodyLocals[li].first] = LOCAL_START + li;

    // ---- Resume(ptr completedTask, ptr frame) -> void ----
    auto* resumeTy = llvm::FunctionType::get(
        llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}, false);
    std::string prefix = "bz$asynclam$" + std::to_string(smId) + "$";
    auto* resumeFn = llvm::Function::Create(
        resumeTy, llvm::Function::InternalLinkage, prefix + "Resume",
        module_.get());
    asyncResumeFn_ = resumeFn;

    // ---- ENTRY (= the closure body fn, builder positioned at its entry block,
    //              with caps already bound) ----
    {
        // outerTask = bz_task_alloc()
        auto* allocFn = runtime_.declare("bz_task_alloc", ptrTy(), {});
        llvm::Value* outerTask = builder_.CreateCall(allocFn, {}, "asynclam.task");

        // frame = calloc(1, sizeof(Frame))
        uint64_t stSz = module_->getDataLayout().getTypeAllocSize(stateStructTy);
        auto* callocFn2 = runtime_.declare("calloc", ptrTy(), {i64(), i64()});
        llvm::Value* st = builder_.CreateCall(
            callocFn2, {builder_.getInt64(1), builder_.getInt64(stSz)},
            "asynclam.frame");

        // state = 0
        builder_.CreateStore(
            builder_.getInt32(0),
            builder_.CreateStructGEP(stateStructTy, st, STATE_FIELD));
        // outerTask field
        builder_.CreateStore(
            outerTask,
            builder_.CreateStructGEP(stateStructTy, st, OUTER_TASK_FIELD));
        // fix #3460 (§28.3 / §30.1): the heap frame holds a strong reference
        // to its own outerTask for the frame's lifetime. Mirrors the named
        // async-method path above (emitAsyncMethod): the matching release
        // runs in emitAsyncComplete (called from emitResumeDispatch's done
        // block and from the asynclam.fault boundary) just before free(self).
        auto* retainFn = runtime_.declare("bz_task_retain",
                                          llvm::Type::getVoidTy(llvm_), {ptrTy()});
        builder_.CreateCall(retainFn, {outerTask});
        // fix #3460 (§28.3 / §30.1): for an async LAMBDA that captured
        // `this` (instance method or another closure's `this`), the heap
        // frame holds a *borrow* on `this` for the frame's lifetime. Classes
        // are single-owner, so the borrow tracker is what keeps the OWNER's
        // dispose site (in the enclosing method) from racing the worker's
        // resume read of `this.<field>`. The register mirrors the named
        // async-method path above; the matching release runs in
        // emitAsyncComplete (done block) and asynclam.fault, where
        // currentThis_ has been rebound by emitFrameCaptureRestores.
        if (currentThis_ && currentThis_->getType()->isPointerTy()) {  // #6837: a scalar enum/primitive `this` has no borrow to track
            auto* registerBorrowFn =
                runtime_.declare("bz_register_borrow",
                                 llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(registerBorrowFn, {currentThis_});
        }
        // captures (lambda params + cell pointers + this), spilled from the
        // values captured above (in entry context, before any state mutation).
        for (unsigned i = 0; i < caps.size(); ++i) {
            llvm::Value* capField =
                builder_.CreateStructGEP(stateStructTy, st,
                                         (unsigned)(CAPTURE_START + i));
            if (caps[i].spillVal)
                builder_.CreateStore(caps[i].spillVal, capField);
        }

        // Drive the state machine once synchronously (§30.1 synchronous prefix).
        builder_.CreateCall(resumeFn,
                            {llvm::ConstantPointerNull::get(ptrTy()), st});
        // Return the outer task pointer (the closure's Task / Task<T> result).
        builder_.CreateRet(outerTask);
    }

    // ---- Resume: the state machine body ----
    {
        // Reset emitter state for the resume function context. The lambda's
        // captures are rebound below from the frame; no outer-frame slot state
        // carries over (the resume runs on a fresh — possibly cross-thread —
        // activation, reading only the heap frame).
        currentFn_ = resumeFn;
        // fix-forward #8127 (§8.5 / §18.5, v0.355): the resume function is a
        // LAMBDA body too — the lambda's statements are lowered HERE, not in
        // the entry `fn` that lowerLambda registered in
        // `lambdaFnEnclosingType_` (#5226). Every `currentFn_`-keyed owner
        // recovery (`thisReceiverOwner` step 5, `choiceTypeOf`'s #6318 choice
        // arm, the §22.12 base-class recoveries) therefore MISSED the
        // resume function, and `thisReceiverOwner` fell through to step 9:
        // the method whose emission is IN PROGRESS. When the lambda's owner
        // body is lowered lazily from inside ANOTHER type's member (a block
        // getter of class `B` read from record `R.Go`), that is `R.Go`, so
        // the captured class `this` was loaded as the CALLER's record struct
        // (an IR verification failure, review r39-rev-8127d B1). Key the
        // resume function to the lambda's lexical enclosing type exactly as
        // lowerLambda keys the entry, so both halves of one lambda answer with
        // one owner.
        if (const sema::TypeSymbol* lt = ctx_.lambdaEnclosingType(&lam))
            lambdaFnEnclosingType_[resumeFn] = lt;
        currentThis_ = nullptr;
        locals_.clear(); paramSlots_.clear(); refParams_.clear();
        cellVars_.clear();
        disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
        propagateBB_ = nullptr; unwindTarget_ = nullptr;
        currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0;
        asyncHandlerSpillSlots_.clear();
        // #422 (see emitAsyncMethod): a `var` CLOSURE local in the async LAMBDA's
        // own block body must be released at scope end. Compute eligibility for
        // the lambda body and key it to the lambda resume fn (where the body
        // lowers). An expression-bodied lambda has no stmts (and no such local).
        // #1416 / #1418: likewise compute the CAPTURE-CELL free eligibility so a
        // frame-local captured by a nested lambda inside this async lambda's body
        // has its cell freed at scope end (mirrors emitAsyncMethod above).
        //
        // fix #8840 (§27.5 / §28.9, v0.359): snapshot the ANCESTOR scope's
        // multiCaptureLocals_ (#4240), assignedCaptureVars_ (#8811) and
        // returnedCaptureVars_ (#4226) before THIS async lambda's own re-scan
        // clears them, and merge them back after it (below), exactly as sync
        // lowerLambda does. This venue had none of the three merges, so a cell
        // the enclosing function shares between this async lambda's env and a
        // nested sync lambda's env looked single-captured from the narrower
        // re-scan of `lam.stmts` alone. mutatedSharedCaptureCell then answered
        // false for the nested capture of a WRITTEN `string` cell: a retain on
        // the value present at capture and an envdtor release of the cell's
        // last value, the frame's only reference:
        //     var f2 := async lambda() => do await Task.Delay(0);
        //         var g := lambda() => s.Length; s := s + "c"; return g(); end;
        //     var r := await f2(); return r + s.Length;  // `s` freed by lam$1's envdtor
        const std::unordered_set<const void*> ancestorMultiCaptureLocals8840 =
            multiCaptureLocals_;
        const std::unordered_set<const void*> ancestorAssignedCaptureVars8840 =
            assignedCaptureVars_;
        // fix #10667 (round 2, §27.5 / §28.9 / §14.1, v0.361): the same
        // snapshot for the narrower set — the locals a CAPTURING LAMBDA
        // assigns to — and the same merge below, for the same reason
        // (#8840's own argument: a fact about the enclosing chain must not be
        // lost by this venue's narrower re-scan).
        const std::unordered_set<const void*> ancestorAssignedInLambdaVars10667 =
            assignedInLambdaVars_;
        const std::unordered_set<const void*> ancestorReturnedCaptureVars8840 =
            returnedCaptureVars_;
        boxCaptureLocals_.clear();
        singleCaptureLocals_.clear();
        assignedCaptureVars_.clear();  // fix #2706
        assignedInLambdaVars_.clear();  // fix #10667 (round 2)
        returnedCaptureVars_.clear();  // fix #4198
        definitelyEscapingLambdas_.clear();
        boxCaptureLocalsFn_ = resumeFn;
        cellFreeEligible_.clear();
        unwindUnsafeCellFree_.clear();  // fix #2334
        sharedCellEnvdtorFreeOwner_.clear();  // fix #3426
        cellFreeEligibleFn_ = resumeFn;
        if (!lam.exprBody) {
            collectClosureReleaseEligible(lam.stmts);
            collectBoxCaptureLocals(lam.stmts);
            collectDefinitelyEscapingLambdas(lam.stmts);
            // Must run AFTER collectClosureReleaseEligible (uses its result).
            // fix #4524 (§27.5 / §28.9, v0.306): the async twin of the sync
            // lambda's own re-scan — `&lam` gates the #3426 election exactly
            // as it does there.
            collectCellFreeEligible(lam.stmts, &lam);
        } else {
            closureReleaseEligible_.clear();
            // fix #3773 (§27.5 / §28.9, v0.286): closureLocalCandidates_ must
            // clear alongside closureReleaseEligible_ — the two halves of one
            // contract (LANE_RULES §8), and here it is LOAD-BEARING rather than
            // merely hygienic. collectClosureReleaseEligible (which repopulates
            // BOTH sets together) never runs for an expression body, while
            // closureReleaseEligibleFn_ IS pinned to resumeFn just below, so
            // `returnedClosureLocalOwnsPlusOne`'s fn-token gate is satisfied for
            // this body while its body-membership set still holds whatever the
            // ENCLOSING (or a sibling) scan last put there. The new return-site
            // mint added below asks exactly that predicate, so a stale hit would
            // suppress the mint for an identifier that merely CAPTURES an outer
            // closure local — reopening the very heap-use-after-free this fix
            // closes. Mirrors LlvmBackend_Exprs2.cpp's sync-lambda expr-body
            // branch (the #3757 follow-up) token-for-token.
            //
            // ⚠ On its own this line fixes NOTHING: issue 3773's original
            // one-line remedy was exactly this clear, and it was implemented,
            // rebuilt and measured by the #3757/#3762 lane against the repro,
            // which crashed identically — because the expression-body branch had
            // no mint logic to suppress in the first place. It becomes
            // load-bearing only together with the mint below.
            closureLocalCandidates_.clear();
        }
        // fix #8840 (§27.5 / §28.9, v0.359): merge the ancestor's capture
        // facts back in (see the snapshots above), for both branches: an
        // expression body never re-scans, so its sets are empty after the
        // clears. Each merge mirrors its sync lowerLambda twin. #4240: a key
        // the ancestor proved shared by 2+ envs joins multiCaptureLocals_ and
        // LEAVES singleCaptureLocals_, which only makes the sole-holder gates
        // more conservative. #8811 / #4226: "written" and "returned by name"
        // somewhere in the enclosing chain are membership facts, so a union is
        // sound. Every merge only adds a key naming an ancestor's cell, which
        // makes mutatedSharedCaptureCell suppress a nested env's retain AND
        // release together: at worst a leak of the cell's final value
        // (#2718), never an over-release.
        for (const void* k : ancestorMultiCaptureLocals8840) {
            multiCaptureLocals_.insert(k);
            singleCaptureLocals_.erase(k);
        }
        for (const void* k : ancestorAssignedCaptureVars8840)
            assignedCaptureVars_.insert(k);
        // fix #10667 (round 2, §27.5 / §28.9 / §14.1, v0.361): the same
        // merge for the narrower set — a union, like #8811's sync twin: the
        // fact is a membership one, and it can only turn the #10667
        // substitution into a DECLINE (a bounded leak, never a second
        // release).
        for (const void* k : ancestorAssignedInLambdaVars10667)
            assignedInLambdaVars_.insert(k);
        for (const void* k : ancestorReturnedCaptureVars8840)
            returnedCaptureVars_.insert(k);
        closureReleaseEligibleFn_ = resumeFn;
        // fix #2132 / #2142 / #2143 / #1871 / §28.9 / §28.11: re-establish the
        // borrowing-`Array<T>` / `Set<T>` / `Dictionary<K,V>` literal /
        // materializer scope-end reclaim eligibility for the async LAMBDA's
        // resume fn too (see emitAsyncMethod's mirror). Without it a
        // `var xs: Array<T> := [ … ]` in an async lambda body held across an await
        // is spilled/restored (the smAllocaToField_ fix) but never FREED on the
        // lambda's async return edge — its backing leaks. Expression-bodied lambdas
        // have no stmts (and no such local); clear the (enclosing method's) set so
        // its entries cannot misapply under this resume fn's key.
        //
        // fix #8831 (§27.5 / §28.9, v0.359): the #7558 PREDICATE is enabled
        // here, exactly as in emitAsyncMethod above: a SAFE READ of the tracked
        // local inside a nested lambda body is a borrow rather than an escape
        // when `captureCellFreeNonEscaping` holds for it. The predicate reads
        // `cellFreeEligible_`, which the collectCellFreeEligible(lam.stmts,
        // &lam) call above (after collectClosureReleaseEligible, as that pass
        // requires) has just populated for THIS body, with
        // `cellFreeEligibleFn_` pinned to resumeFn — the function the body
        // lowers in — so the predicate's `currentFn_ == cellFreeEligibleFn_`
        // guard is satisfied.
        //
        // The async-lambda body's OWN reads are never lifted: the walker's
        // `asyncLambdaDepth` guard is what keeps a read inside an async
        // lambda's body conservative, and the fix-forward guards of #7558 (a
        // read must reach a VALUE COPY; a `string` step is not a copy) apply
        // unchanged.
        if (!lam.exprBody)
            collectBorrowingArrayFreeEligible(lam.stmts,
                                              /*yieldIsBorrowIterYield=*/false,
                                              /*lambdaCaptureBorrow=*/true);  // fix #8831
        else {
            borrowingArrayFreeEligible_.clear();
            dictMaterializerFreeEligible_.clear();
            groupingFreeEligible_.clear();
            dictEntryKeyReleaseEligible_.clear();  // fix #3720
            dictEntryValueReleaseEligible_.clear();  // fix #6470
            setLiteralFreeEligible_.clear();   // #2142
            dictLiteralFreeEligible_.clear();  // #2143
            takeCurrentDictFreeEligible_.clear();  // fix #3880
            literalTreeAggregateEligible_.clear();  // fix #2660
            dictFlatValueFreeSafe_.clear();  // fix #5106 follow-up
        }
        borrowingArrayFreeEligibleFn_ = resumeFn;
        dictMaterializerFreeEligibleFn_ = resumeFn;
        groupingFreeEligibleFn_ = resumeFn;
        dictEntryKeyReleaseEligibleFn_ = resumeFn;  // fix #3720
        dictEntryValueReleaseEligibleFn_ = resumeFn;  // fix #6470
        setLiteralFreeEligibleFn_ = resumeFn;   // #2142
        dictLiteralFreeEligibleFn_ = resumeFn;  // #2143
        takeCurrentDictFreeEligibleFn_ = resumeFn;  // fix #3880
        // fix #3728 (§15.1.1 / §15.3 / §29.7 / §30.6, v0.286): re-establish the
        // §15.3 (#747) move-only owning inline-array TRANSFER analysis for the
        // async LAMBDA's resume fn too — the #3699 fix gave `emitAsyncMethod` /
        // `emitIteratorMethod` / `emitAsyncIteratorMethod` this exact
        // re-establishment (LlvmBackend_Async.cpp ~L1400,
        // LlvmBackend_Iterators.cpp) but DELIBERATELY declined the async lambda
        // ("issue 3728 carries the root cause and the fix pointer" — that
        // comment, ~60 lines above `emitAsyncMethod`'s own copy of this block):
        // pinning `moveOnlyArrayTransferredFn_` here without the body block's
        // `emitDisposals` fix (this commit, below) would register a Disposal
        // into `disposeStack_` that the pop below still discarded — measured
        // ZERO effect, hence declined as unprovable. With the body block now
        // running `emitDisposals` on the normal edge, this registration is live
        // for the first time. Same NO-NEW-PREDICATE / re-run-the-analysis-over-
        // the-SAME-body argument as #3699 (LANE_RULES §6): a re-pointed-but-
        // stale set would double-free a transferred-out `[N owned]T` (§15.3).
        // Expression-bodied lambdas have no stmts (and no such local).
        if (!lam.exprBody)
            collectMoveOnlyArrayTransferred(lam.stmts);
        else
            moveOnlyArrayTransferred_.clear();
        moveOnlyArrayTransferredFn_ = resumeFn;
        // CRITICAL (nested lambda): the await spill/restore loop iterates
        // smAllocaToField_, mapping a suspend-local's alloca → its frame field.
        // An ENCLOSING async method's resume populated this with ITS allocas
        // before lowerLambda was reached; if not cleared, the lambda's await
        // would spill/restore those foreign allocas inside the lambda's resume
        // function — a cross-function instruction reference (IR verifier failure).
        // Reset it so only the lambda body's own suspend-locals are tracked.
        // (smLocalFields_ is overwritten wholesale by emitResumeDispatch below.)
        smAllocaToField_.clear();
        // fix #3499 (§27.5 / §30.6, v0.283): same argument, same sentence — the
        // enclosing resume's restored-parameter allocas are NOT this function's,
        // and boxedStorage tests this set directly (it is not gated on
        // smCellFrameFn_). Refilled for THIS resume by the restore loop below.
        smRestoredParamSlots_.clear();

        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", resumeFn);
        builder_.SetInsertPoint(entry);

        llvm::Value* self = resumeFn->getArg(1);

        // Restore captures from the frame into fresh slots, re-establishing the
        // exact binding lowerLambda's prologue set up (so body identifier reads
        // resolve identically). A shared-cell capture (§27.5) re-marks cellVars_
        // so reads/writes route through the cell; `this` sets currentThis_.
        for (unsigned i = 0; i < caps.size(); ++i) {
            const FrameCapture& fc = caps[i];
            llvm::Value* capField =
                builder_.CreateStructGEP(stateStructTy, self,
                                         (unsigned)(CAPTURE_START + i));
            llvm::Value* val = builder_.CreateLoad(fc.fieldTy, capField);
            if (fc.isThis) {
                currentThis_ = val;
                continue;
            }
            auto* slot = entryAlloca(fc.fieldTy);
            builder_.CreateStore(val, slot);
            if (fc.cellValTy) cellVars_[slot] = fc.cellValTy;
            if (fc.paramSym) {
                paramSlots_[fc.paramSym] = slot;
                // fix #3484 follow-up: an async lambda restores its own params
                // unconditionally here, exactly as emitFrameCaptureRestores does
                // for a method, so this alloca is valid fall-back storage after a
                // resume.
                //
                // ⚠ This comment used to continue "Its captured LOCALS are NOT
                // covered — this frame is hand-rolled and reserves no pre-box
                // field — so boxedStorage declines those". `fix #3499` (200
                // lines above, published 20 lines below) reserves exactly that
                // field and wires it into smAllocaToField_, so captured locals
                // ARE covered now and boxedStorage admits them. The old text
                // survived the change that falsified it; it is corrected rather
                // than deleted because the decline it describes is what the
                // #3484 follow-up was reasoning about.
                smRestoredParamSlots_.insert(slot);
            }
            if (fc.localDecl) locals_[fc.localDecl] = slot;
        }
        // fix #3499 (§27.5 / §30.6 / §30.1, v0.283): publish the capture-cell
        // field maps for the fn the body actually lowers into (the resume, not
        // the closure entry) — the async-lambda spelling of the publication
        // emitAsyncMethod / emitIteratorMethod / emitAsyncIteratorMethod already
        // do. lowerLambda reads these when it boxes a captured parameter or
        // local and wires the holder (resp. the pre-boxing alloca) into
        // smAllocaToField_, so the existing emitAwaitSuspend spill/restore
        // carries it across every suspension lowered after the capture site.
        // Keyed by function because paramSlots_/locals_ are rebuilt per emitted
        // function and a nested emission must not inherit this frame's indices.
        // All three are cleared by clearSmFrame and saved/restored around BOTH
        // nested-lambda emissions in lowerLambda — the two halves of the one
        // contract issue 3505 names (per §13 of the lane rules).
        smParamCellField_ = paramCellFields;
        smLocalPreBoxField_ = localPreBoxFields;
        smCellFrameFn_ = resumeFn;
        // fix #2817 / #2807 / #429 / §4.6 / §28.9 / §28.3 / §30.6 (v0.240): the
        // `var` STRING-local refcount analysis must describe the async LAMBDA's
        // RESUME fn too — the same re-establishment performed just above for the
        // closure (#422), capture-cell (#1416/#1418) and borrowing-collection
        // (#2132/#2142/#2143) analyses. Without it every `var` string local in
        // an async lambda body leaked both of its allocations, per invocation
        // (#2817 — measured 1904 bytes / 80 allocations for 20 invocations x 2
        // locals). Block bodies only: an expression body has no LocalDecl to
        // arm, and leaving the token unpinned there keeps that path unchanged.
        // The enclosing function's sets/token are saved and restored by
        // lowerLambda around this whole call (fix #2817), so this pin cannot
        // leak back into the body that is building the closure.
        //
        // The frame-spill dimension is the one emitAsyncMethod already argued:
        // collectSuspendLocals gives every LocalDecl in the body a frame field
        // and emitAwaitSuspend spills/restores every mapped alloca around each
        // suspend, so the alloca a scope-end Disposal loads holds the live value
        // on whichever activation reaches the exit; a SUSPEND returns from resume
        // without touching disposeStack_, so a local live across an `await` is
        // released once, by the activation that completes. // per §28.9, §30.2
        if (!lam.exprBody) {
            collectStringReleaseEligible(lam.stmts);
            stringReleaseEligibleFn_ = resumeFn;
            // fix #2696 / §28.1 / §28.9: CO-GATE the parameter retain with the
            // parameter release the pin just enabled (see lowerLambda's mirror
            // and emitAsyncMethod's). Emitted in the resume ENTRY block, which
            // dominates every assignment and re-runs on every activation, while a
            // given activation can release the incoming value at most once (after
            // the first assignment the slot holds a value this frame owns) — so
            // retains >= releases on every path: a surplus retain leaks one
            // reference per resume, it can never over-release.
            if (paramSyms) retainAssignedStringParams(lam.stmts, *paramSyms);
            // fix #4174 follow-up: the closure twin — see
            // retainAssignedClosureParams' own comment. Paired with this
            // branch's own collectClosureReleaseEligible(lam.stmts) /
            // closureReleaseEligibleFn_ = resumeFn pin (below, this venue).
            if (paramSyms) retainAssignedClosureParams(lam.stmts, *paramSyms);
        } else {
            // fix #4044 (§22.4 / §28.9 / §30.1 / §30.6, v0.295): the
            // EXPRESSION-bodied async lambda arm — `Lam.exprBody` is a single
            // `ast::Expr*` (no statement list to pin), so without these two
            // pins `outVarStringReleaseEligible` (gate 4 of
            // `registerOutVarStringRelease` and
            // `registerCtorOutVarStringRelease`) bails before any verdict:
            //   * gate 3 (`currentFn_ != stringReleaseEligibleFn_`) fails —
            //     the recipient's scope-end release registration is therefore
            //     never run, and the `n := s + "-tail"` producer reference
            //     stored into the recipient's bare `entryAlloca` is never
            //     decremented. Measured 20500 B / 1000 iterations on the
            //     sibling test's SCOPE NOTE repro.
            //   * gate 4 (the StringEscapeWalker) is short-circuited on the
            //     null body pin and answers false — the leak-over-UAF safe
            //     default.
            // The pins are saved and restored around this call by lowerLambda
            // (#2641 pattern), so an inner lambda's pin cannot leak back into
            // the outer body that is building the closure.
            stringReleaseEligibleFn_ = resumeFn;
            stringReleaseAnalyzedExpr_ = lam.exprBody.get();
        }
        (void)paramSyms;  // params are restored via caps (paramSlots_) above

        // State field GEP — read by the resume dispatch, written at each await.
        llvm::Value* stateGEP =
            builder_.CreateStructGEP(stateStructTy, self, STATE_FIELD);

        // Build a StateMachineFrame view for the kind-agnostic dispatch + the
        // lowerLocalDecl frame-backing path (which keys off smLocalFields_).
        StateMachineFrame frame;
        frame.structTy = stateStructTy;
        frame.stateField = STATE_FIELD;
        frame.captureStart = CAPTURE_START;
        frame.localStart = LOCAL_START;
        frame.currentValField = OUTER_TASK_FIELD;
        frame.bodyLocals = bodyLocals;
        frame.localFields = localFields;

        unsigned numAwaits = lam.exprBody
                                 ? countAwaitsInExpr(lam.exprBody.get())
                                 : countAwaits(lam.stmts);

        // Publish the live state BEFORE emitResumeDispatch: its `emitDone`
        // callback (the switch-default "exhausted" block) runs emitAsyncComplete,
        // which reads smStateStruct_/smSelf_/asyncOuterTaskField_. emitResumeDispatch
        // sets these only AFTER calling emitDone, so for a NESTED async lambda the
        // enclosing method's (stale) frame would otherwise be used — producing a
        // GEP into %async.Main with the lambda resume's frame arg (cross-function
        // reference → IR verifier failure). Setting them here makes emitDone use
        // the LAMBDA's frame. (A top-level async method is unaffected: there the
        // enclosing smStateStruct_ is null, so emitAsyncComplete is a no-op in the
        // method's mn.done — which is never the real completion path anyway.)
        smStateStruct_ = stateStructTy;
        smSelf_ = self;

        std::vector<llvm::BasicBlock*> stateBBs = emitResumeDispatch(
            frame, self, stateGEP, numAwaits,
            [&]() {
                emitAsyncComplete(/*value=*/nullptr);
                builder_.CreateRetVoid();
            });

        // §30.9 (basic): the async fault boundary — an uncaught throw / faulted-
        // await re-raise completes the OUTER task with the in-flight exception
        // object and returns. Identical to emitAsyncMethod.
        auto* faultBB = llvm::BasicBlock::Create(llvm_, "asynclam.fault", resumeFn);
        unwindTarget_ = faultBB;
        {
            llvm::IRBuilder<>::InsertPointGuard guard(builder_);
            builder_.SetInsertPoint(faultBB);
            llvm::Value* otField = builder_.CreateStructGEP(
                stateStructTy, self, OUTER_TASK_FIELD);
            llvm::Value* outerTask = builder_.CreateLoad(ptrTy(), otField);
            llvm::Value* excObj =
                builder_.CreateLoad(ptrTy(), emitExcSlot(), "asynclam.fault.exc");
            // fix #7943 (§30.9, v0.357): the escape boundary. The runtime
            // decides whether the task OWNS the instance or carries it as a
            // borrow of the task that owns it (bz_task_complete_escaped_fault).
            auto* completeErrObjFn = runtime_.declare("bz_task_complete_escaped_fault",
                                                      llvm::Type::getVoidTy(llvm_),
                                                      {ptrTy(), ptrTy()});
            builder_.CreateCall(completeErrObjFn, {outerTask, excObj});
            builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                 emitExcSlot());
            emitFreeSpillArea(self);
            // fix #3460 (§28.3 / §30.1): release the frame's strong reference
            // to outerTask (retained in emitAsyncLambda immediately after the
            // outerTask field was stored). Mirror of the success edge in
            // emitAsyncComplete and of the named-method fault path above.
            auto* releaseFn = runtime_.declare("bz_task_release",
                                               llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(releaseFn, {outerTask});
            // fix #3460: release the borrow on `this` (async lambdas that
            // captured `this`). Mirrors the success edge in emitAsyncComplete.
            if (currentThis_ && currentThis_->getType()->isPointerTy()) {  // #6837: a scalar enum/primitive `this` has no borrow to track
                auto* releaseBorrowFn =
                    runtime_.declare("bz_release_borrow",
                                     llvm::Type::getVoidTy(llvm_), {ptrTy()});
                builder_.CreateCall(releaseBorrowFn, {currentThis_});
            }
            auto* freeFn2 = runtime_.declare("free", llvm::Type::getVoidTy(llvm_),
                                             {ptrTy()});
            builder_.CreateCall(freeFn2, {self});
            builder_.CreateRetVoid();
        }

        // Emit the body from state 0.
        builder_.SetInsertPoint(stateBBs[0]);
        disposeStack_.emplace_back();
        if (lam.exprBody) {
            // §30.6: an expression-bodied async lambda's value completes the
            // outer task (§30.1 `return expression;`). `await` inside the
            // expression lowers as a suspend point; the resulting value is what
            // completes the task. A no-value `Task` lambda (resultTy == null)
            // ignores the value and completes with no result.
            //
            // fix #3960 (§30.5, v0.295): detect the §30.5 kind-2/kind-3 shape
            // of THIS body expression before lowering it — mirrors
            // lowerReturnStmt's block-body detection (detectAsyncPatternAKind
            // is the shared helper). MUST run before lowerExpr: lowerAwait
            // reads asyncChainedReturn_ during the await lowering below to
            // decide whether to suppress the source task's immediate free.
            detectAsyncPatternAKind(lam.exprBody.get());
            // fix #9138 (§28.3.11 *Unbound owned temporaries* *The return
            // slot*, §30.5, v0.359): an expression-bodied async lambda's value
            // COMPLETES the outer task (§30.6) — the task owns the result, so
            // the value is transferred out of the body, exactly as the
            // block-bodied `return e;` transfers it into the return slot. The
            // CG60 chain-call arm registers no §28.3.11 disposal of its own for
            // it.
            //
            // ONLY for a VALUE-completing task (`resultTy` non-null). A
            // no-value `Task` (`async lambda() => C.Make()();` at a
            // `() -> Task` slot) "ignores the value and completes with no
            // result" (the completion below passes null), so the task never
            // owns the value: it is §28.3.11's unbound temporary, and the CG60
            // registration is its only disposal. Handing it off there leaked
            // it on every await.
            llvm::Value* v = resultTy
                                 ? lowerChainCallHandedOff(lam.exprBody.get())
                                 : lowerExpr(*lam.exprBody);
            const ManagedValue bodyMv = followManaged(ManagedValue{}, v);
            // fix #3960: read-and-reset, exactly like lowerReturnStmt's
            // block-body twin (LlvmBackend_Stmts.cpp) — lowerAwait has now
            // consumed the flag (if set) to suppress the source task's free;
            // reset before any possible re-entry (a nested async lambda
            // compiled while lowering a larger enclosing expression, though
            // none exists on this direct path today).
            bool chainedReturn = asyncChainedReturn_;
            asyncChainedReturn_ = false;
            bool borrowedReturn = asyncBorrowedReturn_;
            asyncBorrowedReturn_ = false;
            // fix #5949 follow-up: not provably owned by the task (see the
            // helper) — same "teardown disposes nothing" outcome as a
            // borrowed source. An expression body has no ReturnStmt, so only
            // the literal `new Object()` qualifies. // per §30.5
            if (asyncObjectResultNotProvablyOwned(lam.exprBody.get(), false))
                borrowedReturn = true;
            // fix #3773 (§27.3 / §27.5 / §28.9 / §30.6, v0.286): mint the
            // return-site +1 for the value that completes the outer task,
            // mirroring `lowerLambda`'s OWN expression-body mint
            // (LlvmBackend_Exprs2.cpp, the `#429 (closure CALL-RETURN category)`
            // block) token-for-token, with `resultElemSemaTy` — §30.6's T, the
            // async spelling of that site's `retSemaTy` — as the return type.
            //
            // This branch previously handed `v` STRAIGHT to emitAsyncComplete
            // with no ownership adjustment of any kind, so an
            // `async lambda() => <captured outer closure local>` completed its
            // task with a +0 BORROW of a cell the capturing environment still
            // owns. The consumer that makes that fatal is the lambda ENVIRONMENT
            // DESTRUCTOR, which releases a captured closure-typed cell keyed
            // purely on its function type on the invariant that a closure local's
            // slot owns +1 (LlvmBackend_Exprs2.cpp's envdtor): the async lambda's
            // own env released the captured local while the awaited result still
            // aliased it — measured as `heap-use-after-free ... in lam$2, freed
            // by bz$lam$1$envdtor` for issue 3773's repro, and as a plain
            // `attempting double-free` when the awaited result is re-captured by
            // a sibling lambda local in the same scope. Minting here is the same
            // trade the SYNC lambda venue already makes and the direction
            // `returnedClosureLocalOwnsPlusOne`'s own contract names ("at worst
            // a leak, never a UAF/double-free"): a shape whose consumer never
            // releases the result gains a leak the sync venue has always had
            // (measured identical, both venues), and the two venues now AGREE —
            // the invariant issue 2688 established between a lambda's two body
            // forms, applied between a lambda's two KINDS.
            //
            // Guarded by the terminator check the completion below already uses:
            // an expression that threw diverted control to `faultBB` and left
            // this block terminated, so nothing is appended after a terminator.
            // Runs BEFORE the scope disposal below so the mint cannot be
            // observed by a disposal of the same value.
            // `resultTy` null means a no-value `Task` whose value is discarded
            // (see the completion call below), so nothing is minted for it.
            //
            // ⚠ The mint keys off the BODY EXPRESSION's own sema type, not
            // `resultElemSemaTy`. That is deliberate and it is the same node the
            // sync venue keys off (`retSemaTy` there IS
            // `ctx_.exprType(*lam.exprBody)` for a non-async expression body —
            // LlvmBackend_Exprs2.cpp's `else if (lam.exprBody)` arm), and it is
            // the type of the value actually being minted for. It is also the
            // only one that is right on BOTH of `resultElemSemaTy`'s two
            // derivations: with a call-site annotation the caller passes
            // `Task<T>`'s genericArgs[0] (= T, correct), but with NO annotation
            // — `var f := async lambda() => inner;`, this issue's own repro —
            // the fallback passes the lambda's whole `funcReturn`, which #800
            // Layer-2 made the WRAPPED `Task<T>`, so `resultElemSemaTy->kind` is
            // `Named` and neither arm below could ever fire. (Measured: the
            // first cut of this fix keyed on `resultElemSemaTy` and changed
            // nothing at all — kind=Named for the repro. The
            // annotated/unannotated disagreement is a separate defect, filed.)
            const sema::TypeRef* bodySemaTy = ctx_.exprType(*lam.exprBody);
            if (v && resultTy && bodySemaTy &&
                v->getType()->isPointerTy() &&
                !terminatorOrNull(builder_.GetInsertBlock())) {
                // ⚠ NO STRING ARM. The sync venue this block mirrors has one
                // (`emitStringRetain` beside its closure retain), and it was
                // written here, built and MEASURED — then removed, because in
                // this venue it is a pure regression:
                //   * every string shape that could over-release is already
                //     CLEAN on the parent — a captured outer `string` local, a
                //     `string` field read (`=> this.sf`), and the enclosing
                //     method's own `string` parameter, each with the awaited
                //     result re-captured by a sibling lambda whose envdtor
                //     releases it: 0 leaked, no double-free, all three;
                //   * and the arm turned two of those from clean into a
                //     7400 B / 400-allocation leak per 200 activations, where
                //     the SYNC twin of the same program stays clean.
                // The asymmetry is on the CONSUMER side, not here: `var g :=
                // f();` off a closure call arms a scope-end string release,
                // while `var g := await f();` does not recognise the awaited
                // result as a producer at all, so a string minted here has
                // nobody to discharge it. Landing the arm before that
                // recognition exists would buy no soundness and cost a leak, so
                // it is declined with reasons and filed rather than shipped
                // (LANE_RULES §4). The closure arm below is landed because it
                // has the opposite measurement: it removes a real double-free.
                // Closure: retain unless the body is a +1 closure producer (a
                // lambda literal / method reference / user-method closure-return
                // call) or is an identifier naming a closure local that owns +1.
                // The third predicate is answerable at all here only because the
                // `closureLocalCandidates_.clear()` above makes it describe THIS
                // body; without that clear it would read an enclosing scan's set.
                //
                // ⚠ ONE ASYNC-SPECIFIC EXCLUSION beyond the sync venue's
                // three: a closure value that arrives from A CALLEE THAT MINTS
                // ON RETURN — a user method with a declared function return
                // type, or a lambda body (either form) — already carries that
                // callee's +1 and must be TRANSFERRED, not minted again. The
                // syntactic test is a CallExpr of any shape, or an `await`.
                //
                // ⚠⚠ THE SYNTACTIC TEST IS WIDER THAN THE PROPERTY IT STANDS
                // FOR, and deliberately so. One callee shape reachable through
                // it does NOT mint: an async METHOD's `return e;`, whose
                // lowering (`lowerReturnStmt`'s async arm,
                // LlvmBackend_Stmts.cpp ~L2190) completes the task and returns
                // ~90 lines before every return-site mint. So
                // `async method GetA(): Task<() -> int> return this.handler;`
                // consumed as `=> await this.GetA()` hands back a +0 borrow
                // that this exclusion declines to repair — measured
                // `attempting double-free` (x2, 200 activations) on BOTH the
                // parent and this fix, i.e. NOT a regression introduced here,
                // and NOT repairable here either: nothing at this site can tell
                // that callee apart from `async method MkA(): Task<() -> int>
                // return lambda() => 7;`, which DOES hand back a +1 and which
                // minting again leaks (8000 B / 200, measured). The callee's
                // own return is where the difference lives, and that is issue
                // 3788's arm; when it mints, this exclusion becomes exact.
                //
                // Extending `isUserMethodClosureReturnCall` itself was rejected
                // rather than done: it also drives
                // `collectClosureReleaseEligible`'s ADMISSION of a local to the
                // scope-end release set (Setup.cpp ~L24583 states the positive
                // form — "the callee mints exactly +1 on return, so the caller's
                // local transfers that single reference"), where widening it
                // would arm releases for call results the callee may still
                // reference. `isPlusOneClosureProducer` (Setup.cpp ~L23416-23421)
                // is where that restriction is argued — "the callee may hand
                // back a function value WITHOUT a fresh +1 … so caller-side
                // release of a call result could free a value the callee still
                // references (UAF)" — with `isPlusOneStringProducer`
                // (~L19846-19850) carrying the same sentence for strings. So the
                // widening is scoped to this one mint decision, not to the
                // shared predicate. Measured, 200 activations each, awaited
                // result re-captured by a sibling lambda whose envdtor releases
                // it: `=> await C.MkA()` and `=> f2()` (a closure-typed LOCAL's
                // call) are both clean on the parent and both leaked
                // 8000 B / 200 without this exclusion.
                const ast::Expr* be = lam.exprBody.get();
                bool arrivesFromCallee =
                    dynamic_cast<const ast::CallExpr*>(be) != nullptr;
                if (auto* un = dynamic_cast<const ast::UnaryExpr*>(be))
                    if (un->op == "await") arrivesFromCallee = true;
                // §28.9 (v0.361): the task's result slot holds +1. A
                // statement temp hands its reference over; any other source
                // is a borrow the result takes a reference of.
                if (protoUniformFn() && managedAs(bodyMv, v).parked())
                    forwardIfParked(managedAs(bodyMv, v));
                else if (bodySemaTy->kind == sema::TypeRef::Kind::Function &&
                    (protoUniformFn() || !arrivesFromCallee))
                    retainFnValue(managedAs(bodyMv, v));
            }
            // §30.3 / §28.9 (v0.362): the PRODUCER's half of a `Task<string>`
            // result — the task's result slot takes a reference of its OWN and
            // the task gives it back at its teardown (the string-element
            // release thunk, armed here through the runtime's
            // `bz_task_str_result_prepare`). The async-lambda twin of the
            // async-method return edge (LlvmBackend_Stmts.cpp), for the
            // EXPRESSION body; the block body goes through that edge.
            //
            // The slot's reference is the value's own when the value brought
            // one: a +1 producer rvalue's reference transfers into the slot
            // (§28.3). Otherwise the value is a LEND (a storage read — §28.9
            // *Accessor faces are uniform*) and the slot mints a reference of
            // its own, so the value stays alive at least until the task's
            // teardown (§28.9 *Held while referenced*).
            //
            // Emitted BEFORE this scope's disposals (a captured local the
            // value lends is released below — the mint must precede that) and
            // before the completion (bz_task_complete may let a racing thread
            // free the task, so the disposer must be in place before it).
            //
            // fix #10810 (§14.1, v0.363): a body typed by a bare `T` the
            // active substitution binds to (non-nullable) `string` is the
            // same `Task<string>` result (`resolveTypeParamRef`).
            const sema::TypeRef* bodyResTy =
                bodySemaTy && !bodySemaTy->nullable &&
                        isBareTypeParamRef(bodySemaTy) &&
                        stringUnderActiveSubst(bodySemaTy)
                    ? resolveTypeParamRef(bodySemaTy)
                    : bodySemaTy;
            if (v && resultTy && bodyResTy && v->getType()->isPointerTy() &&
                bodyResTy->kind == sema::TypeRef::Kind::Primitive &&
                bodyResTy->primitive == sema::PrimitiveType::String &&
                !bodyResTy->nullable && !chainedReturn && !borrowedReturn &&
                smStateStruct_ && smSelf_ &&
                !terminatorOrNull(builder_.GetInsertBlock())) {
                const bool slotOwnsRef =
                    isPlusOneStringProducer(lam.exprBody.get());
                llvm::Value* otField = builder_.CreateStructGEP(
                    smStateStruct_, smSelf_, asyncOuterTaskField_);
                llvm::Value* outerTask =
                    builder_.CreateLoad(ptrTy(), otField, "strres.outer");
                auto* prepareFn = runtime_.declare(
                    "bz_task_str_result_prepare", llvm::Type::getVoidTy(llvm_),
                    {ptrTy(), ptrTy(), i32()});
                builder_.CreateCall(
                    prepareFn,
                    {outerTask, v,
                     llvm::ConstantInt::get(i32(), slotOwnsRef ? 1 : 0)});
            }
            // fix #3728 (§28.3 / §28.10 / §30.6, v0.286): dispose this scope's
            // registrations (a match-arm scrutinee backstop is the only thing
            // an expr-bodied lambda can register here — §28.10's own example
            // uses a block body for `using var`, so this branch is a
            // completeness mirror of the stmts branch below, not the
            // measured leak) on the un-terminated normal edge, mirroring
            // emitAsyncMethod's fall-off disposal (~L1610) and gated by the
            // SAME terminator check already guarding the completion below —
            // an expression that threw already diverted control to `faultBB`
            // and left the block terminated, so this does not run twice. `v`
            // is the completing VALUE, never a disposeStack_-registered
            // temporary (only bound names/backstops are registered), so
            // disposing the scope here cannot free the value being handed to
            // `emitAsyncComplete`.
            //
            // fix #3960 (§30.5 kind 2, v0.295): defer the chained source's own
            // scope-end disposal BEFORE the scope-dispose call below, exactly
            // as lowerReturnStmt's non-finally branch does relative to
            // `emitAllDisposals()` — see deferChainedAsyncReturnSource. Guarded
            // by the same terminator check as the disposal/completion below (an
            // expression that threw already diverted control to `faultBB` and
            // left the block terminated; emitting a Store into a terminated
            // block is invalid IR).
            if (chainedReturn && !terminatorOrNull(builder_.GetInsertBlock()))
                deferChainedAsyncReturnSource(lam.exprBody.get());
            if (!terminatorOrNull(builder_.GetInsertBlock()))
                emitDisposals(disposeStack_.back());
            if (!terminatorOrNull(builder_.GetInsertBlock())) {
                // fix #3960 (§30.5 kind 1/2, v0.295): attach the kind-1 per-T
                // result disposer (or the kind-2 chained slot) to the outer
                // task BEFORE emitAsyncComplete — same race-safety ordering
                // emitAsyncPatternAResultDecision's own doc comment states:
                // bz_task_complete notifies continuations that may free the
                // outer task on a racing thread, so any attachment chained
                // AFTER complete would touch freed memory. This is the call
                // the pre-fix expression-body branch never made at all.
                emitAsyncPatternAResultDecision(chainedReturn, borrowedReturn);
                emitAsyncComplete(resultTy ? v : nullptr);
                builder_.CreateRetVoid();
            }
        } else {
            bool term = lowerBody(lam.stmts);
            // fix #3728 (§28.3 / §28.10 / §30.6, v0.286): emitAsyncLambda's
            // block-body resume pushed this scope and popped it with NO
            // `emitDisposals` between — every `using var` / owned local /
            // borrowing-`Array<T>` literal / `[N owned]T` registration this
            // scope collected was discarded, so no destructor and no free
            // ever ran on the normal (fall-through) edge (measured: 3200 B /
            // 200 for `using var`, 24000 B / 400 for an `Array<int>`
            // literal). Mirrors emitAsyncMethod's identical fix (#938,
            // ~L1600-1611) verbatim, including its `term` guard: a body that
            // ended in an explicit `return` already ran emitAllDisposals via
            // the return handler, so re-running here would double-dispose —
            // this is gated to the un-terminated fall-off path exactly as
            // the method twin is.
            if (!term && !terminatorOrNull(builder_.GetInsertBlock()))
                emitDisposals(disposeStack_.back());
            if (!term && !terminatorOrNull(builder_.GetInsertBlock())) {
                emitAsyncComplete(/*value=*/nullptr);
                builder_.CreateRetVoid();
            }
        }
        disposeStack_.pop_back();

        // `await using` orphan-state termination (parity with emitAsyncMethod).
        if (smDoneBB_) {
            for (unsigned s = smNextSuspendState_ + 1; s < smStateBBs_.size();
                 ++s) {
                auto* orphanBB = smStateBBs_[s];
                if (orphanBB && !terminatorOrNull(orphanBB)) {
                    llvm::IRBuilder<> tmp(orphanBB);
                    tmp.CreateBr(smDoneBB_);
                }
            }
        }

        // Repair SSA dominance broken by awaits in larger expressions (#438).
        fixupSuspendDominance(resumeFn);

        // Clear state-machine state.
        smStateStruct_ = nullptr;
        smSelf_ = nullptr;
        smLocalFields_.clear();
        smAllocaToField_.clear();
        asyncResumeFn_ = nullptr;
        asyncResultTy_ = nullptr;
        asyncResultSemaType_ = nullptr;
        asyncPatternAResultDisposer_ = nullptr;
    }
}


// §30.7: emit an async iterator (declared `async`, contains `yield`, returns
// IAsyncEnumerable<T> / IAsyncEnumerator<T>). This is the iterator state machine
// (§29.3) and the async state machine (§30.1) fused: the body both YIELDs values
// and AWAITs tasks between them. The driver is an IAsyncEnumerator<T> whose
// MoveNextAsync returns a Task<bool> — each advance drives the body to the next
// `yield return` (Task<bool> = true) or to exhaustion (false), suspending on any
// `await` encountered along the way.
//
// Layout reuses the kind-agnostic frame with FOUR trailing fields (the iterator's
// `current_val` + the three async slots):
//   { ptr vtable, i32 state, captures..., locals...,
//     T current_val, ptr perAdvanceTask, ptr pendingTask, ptr spill }
// The frame persists for the whole iteration; MoveNextAsync re-allocates the
// per-advance Task<bool> each call. Dispose frees the frame (and any spill area).
void Emitter::emitAsyncIteratorMethod(sema::MethodSymbol* ms, llvm::Function* fn,
                                      const CallableInfo& ci) {
    if (!ci.stmts) return;
    // fix #6837/#6838 (§9.4, §30.1, v0.340): the Resume/MoveNext bodies of an
    // async/iterator member on an enum (or an extension over one) are emitted
    // here, not in emitFunctionBody, so `this` needs the same CG30 enum-receiver
    // wiring (enumTypeOf): without it `int(this)` read an unsigned-backed
    // value as signed and `case this` arms could not resolve.
    const sema::TypeSymbol* savedEnumRecv_ = currentEnumMethod_;
    if (!symbol_queries::isStaticMethod(ms)) {
        if (ms->parent && ms->parent->kind == ast::TypeDeclKind::Enum) {
            currentEnumMethod_ = ms->parent;
        } else if (isExtensionMethod(ms) && ms->extensionDecl &&
                   ms->extensionDecl->targetType) {
            if (auto* ert = ctx_.resolvedType(*ms->extensionDecl->targetType))
                if (ert->declaration &&
                    ert->declaration->kind == ast::TypeDeclKind::Enum)
                    currentEnumMethod_ = ert->declaration;
        }
    }
    auto restoreEnumRecv_ = llvm::make_scope_exit(
        [&] { currentEnumMethod_ = savedEnumRecv_; });
    // fix #2895 (§29.3 / §30.1 / §30.7, v0.240): retract the entire
    // suspend/resume frame on every exit from this emitter (the partial
    // clear at ~2767 happens BEFORE the Dispose body and is defensive; this
    // guard handles the leak that survived into the next function compiled
    // into the module). Spans MoveNextAsync AND the Dispose body — the
    // Dispose body re-publishes the members it reads just-in-time.
    StateMachineFrameScope smFrameScope(*this);
    // fix #3507 (§27.5 / §28.9 / §30.7 / §31.2, v0.286): the async-ITERATOR
    // spelling of the save/restore #3500 added to the sync iterator. emitAsyncIteratorMethod
    // is reached mid-emission of an OUTER body by instantiateGenericSpecialization
    // (LlvmBackend_Calls2.cpp ~L12266) and would otherwise leave the §27.5
    // closure/capture-cell eligibility sets poisoned for whatever the outer
    // body lowered next. CaptureReclaimSetScope covers all four tokens the new
    // pre-scan block below re-establishes (closureReleaseEligible, boxCapture,
    // cellFreeEligible, plus the three sibling sets). // per §27.5, §28.9
    CaptureReclaimSetScope captureReclaimScope(*this);
    // fix #3697 / fix #3705 (§28.9 / §28.11 / §30.7, v0.286): the save/restore
    // half of the borrowing-collection reclaim re-establishment the resume
    // preamble below adds — LANE_RULES §8's "a clear() on per-lowering state and
    // a save/restore around nested emission are two halves of ONE contract".
    // Same reason `CaptureReclaimSetScope` is on the line above: this emitter is
    // reached mid-emission of an OUTER body by `instantiateGenericSpecialization`
    // (LlvmBackend_Calls2.cpp ~L12345/L12371), whose `SmFrameSaveScope` does NOT
    // cover these six sets or their five function tokens, so without this the
    // outer body would resume lowering with every `borrowing*/dict*/grouping/
    // set-literal/dict-literal` reclaim keyed to THIS iterator's resumeFn and
    // would silently skip its own — a leak, in the direction #3697 exists to
    // close.
    //
    // fix #3705 HOISTED the struct itself into LlvmBackend_impl.hpp beside
    // `CaptureReclaimSetScope`: #3697 declared it function-local "because it
    // guards exactly one call site", and it now guards three — the two sibling
    // emitters were missing the identical half (measured: `emitIteratorMethod`
    // 24000 B / 400, `emitAsyncMethod` 24000 B / 400). Not one byte of the
    // 11-item member list changed in the move. // per §28.9, §28.11
    BorrowingReclaimSetScope borrowingReclaimScope(*this);
    // fix #3699 (§15.3 / §29.7 / §30.7, v0.286): the same half for the §15.3
    // (#747) move-only inline-array TRANSFER set, whose re-establishment for
    // `resumeFn` this commit adds in the resume preamble below.
    MoveOnlyArrayTransferScope moveOnlyArrayScope(*this);
    smKind_ = SuspendKind::AsyncYield;

    // §29.6 / §30.7 (#554): check for FORBIDDEN suspend positions in this async
    // iterator body. The allowed positions are (§29.6 / §30.9):
    //   • `yield` or `await` in a try body with ONLY a finally (no catch arms).
    //   • `await` in a catch arm body (§30.9 plain-async rules apply).
    // The forbidden positions (yield in try-with-catch, yield in catch arm body,
    // yield in finally, await in catch guard) are rejected with a clean diagnostic.
    // NOTE: `await` in a finally is now also forbidden (§30.7 v0.137); that check
    // follows immediately below.
    if (suspendInTryPosition(*ci.stmts)) {
        ctx_.diagnostics().report(
            Severity::Error,
            ms->decl ? ms->decl->span.begin : SourceLocation{},
            "forbidden by §29.6: `yield` inside a try body with catch arms, "
            "`yield` inside a catch arm body, or `yield` inside a finally block "
            "in an async iterator (`yield` in a try body with only a finally is "
            "allowed; `await` in a try body or catch arm body is allowed per §30.9; "
            "`await` in a finally is forbidden per §30.7 v0.137)");
        emitAsyncStub(ms, fn, ci);
        return;
    }
    // §30.7 v0.137 (#655): `await` inside a `finally` block in an async iterator
    // is forbidden.  The Dispose path (§29.7) runs synchronously when a consumer
    // abandons iteration early — there is no async driver at that point, so a
    // suspension inside a `finally` would have nowhere to resume; the continuation
    // would be silently discarded.  Remedy: hoist the `await` before the `try`,
    // or move the asynchronous cleanup into the type's `Dispose` path.
    // (An ordinary async method may await in its `finally`; §30.9 is unaffected —
    // this check is only called from emitAsyncIteratorMethod, not emitAsyncMethod.)
    if (awaitInFinallyPosition(*ci.stmts)) {
        ctx_.diagnostics().report(
            Severity::Error,
            ms->decl ? ms->decl->span.begin : SourceLocation{},
            "forbidden by §30.7 v0.137 (#655): `await` inside a `finally` block "
            "in an async iterator — the iterator's `finally` blocks run "
            "synchronously inside `Dispose` (§29.7) when a consumer abandons "
            "iteration early; there is no async driver at that point, so a "
            "suspension would be silently discarded. "
            "Remedy: hoist the `await` before the `try`, or move async cleanup "
            "into the type's `Dispose` path");
        emitAsyncStub(ms, fn, ci);
        return;
    }
    // §30.9: also reject the plain-async deferred position — await in a catch
    // guard — in the async iterator body, using the same check as emitAsyncMethod.
    if (awaitInDeferredTryPosition(*ci.stmts)) {
        ctx_.diagnostics().report(
            Severity::Error,
            ms->decl ? ms->decl->span.begin : SourceLocation{},
            "not yet implemented: `await` inside a catch GUARD (`catch ... when "
            "await ...`) inside an async iterator — the guard runs during catch "
            "dispatch before the handler scope exists (§30.9)");
        emitAsyncStub(ms, fn, ci);
        return;
    }

    // Element type T from the return type's first generic arg
    // (IAsyncEnumerable<T> / IAsyncEnumerator<T>).
    llvm::Type* elemTy = i32();
    const sema::TypeRef* elemSemaTy = nullptr;  // #1102B
    // #1349: detect IOwningAsyncEnumerable<T> so TakeCurrent gets the IOE guard.
    bool isOwningIter = false;
    if (ci.returnType) {
        auto* retRef = ctx_.resolvedType(*ci.returnType);
        if (retRef && !retRef->genericArgs.empty() && retRef->genericArgs[0]) {
            elemSemaTy = retRef->genericArgs[0];
            // fix #3537 (§4.7 / §30.7, v0.283): the §30.7 twin of the §29.3
            // substitution in `emitIteratorMethod` — see that site for the full
            // derivation. An `IAsyncEnumerable<()>` reached this frame's
            // `current_val` trailing field as LLVM `void` and SIGILL'd on the
            // declaration alone, exactly as the synchronous form did.
            elemTy = unitStorageTy(lowerTypeRef(elemSemaTy));
        }
        if (retRef) {
            std::string_view rn;
            if (retRef->astNode && retRef->astNode->name &&
                !retRef->astNode->name->parts.empty())
                rn = retRef->headName();
            else if (!retRef->importedName.empty())
                rn = retRef->importedName;
            // §29.1 v0.236 / #2591: recognize BOTH owning async iterator heads.
            // IOwningAsyncEnumerable<T> is the spec-sanctioned iterator return
            // (§30.7); IOwningAsyncEnumerator<T> is the enumerator-direct return
            // form (the owning sibling of the IAsyncEnumerator<T>-direct form
            // fixed under #759), reached via `await using var en := Gen();`
            // where Gen's declared return type is IOwningAsyncEnumerator<T>.
            // Pre-#2591 this head fell through here, so the codegen treated the
            // frame as the BORROWING form: Current was non-destructive and the
            // Dispose path never disposed the yielded current_val — an owning
            // iterator that leaked every yielded value. Recognizing it makes
            // TakeCurrent (vtable slot 3), the disposeYieldedVal pass in
            // emitFreeAndReturn, and the owned-local scan below all apply, so
            // the frame implements the §29.1 owning contract (an advanced-but-
            // untaken value is disposed by Dispose).
            isOwningIter = (rn == "IOwningAsyncEnumerable" ||
                            rn == "IOwningAsyncEnumerator");
        }
    }
    // fix #4092 (§29.2 / §30.7, v0.294): the BORROWING async-iterator form
    // (IAsyncEnumerable<T> / IAsyncEnumerator<T>) with a CLASS-TYPED element.
    // Per §29.2 the enumerator owns the most-recently-yielded class value
    // (when it was produced by `new C(...)`); the consumer's iteration
    // variable is a §29.2 BORROW — the compiler refuses `x.Dispose()` against
    // it — so the iterator is the sole party that can discharge the value.
    // Pre-#4092 this arm had no codegen: the `current_val` trailing field
    // survived into Dispose unchanged, leaking every `yield return new C()`
    // on completion (2400 B / 150 allocs in a 50-iter × 3-yield `await for`
    // loop, observed). Mirror the sync iterator's §29 (#1120) machinery —
    // `elemIsOwnedClass` + a `current_val_owned` flag in the frame, with the
    // YieldStmt's advance-dispose, the exhaustion dispose, and the iterator's
    // Dispose all consulting the flag. Mutually exclusive with `isOwningIter`
    // by construction (the owning form already has a single unconditional
    // disposes via #2591's `disposeYieldedVal`; the borrow form needs the
    // owned-flag gate because a `yield return <local>` is itself a borrow and
    // must NOT be released here). Only fires on pointer element types so an
    // unspecialized generic template (T unresolved → i32 placeholder) elides
    // cleanly, matching the existing `isOwningIter && elemTy->isPointerTy()`
    // gate at TakeCurrent (§29.1) and the sync #1120 `... isPointerTy()` gate.
    bool elemIsOwnedClass = false;
    if (!isOwningIter && elemSemaTy &&
        elemSemaTy->kind == sema::TypeRef::Kind::Named &&
        elemSemaTy->declaration != nullptr &&
        (elemSemaTy->declaration->kind == ast::TypeDeclKind::Class ||
         elemSemaTy->declaration->kind == ast::TypeDeclKind::Interface)) {
        elemIsOwnedClass = true;
    }
    // The per-advance MoveNextAsync result is Task<bool>; the await-result type
    // the Resume completes is bool (i1). asyncResultTy_ sizes bz_task_complete.
    asyncResultTy_ = i1();

    // Frame: locals + [ T current_val, i8 current_val_owned, ptr perAdvanceTask,
    //                   ptr pendingTask, ptr spill, ptr token ].
    // §30.7 (v0.228, #1525): TOKEN_FIELD is the CancellationToken cell captured
    // by GetAsyncEnumerator(token) — null (CancellationToken.None) by default
    // (calloc-zeroed at construction), never cancels until GetAsyncEnumerator
    // stores a real token.
    // fix #4092 (§29.2 / §30.7, v0.294): the `current_val_owned` i8 flag mirrors
    // the sync iterator's §29 (#1120) discipline — 1 if the iterator owns the
    // current_val (it was produced by `new C(...)`), 0 if it is a borrow (a
    // `yield return <local>` re-borrow where the local's existing disposal
    // handles release). Inserted between `current_val` and `perAdvanceTask` so
    // the existing PER_ADVANCE_TASK/PENDING_TASK/SPILL/TOKEN offsets all shift
    // by +1 and the constant arithmetic below stays correct. The flag is
    // ALWAYS reserved in the layout (mirroring the sync iterator's `{elemTy,
    // i8(), ptrTy()}` triplet) — only the BORROWING class-element codegen
    // reads/writes it, but the slot is allocated to keep the frame shape
    // uniform across owning, borrowing-class, and value-typed iterators.
    StateMachineFrame frame = buildStateMachineFrame(
        ms, *ci.stmts, {elemTy, i8(), ptrTy(), ptrTy(), ptrTy(), ptrTy()},
        std::string("asynciter.") + std::string(ms->name));
    auto* stateStructTy = frame.structTy;
    const unsigned VTABLE_FIELD = frame.vtableField;
    const unsigned STATE_FIELD = frame.stateField;
    const unsigned CURRENT_VAL_FIELD = frame.currentValField;       // first trailing
    const unsigned CURRENT_VAL_OWNED_FIELD = frame.currentValField + 1;  // fix #4092
    const unsigned PER_ADVANCE_TASK_FIELD = frame.currentValField + 2;
    const unsigned PENDING_TASK_FIELD = frame.currentValField + 3;
    const unsigned SPILL_PTR_FIELD = frame.currentValField + 4;
    const unsigned TOKEN_FIELD = frame.currentValField + 5;
    // The Resume completes the per-advance task; reuse asyncOuterTaskField_ for it.
    asyncOuterTaskField_ = PER_ADVANCE_TASK_FIELD;
    asyncPendingTaskField_ = PENDING_TASK_FIELD;
    asyncSpillPtrField_ = SPILL_PTR_FIELD;

    bool isInstance = !symbol_queries::isStaticMethod(ms);
    // fix #3536: qualify with the owning class — see the identical rationale
    // at the sync-iterator mint (LlvmBackend_Iterators.cpp, `emitIteratorMethod`).
    std::string prefix = std::string("bz$asynciter$") +
                         [this, ms]() -> std::string {
                             // fix #3639: see LlvmBackend_Iterators.cpp
                             // `emitIteratorMethod`'s identical lambda for the
                             // full rationale. Body MUST stay identical at
                             // all three emit sites — keep in lock-step with
                             // emitIteratorMethod / emitAsyncMethod.
                             if (isExtensionMethod(ms)) {
                                 const ast::ExtensionDecl* ed = ms->extensionDecl;
                                 if (ed && ed->targetType) {
                                     if (const sema::TypeRef* rt = ctx_.resolvedType(*ed->targetType);
                                         rt && rt->declaration)
                                         return type_identity::mangledTypeName(rt->declaration);
                                     if (ed->targetType->name && !ed->targetType->name->parts.empty())
                                         return std::string(ed->targetType->name->parts.back());
                                 }
                                 return "";
                             }
                             return type_identity::mangledTypeName(ms->parent);
                         }() +
                         "$" + std::string(ms->name) + "$";

    // §29.7 (#2574): the LOCAL counterpart of the async iterator's owned-
    // parameter scan. Restricted to IOwningAsyncEnumerable iterators — a bare-
    // identifier `yield return L;` only transfers a local in the owning form
    // (#1863); for an IAsyncEnumerable<owned T> iterator the bare-identifier
    // yield is a borrow and the local's disposal is bounded by sema's never-
    // discharged auto-drop or unwind (no Abandoned-state-keyed gap analogous
    // to the bug). The scan counts BOTH yields AND awaits (async suspend
    // states) so the (establishedAtState, transferredAtState) window matches
    // the runtime smNextSuspendState_ numbering. On any non-linear shape the
    // scan returns ok=false and the legacy bounded-leak path keeps working.
    struct AsyncLocalKeyedDisposal {
        unsigned establishedAtState = 0;
        unsigned transferredAtState = 0;   // 0 = not transferred (legacy fallback)
        unsigned frameField = 0;
    };
    std::unordered_map<const ast::LocalDecl*, AsyncLocalKeyedDisposal>
        asyncOwnedLocalDisposals;
    if (isOwningIter) {
        bool lscanOk = true;
        unsigned lscanState = 0;
        std::unordered_map<const ast::LocalDecl*,
            std::pair<unsigned, unsigned>> lscanOut;
        collectAsyncSuspendStatesForOwnedLocals(
            ctx_, *ci.stmts, lscanState, lscanOut, lscanOk);
        if (lscanOk && !lscanOut.empty()) {
            bool allTransferred = true;
            for (auto& [ld, pr] : lscanOut) {
                if (pr.second == 0) {
                    allTransferred = false;
                    break;
                }
                if (!unwindOwnedLocalClass(ld)) {
                    allTransferred = false;
                    break;
                }
            }
            if (allTransferred) {
                asyncOwnedLocalDisposals.clear();
                for (auto& [ld, pr] : lscanOut) {
                    AsyncLocalKeyedDisposal info;
                    info.establishedAtState = pr.first;
                    info.transferredAtState = pr.second;
                    auto fit = frame.localFields.find(ld);
                    if (fit != frame.localFields.end())
                        info.frameField = fit->second;
                    asyncOwnedLocalDisposals[ld] = info;
                }
            }
        }
    }

    // --- MoveNextAsync(ptr self) -> ptr (Task<bool>) ---
    auto* moveNextTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
    auto* moveNextFn = llvm::Function::Create(
        moveNextTy, llvm::Function::InternalLinkage,
        prefix + "MoveNextAsync", module_.get());

    // --- get$Current(ptr self) -> T ---
    auto* currentTy = llvm::FunctionType::get(elemTy, {ptrTy()}, false);
    auto* currentFn = llvm::Function::Create(
        currentTy, llvm::Function::InternalLinkage,
        prefix + "Current", module_.get());

    // --- Resume(ptr completedTask, ptr frame) -> void --- (bz_task_then ABI) ---
    auto* resumeTy = llvm::FunctionType::get(
        llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}, false);
    auto* resumeFn = llvm::Function::Create(
        resumeTy, llvm::Function::InternalLinkage, prefix + "Resume",
        module_.get());
    asyncResumeFn_ = resumeFn;

    // --- Dispose(ptr self) -> void ---
    // §29.7 (#623): Declare now so the vtable can reference it; real body is
    // emitted after Resume emission (once smIterCleanupAtState_ is populated).
    auto* disposeFn = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_), {ptrTy()}, false),
        llvm::Function::InternalLinkage, prefix + "Dispose", module_.get());

    // --- GetAsyncEnumerator(ptr self, ptr token) -> ptr (vtable slot 4) ---
    // fix #1268 / §29.3 + §30.7: `IAsyncEnumerable<T>` is RE-ITERABLE — "each
    // call to GetAsyncEnumerator() runs the body again from the start" (§29.3),
    // and §29.11 "Each GetEnumerator() call produces an independent enumerator".
    // The async iterator previously had no such slot: the value the factory
    // returns WAS treated as the enumerator, so a second `await for` over the
    // same bound source drove — and the first loop's exit had already Disposed
    // and freed — the very same frame (ASan: heap-use-after-free in the
    // consumer's Resume). This is the async twin of the sync fix #943
    // (LlvmBackend_Iterators.cpp), and the slot is emitted with the same
    // semantics: a fresh calloc byte-copy of the frame with the state reset to
    // the start, so N `await for` loops replay the body N times.
    //
    // §30.7 (v0.228, #1525): "the enumerator returned by the generated
    // GetAsyncEnumerator(token) captures the token" — the interface signature
    // is `GetAsyncEnumerator(token: CancellationToken := CancellationToken.None):
    // owned IAsyncEnumerator<T>`, so the slot now takes a second ptr argument (the
    // CancellationToken cell; null = None) and stores it into the returned
    // enumerator's TOKEN_FIELD.
    auto* getAsyncEnumFn = llvm::Function::Create(
        llvm::FunctionType::get(ptrTy(), {ptrTy(), ptrTy()}, false),
        llvm::Function::InternalLinkage, prefix + "GetAsyncEnumerator",
        module_.get());

    // --- Vtable: [0]=self, [1]=Dispose, [2]=MoveNextAsync, [3]=Current,
    //             [4]=GetAsyncEnumerator (#1268, §29.11) ---
    const unsigned VT_SIZE = 5;
    std::vector<llvm::Constant*> vtElems(
        VT_SIZE, llvm::ConstantPointerNull::get(ptrTy()));
    auto* vtGVType = llvm::ArrayType::get(ptrTy(), VT_SIZE);
    auto* vtGV = new llvm::GlobalVariable(
        *module_, vtGVType, true, llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(vtGVType, vtElems), prefix + "vtable");
    vtElems[0] = llvm::ConstantExpr::getPointerCast(vtGV, ptrTy());
    vtElems[1] = disposeFn;
    vtElems[2] = moveNextFn;
    vtElems[3] = currentFn;
    vtElems[4] = getAsyncEnumFn;
    vtGV->setInitializer(llvm::ConstantArray::get(vtGVType, vtElems));

    // --- GetAsyncEnumerator body (vtable slot 4, #1268; owned-param CLAIM
    // mechanism fix #2356) ---
    // §29.3 (v0.234): "`IAsyncEnumerable<T>` (re-iterable)" — the same defining
    // clause as the sync form, "re-iterable: each call to `GetEnumerator()` runs
    // the body again from the start" — with NO carve-out for an owned parameter;
    // "`owned` parameters remain admitted (§29.8)" merely says the parameter
    // kind does not disqualify the method from being an iterator at all (unlike
    // `ref`/`out`, forbidden by the same sentence's neighbor), not that it
    // waives re-iterability. §29.11: "Each `GetEnumerator()` call produces an
    // independent enumerator." §30.7's own interface block types the method
    // `GetAsyncEnumerator(...): owned IAsyncEnumerator<T>` — an `owned`-returning
    // method mints a fresh, caller-owned value per call (§29.1: "the caller
    // takes ownership of the enumerator and must dispose it"); handing back
    // `self` — an object the ENUMERABLE's own binder still owns too — breaks
    // that contract regardless of the disposal bookkeeping around it. Returning
    // `self` unconditionally (the pre-#2356 shape) is therefore read as spec-
    // NON-compliant, not merely leaky: issue #2356's own double-free was the
    // symptom, not the defect (two bindings validly OWNING the SAME object, per
    // §28's "every heap object is disposed exactly once").
    //
    // Fix: GetAsyncEnumerator ALWAYS hands back a genuine independent clone
    // (byte-copy + state reset — the SAME machinery already used below for the
    // no-owned-param case). For the affine `owned` parameter specifically (it
    // cannot be duplicated — no implicit Clone()), the FIRST call CLAIMS every
    // owned-param capture: the clone's byte-copy takes the (still-live) pointer,
    // and `self`'s own copy is nulled — so `self`'s later Dispose
    // (emitFreeAndReturn's existing null-guarded sweep, unchanged) becomes a
    // no-op for it, exactly the same null-guard the moved-from case already
    // relies on. `self`'s state becomes the sentinel `-3` (unused elsewhere in
    // this state space — Dispose's own state switch (below) only recognizes
    // non-negative suspension states and treats anything else, `-1` for
    // "completed" included, as "no pending cleanup, just free"), so a SECOND
    // GetAsyncEnumerator call sees the claim and raises a loud
    // `InvalidOperationException` rather than silently handing out a second
    // alias of the same affine resource — the same "claim once, IOE on repeat"
    // shape as the sync iterator's #973a/#2154 GetEnumerator claim
    // (LlvmBackend_Iterators.cpp), simplified: EVERY owned param is claimed
    // uniformly by the first call (no attempt to distinguish a param the body
    // never moves out from one it does — that finer-grained sharing the sync
    // path allows for a never-consumed capture is intentionally NOT replicated
    // here, tracked as a follow-up, #2377, for whoever revisits this for
    // throughput; claim-once is conservative but sound for every shape).
    // `await for`'s desugaring (lowerAwaitFor) already drives exclusively
    // through the RETURNED enumerator pointer (never `self` directly), so it
    // needs no change beyond the pending-exception check this fix adds at both
    // call sites (here callers must, since this is now the first vtable-slot-4
    // path that can throw).
    bool hasOwnedParamCapture = false;
    for (sema::Symbol* psym : ms->params) {
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(psym);
        if (ps && ps->modifier == "owned") { hasOwnedParamCapture = true; break; }
    }
    {
        auto* geEntry =
            llvm::BasicBlock::Create(llvm_, "entry", getAsyncEnumFn);
        llvm::IRBuilder<> gb(geEntry);
        llvm::Value* geSelf = getAsyncEnumFn->getArg(0);
        llvm::Value* geToken = getAsyncEnumFn->getArg(1);
        llvm::Value* sourceStateField =
            gb.CreateStructGEP(stateStructTy, geSelf, STATE_FIELD);
        auto* cloneBB = geEntry;
        if (hasOwnedParamCapture) {
            auto* claimedBB =
                llvm::BasicBlock::Create(llvm_, "gae.claimed", getAsyncEnumFn);
            cloneBB = llvm::BasicBlock::Create(llvm_, "gae.claim", getAsyncEnumFn);
            llvm::Value* priorState =
                gb.CreateLoad(i32(), sourceStateField, "gae.priorstate");
            gb.CreateCondBr(
                gb.CreateICmpEQ(priorState, gb.getInt32(-3), "gae.isclaimed"),
                claimedBB, cloneBB);

            // Already claimed by an earlier GetAsyncEnumerator call: raise
            // InvalidOperationException synchronously (this method is NOT
            // itself async — a plain `owned IAsyncEnumerator<T>`-returning
            // call — so the pending-exception protocol, not a faulted Task,
            // is the right channel; mirrors the sync claim block's IOE, and
            // the #1349 TakeCurrent IOE emission a few functions below).
            // NOTE: this block builds `getAsyncEnumFn` through its OWN local
            // `gb` IRBuilder, not the shared `builder_` — `emitExcSlot()`
            // (like most Emitter helpers) emits through `builder_` and would
            // insert the bz_exc_addr() call into whatever function/block
            // `builder_` currently points at (a DIFFERENT function's IR —
            // "referring to an instruction in another function", caught by
            // the verifier). Declare and call bz_exc_addr directly through
            // `gb` instead, exactly mirroring the sync iterator's GetEnumerator
            // claim block (LlvmBackend_Iterators.cpp) and the #1349 TakeCurrent
            // IOE emission (both of which build their own vtable function
            // bodies the same self-contained way).
            gb.SetInsertPoint(claimedBB);
            llvm::Value* excObj = gb.CreateCall(
                callocFn(),
                {gb.getInt64(1), gb.getInt64((int64_t)kExcObjSize)},
                "gae.excobj");
            auto vit = builtinVtable_.find("InvalidOperationException");
            if (vit != builtinVtable_.end())
                gb.CreateStore(vit->second, excObj);
            auto* excAddrTy = llvm::FunctionType::get(ptrTy(), {}, false);
            auto* excAddrFnGE =
                module_->getOrInsertFunction("bz_exc_addr", excAddrTy)
                    .getCallee();
            llvm::Value* excSlotGE =
                gb.CreateCall(excAddrTy, excAddrFnGE, {}, "gae.excslot");
            gb.CreateStore(excObj, excSlotGE);
            gb.CreateRet(llvm::ConstantPointerNull::get(ptrTy()));
            gb.SetInsertPoint(cloneBB);
        }

        uint64_t stSz =
            module_->getDataLayout().getTypeAllocSize(stateStructTy);
        auto* callocFnGE = runtime_.declare("calloc", ptrTy(), {i64(), i64()});
        llvm::Value* clone = gb.CreateCall(
            callocFnGE, {gb.getInt64(1), gb.getInt64((int64_t)stSz)},
            "asynciter.clone");
        auto* memcpyFnGE =
            runtime_.declare("memcpy", ptrTy(), {ptrTy(), ptrTy(), i64()});
        gb.CreateCall(memcpyFnGE,
                      {clone, geSelf, gb.getInt64((int64_t)stSz)});
        // Reset to the start: state 0, no yielded value, no in-flight
        // per-advance / pending task, and no spill area (the clone lazily
        // allocates its own on first resume — copying the source's pointer
        // would make two frames free() the same region).
        gb.CreateStore(gb.getInt32(0),
            gb.CreateStructGEP(stateStructTy, clone, STATE_FIELD));
        gb.CreateStore(llvm::Constant::getNullValue(elemTy),
            gb.CreateStructGEP(stateStructTy, clone, CURRENT_VAL_FIELD));
        // fix #4092 / §29.2 / §30.7 (v0.294): the byte-copy above copied a
        // possibly-1 `current_val_owned` from the source (a partially-consumed
        // source's last yield left it set). Null current_val on the line above,
        // but a stale 1 in this slot would make a fresh iteration's own
        // dispose branch fire against the freshly-yielded value on the WRONG
        // cycle (the bit would be consulted BEFORE the first yield store
        // resets it via #1120's pattern). Defensive clear to 0 — the only
        // writes happen in the YieldStmt handler / `disposeCurrentValOnExhaust`/
        // the iter's Dispose below, all of which also reset to 0 after dispose,
        // so this clone-side zeroing is purely a defense for the
        // first-MoveNext-of-a-fresh-clone path.
        if (elemIsOwnedClass) {
            gb.CreateStore(builder_.getInt8(0),
                gb.CreateStructGEP(stateStructTy, clone,
                                   CURRENT_VAL_OWNED_FIELD));
        }
        gb.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
            gb.CreateStructGEP(stateStructTy, clone,
                               PER_ADVANCE_TASK_FIELD));
        gb.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
            gb.CreateStructGEP(stateStructTy, clone, PENDING_TASK_FIELD));
        gb.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
            gb.CreateStructGEP(stateStructTy, clone, SPILL_PTR_FIELD));
        // §30.7 (#1525): the clone captures the CALLER's token — NOT the
        // source's (the source's own TOKEN_FIELD is whatever was stored the
        // last time GetAsyncEnumerator was called on it, normally still null
        // since the constructing call `Gen()` never sets it).
        gb.CreateStore(geToken,
            gb.CreateStructGEP(stateStructTy, clone, TOKEN_FIELD));
        gb.CreateStore(vtGV,
            gb.CreateStructGEP(stateStructTy, clone, VTABLE_FIELD));
        if (hasOwnedParamCapture) {
            // Transfer: the clone's byte-copy above already took a live
            // pointer for every owned-param capture; null `self`'s own copies
            // so `self`'s later Dispose (emitFreeAndReturn's null-guarded
            // sweep, unchanged) is a no-op for them, and mark `self` claimed
            // so a repeat call raises IOE above instead of aliasing the clone.
            for (std::size_t i = 0; i < frame.captures.size(); ++i) {
                auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                    frame.captures[i].first);
                if (!ps || ps->modifier != "owned") continue;
                unsigned fieldIdx = frame.captureStart + (unsigned)i;
                gb.CreateStore(
                    llvm::Constant::getNullValue(frame.captures[i].second),
                    gb.CreateStructGEP(stateStructTy, geSelf, fieldIdx));
            }
            gb.CreateStore(gb.getInt32(-3), sourceStateField);
        }
        // fix #2609 / §27.5 / §28.9 (v0.236), retain 2-of-2 (the CLONE):
        // the memcpy above ALIASED every closure-cell pointer into the clone,
        // and — unlike the sync iterator, which emits a SEPARATE clone vtable
        // whose Dispose runs with releaseClosures=false — the async iterator has
        // ONE vtable, so the clone's Dispose is the very same function as the
        // source's and will run the release loop too. Give the clone its own +1
        // here so each frame releases exactly the reference it holds; without
        // this, one `await for` (clone Dispose + source Dispose) would release
        // the same cell twice — a double-free/UAF, strictly worse than the leak
        // being fixed. Emitted through `gb` (this vtable body's OWN builder),
        // never `builder_`, which points at a different function (the same
        // cross-function-reference hazard the IOE block above documents);
        // a runtime declaration only touches the module, so it is safe here.
        {
            auto* retainFnGE = runtime_.declare("bz_closure_retain",
                                                llvm::Type::getVoidTy(llvm_), {ptrTy()});
            for (std::size_t i = 0; i < frame.captures.size(); ++i) {
                auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                    frame.captures[i].first);
                if (!ps) continue;                   // 'this' capture — skip
                sema::TypeRef* pt = paramTypeOf(ps);
                if (!pt || pt->kind != sema::TypeRef::Kind::Function) continue;
                unsigned fieldIdx = frame.captureStart + (unsigned)i;
                llvm::Value* fptr =
                    gb.CreateStructGEP(stateStructTy, clone, fieldIdx);
                llvm::Value* cl = gb.CreateLoad(ptrTy(), fptr, "gae.clcap");
                gb.CreateCall(retainFnGE, {cl});     // null-safe
            }
            // fix #7798 (§28.9 / §29.4 / §30.7, v0.350): the string twin, for
            // the same one-vtable reason — the clone's Dispose releases each
            // string capture, so the clone takes its own +1
            // on the pointer the memcpy aliased. bz_string_retain is null-safe.
            auto* strRetainFnGE = runtime_.declare("bz_string_retain",
                                                   llvm::Type::getVoidTy(llvm_), {ptrTy()});
            for (std::size_t i = 0; i < frame.captures.size(); ++i) {
                if (!isIteratorFrameStringPinCapture(
                        ms, frame.captures[i].first,
                        frame.captures[i].second))
                    continue;
                unsigned fieldIdx = frame.captureStart + (unsigned)i;
                llvm::Value* fptr =
                    gb.CreateStructGEP(stateStructTy, clone, fieldIdx);
                gb.CreateCall(strRetainFnGE,
                              {gb.CreateLoad(ptrTy(), fptr, "gae.strcap")});
            }
        }
        gb.CreateRet(clone);
    }

    // --- Construction entry (= the original method): calloc + fill frame ---
    {
        currentFn_ = fn;
        currentThis_ = nullptr;
        locals_.clear(); paramSlots_.clear(); refParams_.clear();
        disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
        propagateBB_ = nullptr; unwindTarget_ = nullptr;
        currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0;
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
        builder_.SetInsertPoint(entry);
        bindParameters(fn, isInstance, &ms->params);

        uint64_t stSz = module_->getDataLayout().getTypeAllocSize(stateStructTy);
        auto* callocFn2 = runtime_.declare("calloc", ptrTy(), {i64(), i64()});
        llvm::Value* st = builder_.CreateCall(
            callocFn2, {builder_.getInt64(1), builder_.getInt64(stSz)},
            "asynciter.frame");
        llvm::Value* vtField =
            builder_.CreateStructGEP(stateStructTy, st, VTABLE_FIELD);
        builder_.CreateStore(vtGV, vtField);
        llvm::Value* stateField =
            builder_.CreateStructGEP(stateStructTy, st, STATE_FIELD);
        builder_.CreateStore(builder_.getInt32(0), stateField);
        emitFrameCaptureStores(frame, st);
        // fix #2609 / §27.5 / §28.9 (v0.236), retain 1-of-2 (the SOURCE frame):
        // the async sibling of the sync iterator's capture-store retain (#1864,
        // LlvmBackend_Iterators.cpp). A function-typed (`func`) parameter stored
        // into the frame is a BORROW the frame must be able to invoke across
        // every MoveNextAsync, i.e. it must outlive the producing call — so the
        // frame takes its OWN +1 on the closure cell here, and the Dispose tail
        // (emitFreeAndReturn's release loop) drops exactly that +1. Without the
        // retain, releasing at Dispose would drop a reference the frame never
        // owned (a UAF), which is why the call-site ARGUMENT-PASS release in
        // lowerCall was previously scoped to sync-iterator callees only.
        // bz_closure_retain is null-safe.
        for (std::size_t ci = 0; ci < frame.captures.size(); ++ci) {
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                frame.captures[ci].first);
            if (!ps) continue;                       // 'this' capture — skip
            sema::TypeRef* pt = paramTypeOf(ps);
            if (!pt || pt->kind != sema::TypeRef::Kind::Function) continue;
            unsigned fieldIdx = frame.captureStart + (unsigned)ci;
            llvm::Value* fptr =
                builder_.CreateStructGEP(stateStructTy, st, fieldIdx);
            llvm::Value* cl =
                builder_.CreateLoad(ptrTy(), fptr, "asynciter.clcap");
            refs_->emitClosureRetain(cl);
        }
        // fix #7798 (§28.9 / §29.4 / §30.7, v0.350): the string twin of the
        // closure retain above (the sync iterator's construction retain,
        // LlvmBackend_Iterators.cpp): every MoveNextAsync reads a plain
        // `string` parameter (or an `extension string` receiver) after the
        // caller may have released its argument, so
        // the SOURCE frame takes its own +1, dropped by its Dispose tail.
        for (std::size_t ci = 0; ci < frame.captures.size(); ++ci) {
            if (!isIteratorFrameStringPinCapture(
                    ms, frame.captures[ci].first,
                    frame.captures[ci].second))
                continue;
            unsigned fieldIdx = frame.captureStart + (unsigned)ci;
            llvm::Value* fptr =
                builder_.CreateStructGEP(stateStructTy, st, fieldIdx);
            refs_->emitStringRetain(
                builder_.CreateLoad(ptrTy(), fptr, "asynciter.strcap"));
        }
        builder_.CreateRet(st);
    }

    // --- Current: load current_val from the frame ---
    // For IOwningAsyncEnumerable<T> this implements TakeCurrent() (vtable slot 3):
    // check for null → IOE; on success null slot and return value. §29.1/#1349.
    {
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", currentFn);
        if (isOwningIter && elemTy->isPointerTy()) {
            // #1349 / §29.1 v0.161: TakeCurrent with IOE guard.
            auto* ioeErrBB = llvm::BasicBlock::Create(llvm_, "tc.ioe", currentFn);
            auto* tcOkBB   = llvm::BasicBlock::Create(llvm_, "tc.ok",  currentFn);
            llvm::IRBuilder<> cb(entry);
            llvm::Value* self    = &*currentFn->arg_begin();
            llvm::Value* cvField = cb.CreateStructGEP(stateStructTy, self,
                                                       CURRENT_VAL_FIELD);
            llvm::Value* curVal  = cb.CreateLoad(elemTy, cvField, "tc.cur");
            llvm::Value* isNull  = cb.CreateICmpEQ(
                curVal, llvm::ConstantPointerNull::get(ptrTy()), "tc.isnull");
            cb.CreateCondBr(isNull, ioeErrBB, tcOkBB);

            cb.SetInsertPoint(ioeErrBB);
            auto* callocTy  = llvm::FunctionType::get(ptrTy(), {i64(), i64()}, false);
            auto* callocFnV = module_->getOrInsertFunction("calloc", callocTy)
                                  .getCallee();
            llvm::Value* excObj = cb.CreateCall(
                callocTy, callocFnV,
                {llvm::ConstantInt::get(i64(), 1),
                 // §31.4: the uniform exception block (kExcObjSize) — a
                 // smaller alloc would make the CauseChain@24 / ParamName@32
                 // reads (catch arms, uncaught report) read out of bounds.
                 llvm::ConstantInt::get(i64(), kExcObjSize)},
                "tc.excobj");
            auto vit = builtinVtable_.find("InvalidOperationException");
            if (vit != builtinVtable_.end())
                cb.CreateStore(vit->second, excObj);
            auto* excAddrTy  = llvm::FunctionType::get(ptrTy(), {}, false);
            auto* excAddrFnV = module_->getOrInsertFunction(
                                   "bz_exc_addr", excAddrTy).getCallee();
            llvm::Value* excSlot = cb.CreateCall(excAddrTy, excAddrFnV, {},
                                                 "tc.exc");
            cb.CreateStore(excObj, excSlot);
            cb.CreateRet(llvm::ConstantPointerNull::get(ptrTy()));

            cb.SetInsertPoint(tcOkBB);
            cb.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), cvField);
            cb.CreateRet(curVal);
        } else {
            llvm::IRBuilder<> cb(entry);
            llvm::Value* self    = &*currentFn->arg_begin();
            llvm::Value* cvField = cb.CreateStructGEP(stateStructTy, self,
                                                       CURRENT_VAL_FIELD);
            cb.CreateRet(cb.CreateLoad(elemTy, cvField));
        }
    }

    // --- MoveNextAsync: alloc a fresh per-advance Task<bool>, drive Resume ---
    {
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", moveNextFn);
        llvm::IRBuilder<> mb(entry);
        llvm::Value* self = &*moveNextFn->arg_begin();
        auto* allocFn = runtime_.declare("bz_task_alloc", ptrTy(), {});
        llvm::Value* task = mb.CreateCall(allocFn, {}, "advance.task");
        llvm::Value* taskField =
            mb.CreateStructGEP(stateStructTy, self, PER_ADVANCE_TASK_FIELD);
        mb.CreateStore(task, taskField);
        // Drive the state machine once synchronously (§30.1 synchronous prefix).
        mb.CreateCall(resumeFn,
                      {llvm::ConstantPointerNull::get(ptrTy()), self});
        mb.CreateRet(task);
    }

    // --- Resume: the fused yield/await state machine body ---
    {
        currentFn_ = resumeFn;
        currentThis_ = nullptr;
        locals_.clear(); paramSlots_.clear(); refParams_.clear();
        disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
        // §29.7 (#623): clear the finally-chain tracking for this async iterator.
        finallyBodyStack_.clear();
        smIterCleanupAtState_.clear();     // fix #1567: no stale unified entries
        smIterEnumFrameSlot_.clear();      // §29.7 (#944)
        propagateBB_ = nullptr; unwindTarget_ = nullptr;
        currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0;
        // fix #1896 / #1897 (async-iterator sibling) / §28.3 "Exception-path
        // discharge" / §29.2 / §30.1: same exception-path-discharge gap as the
        // plain-async and sync-iterator state machines — the async-iterator
        // (async + yield / IAsyncEnumerable) resume body never keyed
        // unwindIneligibleFn_ to its resume fn, so registerUnwindOwnedLocal's
        // `currentFn_ == unwindIneligibleFn_` gate never matched and a plain
        // `owned` local hoisted into this state-machine frame was skipped for the
        // `unwindOnly` disposal — leaking when the body threw after a suspend.
        // Mirror the synchronous setup. // per §28.3
        unwindIneligibleFn_ = resumeFn;
        collectUnwindIneligible(*ci.stmts);
        // fix #3699 (§15.3 / §15.1.1 / §28.10 / §29.7 / §30.7, v0.286): the
        // §15.3 (#747) move-only owning inline-array TRANSFER analysis must
        // describe the RESUME fn (where the async-iterator body lowers) too. `registerInlineOwnedArrayDisposal`
        // (LlvmBackend_Setup.cpp) opens with
        //
        //     if (currentFn_ != moveOnlyArrayTransferredFn_) return true;
        //
        // and `moveOnlyArrayTransferredFn_` was assigned in exactly two places
        // (`emitFunctionBody` and the constructor-body setup, both in
        // LlvmBackend_Setup.cpp), both keyed to the ENTRY fn. A state-machine
        // body lowers with `currentFn_ == resumeFn`, so the gate was false for the
        // WHOLE body and §15.1.1's "the array's auto-dispose pass disposes each
        // non-null slot ... For locals, this happens at scope end" never
        // happened in ANY state machine: the elements' DESTRUCTORS never ran.
        // That is an observable semantic defect, not only a leak — measured
        // with a `Cell` whose ctor/dtor bump a static counter, 200 activations
        // of `var a: [2 owned]Cell? := [new Cell(1), new Cell(2)];`, full drain:
        //
        //   plain method (control)   total=600 n=0     clean
        //   sync iterator            total=600 n=400   6400 B / 400 allocs
        //   async method             total=600 n=400   6400 B / 400 allocs
        //   async iterator           total=600 n=400   6400 B / 400 allocs
        //
        // `n=400` is 200 rounds x 2 slots whose destructors never ran.
        //
        // NO NEW PREDICATE (LANE_RULES §6): `collectMoveOnlyArrayTransferred`
        // already computes the whole fact — it was simply never asked about this
        // body. One call clears and re-populates the set over THESE statements;
        // re-pin the token to resumeFn. Re-running the analysis over the SAME body is
        // load-bearing and not merely re-pointing the token: the set is what
        // suppresses disposal for a local whose slots were MOVED OUT, so a
        // re-pointed-but-stale set would double-free a transferred array.
        //
        // ABANDONMENT (§29.7) / THROW. A plain `inlineOwnedArray` Disposal is
        // neither `caughtException` nor `unwindOnly` and is NOT on the §27.5
        // exclusion list in LlvmBackend_Stmts.cpp's yield handler (`closureRelease
        // || boxedCellFree || boxedCellFreeDeferred || inlineOwnedArrayCell` —
        // the NEIGHBOURING `inlineOwnedArrayCell`, which disposes elements
        // THROUGH a capture cell, is excluded; the plain kind is not), so it now
        // enrols in the `smIterCleanupAtState_` snapshot Dispose replays. That
        // comment's own note — "gated on moveOnlyArrayTransferredFn_, a token
        // this commit does not touch, so it is as inert in an iterator body after
        // this change as it was before" — describes the state THIS commit ends:
        // the entry is live for the first time. It runs exactly once for the
        // reason every other entry in that snapshot relies on: Dispose stamps the
        // DISPOSED sentinel (-2) before running the stack, exhaustion parks -1
        // and the throw edge parks -1 (#3531), and neither state has a case in
        // the resume switch. Both edges are probed at 200 activations under
        // ASan/LSan as rows of the regression test, together with the
        // transferred-out shape that must NOT be disposed here at all.
        // // per §15.3, §28.10, §29.7
        collectMoveOnlyArrayTransferred(*ci.stmts);
        moveOnlyArrayTransferredFn_ = resumeFn;
        // fix #3697 / #2148 / #2142 / #2143 / #1003 / #1028 / #1930 / §28.9 /
        // §28.11 / §30.7 (v0.286): the SIXTH member of this emitter's
        // "re-establish this pass for the resume fn" family, and the last one
        // the async ITERATOR was still missing. The scope-end reclaim of a
        // plain `var` borrowing-`Array<T>` / `Set<T>` / `Dictionary<K,V>`
        // LITERAL, and of a `var` fresh borrowing-array / dict / grouping
        // MATERIALIZER, is registered in lowerLocalDecl behind
        // `currentFn_ == borrowingArrayFreeEligibleFn_` (and the four
        // analogues). The async-iterator body lowers with
        // currentFn_ == resumeFn while emitFunctionBody left all five keyed to
        // the ENTRY (factory) fn (LlvmBackend_Setup.cpp ~L9081), so every such
        // reclaim was silently skipped and the backing leaked on the
        // iterator's NORMAL-COMPLETION edge.
        //
        // This is the async-ITERATOR spelling of the identical block
        // #2148 added to the sync iterator (LlvmBackend_Iterators.cpp
        // emitIteratorMethod, ~L1690) and #2132/#2142/#2143 added to
        // emitAsyncMethod's resume (~L1348 above) and emitAsyncLambda's
        // (~L1893). All three siblings had it; `emitAsyncIteratorMethod` — the
        // fourth — never did. Measured on r12-cycle-1 at 200 full drains under
        // ASan/LeakSanitizer, every SYNC-iterator twin of the same body clean:
        //
        //   var xs: Array<int> := [10, 20, 30];        24000 B /  400 allocs
        //   var parts := "a,b,c,d".Split(",");         51200 B / 2000 allocs
        //   var d := nums.ToDictionary(sel);          109600 B / 1600 allocs
        //   var s: Set<int> := [10, 20, 30];           85600 B / 1200 allocs
        //   var d: Dictionary<string,int> := [...];    84000 B / 1000 allocs
        //   var g := xs.GroupBy(sel).First();          44000 B / 1200 allocs
        //
        // NO NEW PREDICATE: `collectBorrowingArrayFreeEligible` already computes
        // every fact the five reclaim sites need — one call re-populates all six
        // sets — it simply was never asked about this body. Re-pin all five fn
        // keys to resumeFn, exactly as the sync iterator re-pins them to
        // moveNextFn.
        //
        // ABANDONMENT (§29.7) is covered by the same route #2148's sync twin
        // uses: the yield handler snapshots every live Disposal that is neither
        // `caughtException` nor `unwindOnly` into `smIterCleanupAtState_` and
        // Dispose replays it in reverse. These entries are node-keyed
        // `Disposal`s and are NOT on the §27.5 exclusion list in
        // LlvmBackend_Stmts.cpp (`closureRelease || boxedCellFree ||
        // boxedCellFreeDeferred || inlineOwnedArrayCell`), so they enrol, and
        // they run exactly once for the reason every other entry there relies
        // on — Dispose stamps the DISPOSED sentinel before running the stack,
        // exhaustion parks -1, and the throw edge parks -1 (#3531), neither of
        // which has a case in the switch. Both edges are pinned as rows in the
        // regression test.
        //
        // The Dispose body below lowers with currentFn_ == targetFn, so these
        // tokens do not match there and nothing arms in it — the same scoping
        // the other five re-establishments already rely on.
        // // per §28.9, §28.11, §30.7
        //
        // fix #3706 (§28.9 / §28.11 / §29.2 "Iterator yield ownership",
        // v0.294): the async-iterator spelling of the sync-iterator call
        // site's identical addition (LlvmBackend_Iterators.cpp
        // emitIteratorMethod) — see that call site's comment for the full
        // soundness argument. `isOwningIter` is already computed above
        // (this same fn, ~L2553) from the SAME retName the TakeCurrent/
        // owning-contract logic reads.
        //
        // fix #8831 (§27.5 / §28.9, v0.359): this CALL MOVED DOWN, to just
        // after `collectCellFreeEligible(*ci.stmts)` further down, and the
        // #7558 PREDICATE is enabled here (`lambdaCaptureBorrow` = true).
        // WHY: the predicate's oracle is `captureCellFreeNonEscaping`, which
        // reads `cellFreeEligible_` — the set `collectCellFreeEligible`
        // populates — and requires `currentFn_ == cellFreeEligibleFn_`. At
        // this site's OLD position that pass had not run yet for this body, so
        // the oracle could never have held and the #7558 shape leaked in every
        // async-iterator body (issue #8831). The new position is after that
        // pass, with `cellFreeEligibleFn_` pinned to resumeFn — the function
        // the body lowers in.
        //
        // NOTHING BETWEEN THE OLD AND THE NEW POSITION READS THE SETS THIS
        // CALL POPULATES (`collectStringReleaseEligible`,
        // `collectClosureReleaseEligible` and the box-capture / cell passes
        // read the string and closure families, not this one); the
        // registration sites in `lowerLocalDecl` run during the body
        // emission, i.e. after both positions.
        // fix #2817 / #2807 / #429 / §4.6 / §28.9 / §28.3 / §30.7 (v0.240): the
        // `var` STRING-local refcount analysis must describe the async-ITERATOR
        // resume fn too — the same re-establishment #1896/#1897 made just above
        // for the unwind sets. Without it no string local in any `async` +
        // `yield return` body was ever retained OR released: both allocations
        // leaked, per local, per element (#2817 — measured 1904 bytes / 80
        // allocations over 20 advances). Same activation model the SYNC iterator
        // fix argues in full (LlvmBackend_Iterators.cpp emitIteratorMethod): the
        // bind and the scope-end release of a local declared inside the yielding
        // loop land in consecutive ADVANCES, one each, and the abandonment path
        // is covered by the yield handler's smIterCleanupAtState_ snapshot
        // (issue 3579), which the async Dispose replays with the frame locals
        // restored. // per §29.7, §30.7
        collectStringReleaseEligible(*ci.stmts);
        stringReleaseEligibleFn_ = resumeFn;
        // narrow #3553 / #422 / §27.5 / §28.9 / §30.7: one more member of the
        // "re-establish this pass for the resume fn" family the async-ITERATOR
        // body was missing. A `var` CLOSURE local in the body — `var f :=
        // lambda(x: int) => x + n;` — allocates a closure cell (+ its env block
        // and capture cells) and must be released at scope end, exactly as in a
        // synchronous method, in a sync ITERATOR's MoveNext
        // (LlvmBackend_Iterators.cpp emitIteratorMethod) and in a plain async
        // method's Resume (emitAsyncMethod above, which states the reason in
        // full: "The async routing in emitFunctionBody returns BEFORE that
        // pass's collectClosureReleaseEligible / eligible-fn setup runs, so
        // without this the closure cell (+ its env block) leaks").
        //
        // emitAsyncIteratorMethod never ran either half, so
        // `closureReleaseEligibleFn_` still held whatever function the PREVIOUS
        // emission left behind; `currentFn_ == closureReleaseEligibleFn_` was
        // false for this whole body and the release never registered in the
        // resume's disposeStack_. Measured on `var f := lambda(x: int) => x + n;`
        // in an `IAsyncEnumerable<int>` body driven 200 times: a DIRECT leak of
        // 8000 B / 200 objects (the 40-byte cell) in `bz$asynciter$Gen$Resume`,
        // plus the two INDIRECT leaks that hang off it (1600 B env blocks,
        // 800 B capture cells) — 10400 B / 600 allocations. The no-lambda twin
        // of the same iterator is clean, and so is the SYNC iterator twin.
        //
        // NARROW, not a complete fix: this releases the closure cell and the env
        // block that hangs off it, taking that program from 10400 B / 600 to
        // 800 B / 200 — the 4-byte CAPTURE cell still leaks, because
        // emitAsyncIteratorMethod ALSO never establishes collectBoxCaptureLocals
        // / collectDefinitelyEscapingLambdas / collectCellFreeEligible for
        // resumeFn, which the sync iterator does. That surviving half is issue
        // 3567 (family: 3498 / 3500 / 3518 / 3532). The split is in this order
        // deliberately and not arbitrarily: bz_closure_release runs the envdtor,
        // which reads captures THROUGH the capture cell, so the residue outlives
        // its only reader — arming the cell free first would have been the
        // dangerous order.
        //
        // Keyed to resumeFn because that is where the body lowers; the Dispose
        // and MoveNextAsync bodies lower under a different currentFn_, so
        // nothing arms in them — the same scoping the four re-establishments
        // above already rely on. // per §27.5, §28.9
        collectClosureReleaseEligible(*ci.stmts);
        closureReleaseEligibleFn_ = resumeFn;
        // fix #3507 (§27.5 / §28.9 / §30.7 / §31.2, v0.286): the surviving
        // half of narrow #3553 — `emitAsyncIteratorMethod` re-established the
        // CLOSURE release above but never re-established the CAPTURE-CELL free
        // eligibility chain. Every scope-end reclaim family is keyed to the
        // function its pre-scan analysed (`currentFn_ == <family>Fn_`), and the
        // async body lowers with currentFn_ == resumeFn while Setup pinned
        // these tokens to the ENTRY fn. So lowerLambda pushed nothing into
        // lastLambdaCapturedCells_ for an async-iterator body, and every
        // captured local's cell was reclaimed by nobody.
        //
        // Measured on the issue's exact repro (async iterator with a lambda
        // capturing a `catch`-arm binding, 200 enumerations under ASan/LSan):
        // a DIRECT leak of 1600 B / 200 allocations, every cell allocated in
        // `bz$asynciter$M.C$Gen$Resume` and reaching `domain_drain`. The
        // exception object that the cell holds is in turn unreachable: each
        // unfreed cell keeps a refcount on the InvalidOperationException, so
        // the catch-arm reclamation §31.2 prescribes cannot run on a path
        // where the arm body lifts the binding into a captured lambda. The
        // leak vanishes once this block is in place (post-fix: 0 B / 0
        // allocations).
        //
        // This is the async-ITERATOR spelling of the same re-establishment
        // #1416/#1418 made for an async method's resume fn (the `--- Resume:`
        // block of emitAsyncMethod above, the same shape verbatim minus the
        // moveNextFn/resumeFn substitution), and the surviving twin of #3500's
        // sync-iterator block — which established it for MoveNext (see
        // LlvmBackend_Iterators.cpp ~L1612). The sync iterator twin of the
        // same program is clean without this change, which isolates the
        // missing analysis to the async-iterator resume fn.
        //
        // Dependency order is the documented one at every other site:
        // collectCellFreeEligible consumes closureReleaseEligible_, so it
        // runs last. The Dispose body below lowers with currentFn_ ==
        // targetFn, so these tokens do not match there and nothing new arms in
        // it — the same scoping the four re-establishments above already rely
        // on. // per §27.5, §28.9, §31.2
        boxCaptureLocals_.clear();
        singleCaptureLocals_.clear();          // #694
        assignedCaptureVars_.clear();          // fix #2706
        returnedCaptureVars_.clear();          // fix #4198
        definitelyEscapingLambdas_.clear();    // #694
        boxCaptureLocalsFn_ = resumeFn;
        cellFreeEligible_.clear();
        unwindUnsafeCellFree_.clear();         // fix #2334
        sharedCellEnvdtorFreeOwner_.clear();   // fix #3426
        cellFreeEligibleFn_ = resumeFn;
        collectBoxCaptureLocals(*ci.stmts);
        collectDefinitelyEscapingLambdas(*ci.stmts);
        // Must run AFTER collectClosureReleaseEligible (uses its result).
        collectCellFreeEligible(*ci.stmts);
        // fix #8831 (§27.5 / §28.9, v0.359): the borrowing-collection reclaim
        // eligibility for the ASYNC-ITERATOR resume body, re-established here
        // (it used to be established ABOVE, before the string and closure
        // families — see that site's comment for why the call MOVED). Two
        // changes ride on the move:
        //
        //   * the ORDER. The walk consults `cellFreeEligible_`, so it must run
        //     AFTER `collectCellFreeEligible` — the same order every other
        //     venue uses, and the order fix #7558 moved `emitFunctionBody`'s
        //     call to.
        //   * the PREDICATE. `lambdaCaptureBorrow` = true turns on the #7558
        //     rule: a SAFE READ of the tracked local inside a lambda body is a
        //     borrow rather than an escape when `captureCellFreeNonEscaping`
        //     holds for it — i.e. when the collectCellFreeEligible call just
        //     above proved every lambda capturing the local is non-escaping,
        //     so the closure is released before this body's scope end and the
        //     env's alias of the backing never outlives the scope-end free.
        //     The predicate was enabled only for method and constructor
        //     bodies; the async-iterator body was one of the venues #7558's
        //     candidate fix left out (issue #8831).
        //
        // The fix-forward guards of #7558 are inherited unchanged: the lift
        // covers only a read whose chain reaches a VALUE COPY (a `string` step
        // is not a copy; a receiver read whose result is itself a borrow of
        // the array — `a.GetEnumerator()`, `a.AsReadOnlySpan()` — is not one),
        // and a nested ASYNC lambda's body is never lifted.
        collectBorrowingArrayFreeEligible(*ci.stmts,
                                          /*yieldIsBorrowIterYield=*/!isOwningIter,
                                          /*lambdaCaptureBorrow=*/true);  // fix #8831
        borrowingArrayFreeEligibleFn_ = resumeFn;
        dictMaterializerFreeEligibleFn_ = resumeFn;   // #1028
        groupingFreeEligibleFn_ = resumeFn;           // #1930
        dictEntryKeyReleaseEligibleFn_ = resumeFn;    // fix #3720
        dictEntryValueReleaseEligibleFn_ = resumeFn;    // fix #6470
        setLiteralFreeEligibleFn_ = resumeFn;         // #2142
        dictLiteralFreeEligibleFn_ = resumeFn;        // #2143
        takeCurrentDictFreeEligibleFn_ = resumeFn;    // fix #3880
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", resumeFn);
        builder_.SetInsertPoint(entry);

        llvm::Value* self = resumeFn->getArg(1);
        emitFrameCaptureRestores(frame, self);

        // fix #3466 (§27.5 / §30.1 / §30.7, v0.283): the async-ITERATOR spelling
        // of the same publish — see the async-method site above. This body
        // suspends on BOTH an `await` and a `yield return`, and both spill/restore
        // loops iterate smAllocaToField_, so one registration covers both.
        smParamCellField_ = frame.paramCellFields;
        smLocalPreBoxField_ = frame.localPreBoxFields;
        smCellFrameFn_ = resumeFn;

        // fix #2817 / fix #2696 / §28.1 / §28.9 / §4.6 (v0.240): CO-GATE the
        // parameter retain with the parameter release the pin above just turned
        // on — a `string` PARAMETER's single reference belongs to the CALLER
        // (§28.1: on a `string`, "`owned` is a compile error: such values carry
        // no disposal obligation to transfer (§28.9)"), so an unpaired release is
        // the #2696 use-after-free. Emitted in the resume ENTRY block, which
        // dominates every state block and re-runs on every activation, while a
        // given activation can release the incoming value at most once — so
        // retains >= releases on every path.
        retainAssignedStringParams(*ci.stmts, ms->params);
        // fix #4174 follow-up: the closure twin — see
        // retainAssignedClosureParams' own comment. Paired with this
        // function's own collectClosureReleaseEligible(*ci.stmts) /
        // closureReleaseEligibleFn_ = resumeFn pin above.
        retainAssignedClosureParams(*ci.stmts, ms->params);

        // §30.7 (v0.228, #1525): "every MoveNextAsync() performs an implicit
        // token.ThrowIfCancellationRequested() — on entry, and at each resume
        // from suspension within the advance — so a requested cancellation
        // faults the in-flight MoveNextAsync task with OperationCanceledException
        // at the next suspension boundary." Resume is the SOLE trampoline for
        // both cases: MoveNextAsync calls it directly (the "on entry" call), and
        // the bz_task_then completion callback of every internal `await` calls it
        // again to continue the advance (the "at each resume from suspension"
        // call) — so one check here, before the state dispatch below, covers
        // both. On cancellation the in-flight per-advance task is faulted with a
        // fresh OperationCanceledException and STATE IS LEFT UNTOUCHED: the
        // pending using-var/finally cleanup for whichever suspension point the
        // frame is currently parked at is the consumer's Dispose() responsibility
        // when it unwinds on the faulted task (§29.7) — exactly the same
        // abandonment path a `break`/exception exit already takes, not a second,
        // divergent cleanup written here.
        {
            llvm::Value* tokenFieldGEP =
                builder_.CreateStructGEP(stateStructTy, self, TOKEN_FIELD);
            llvm::Value* tokenLoaded =
                builder_.CreateLoad(ptrTy(), tokenFieldGEP, "asynciter.tok");
            auto* isCancFn = runtime_.declare("bz_ctoken_is_cancelled", i32(), {ptrTy()});
            llvm::Value* isCancelled = builder_.CreateICmpNE(
                builder_.CreateCall(isCancFn, {tokenLoaded}, "asynciter.tok.canc"),
                builder_.getInt32(0));
            auto* tokCancelBB =
                llvm::BasicBlock::Create(llvm_, "asynciter.tokcancel", resumeFn);
            auto* tokProceedBB =
                llvm::BasicBlock::Create(llvm_, "asynciter.tokproceed", resumeFn);
            builder_.CreateCondBr(isCancelled, tokCancelBB, tokProceedBB);

            builder_.SetInsertPoint(tokCancelBB);
            llvm::Value* advTaskField = builder_.CreateStructGEP(
                stateStructTy, self, PER_ADVANCE_TASK_FIELD);
            llvm::Value* advTask =
                builder_.CreateLoad(ptrTy(), advTaskField, "asynciter.tok.task");
            auto ceVit = builtinVtable_.find("OperationCanceledException");
            if (ceVit != builtinVtable_.end()) {
                llvm::Value* oceObj = builder_.CreateCall(
                    callocFn(),
                    {builder_.getInt64(1), builder_.getInt64(kExcObjSize)},
                    "asynciter.tok.oce");
                builder_.CreateStore(ceVit->second, oceObj);
                auto* completeErrFn = runtime_.declare(
                    "bz_task_complete_error_obj", llvm::Type::getVoidTy(llvm_),
                    {ptrTy(), ptrTy()});
                builder_.CreateCall(completeErrFn, {advTask, oceObj});
            }
            builder_.CreateRetVoid();

            builder_.SetInsertPoint(tokProceedBB);
        }

        llvm::Value* stateGEP =
            builder_.CreateStructGEP(stateStructTy, self, STATE_FIELD);

        // The resume switch state count = #yields + #awaits (every suspend point
        // is a state). collectYields / countAwaits count each kind.
        std::vector<const ast::YieldStmt*> yields;
        collectYields(*ci.stmts, yields);
        unsigned numSuspends = (unsigned)yields.size() + countAwaits(*ci.stmts);

        // Yield-specific live state for the YieldStmt handler (lowerStmt).
        iterCurrentValField_ = CURRENT_VAL_FIELD;
        iterElemTy_ = elemTy;
        iterElemSemaTy_ = elemSemaTy;  // #1102B (nullable-value element coercion)
        // fix #4092 (§29.2 / §30.7, v0.294): thread the BORROWING class-element
        // ownership through the YieldStmt handler — the YieldStmt disposes the
        // PREVIOUS owned `current_val` before overwriting it (mirror of sync
        // §29 (#1120) `smKind_ == Yield && iterElemIsOwnedClass_`) and sets
        // the owned flag for the new value based on whether the yielded
        // expression is a direct `new C(...)` mint. The async frame's
        // `current_val_owned` slot lives at `CURRENT_VAL_OWNED_FIELD`. Both
        // are mutually exclusive with `iterIsOwningIter_` (`isOwningIter`
        // already has #2591's unconditional dispose path and consumes
        // `current_val` itself) — the borrow-class form is the only one that
        // needs the flag.
        iterElemIsOwnedClass_ = elemIsOwnedClass;
        iterCurrentValOwnedField_ =
            elemIsOwnedClass ? CURRENT_VAL_OWNED_FIELD : 0;
        iterIsOwningIter_ = isOwningIter;  // fix #2621 §29.1 mirror

        // Publish the live sm*_ state BEFORE emitResumeDispatch so the emitDone
        // lambda below (which emitResumeDispatch runs before it itself publishes
        // these) can use emitAsyncIterComplete. emitResumeDispatch re-publishes
        // the same values, so this is harmless.
        smStateStruct_ = stateStructTy;
        smSelf_ = self;
        smStateGEP_ = stateGEP;

        // fix #2627 / §29.1 v0.236: on every async-iterator exhaustion transition
        // — the resume-dispatch "Done" lambda (state >= numSuspends, hit on any
        // subsequent MoveNextAsync after exhaustion), the fault path (uncaught
        // throw / faulted await in the body), AND the body-runs-off-its-end path
        // — dispose-then-null current_val BEFORE marking state -1 so a later
        // TakeCurrent() sees null and raises InvalidOperationException per the
        // §29.1 owning contract (transfers only at TakeCurrent). Mirrors the
        // sync head's exhaustion pass (#1349 + #2616, LlvmBackend_Iterators.cpp)
        // and the async Dispose's #2591 disposeYieldedVal (this file at
        // emitFreeAndReturn): the enumerator owns the yielded value until
        // TakeCurrent transfers it; if the consumer abandoned the protocol
        // (MoveNextAsync false without a prior TakeCurrent, or faulted before
        // TakeCurrent, or body returned off the end without the consumer taking
        // the last value), the value is leaked if we just null — so dispose it
        // first. Null-guarded: TakeCurrent-nulled slot is a no-op. Only fires
        // for IOwningAsyncEnumerable<T> / IOwningAsyncEnumerator<T> with a
        // pointer element type — the same predicate as the async Dispose's
        // disposeYieldedVal; the async frame carries no separate
        // current_val_owned flag (collapsed into the owning-form dispose under
        // #2591). Exactly-once: the abandon-then-Dispose pass at #2591 and
        // these new exhaustion passes are all dispose-then-null under the same
        // null guard, so whichever runs first leaves the slot null for the
        // other.
        auto disposeCurrentValOnExhaust = [&]() {
            // OWNING form (existing #2627 fix): unconditional dispose of a
            // non-null current_val — the §29.1 v0.236 contract transfers
            // ownership at TakeCurrent, so a stale value at exhaustion is
            // owned by the enumerator and must be released. The slot is then
            // nulled so a later TakeCurrent raises InvalidOperationException.
            if (isOwningIter && elemTy->isPointerTy()) {
                llvm::Value* cvField = builder_.CreateStructGEP(
                    stateStructTy, self, CURRENT_VAL_FIELD);
                llvm::Value* yv = builder_.CreateLoad(
                    elemTy, cvField, "aity.ex.yv");
                llvm::Value* isNull = builder_.CreateICmpEQ(
                    yv, llvm::ConstantPointerNull::get(ptrTy()),
                    "aity.ex.yvnull");
                auto* nonNullBB = llvm::BasicBlock::Create(
                    llvm_, "aity.ex.yv.nonnull", resumeFn);
                auto* contBB = llvm::BasicBlock::Create(
                    llvm_, "aity.ex.yv.cont", resumeFn);
                builder_.CreateCondBr(isNull, contBB, nonNullBB);
                builder_.SetInsertPoint(nonNullBB);
                emitDisposeAndReclaim(yv);
                builder_.CreateStore(
                    llvm::ConstantPointerNull::get(ptrTy()), cvField);
                builder_.CreateBr(contBB);
                builder_.SetInsertPoint(contBB);
                return;
            }
            // fix #4092 (§29.2 / §30.7, v0.294): BORROWING class-element
            // form — dispose iff the §29 (#1120) `current_val_owned` flag is
            // set (the yield was a `new C(...)` mint). The flag's persistent
            // guest-zero on a never-yielded frame makes this a safe no-op for
            // any path that reaches exhaustion without ever entering the
            // YieldStmt. Mirrors the sync iterator's exhaustive-dispose
            // transition (LlvmBackend_Iterators.cpp after lowerBody, the
            // §29 (#1120) `ity.last` block) and the dispose-yielded-val path
            // in emitIteratorMethod's Dispose. Exactly-once across the three
            // sites (yield-advance in YieldStmt, exhaust here, Dispose in
            // emitFreeAndReturn below) under the same dispose-then-null
            // invariant — whichever runs first leaves the slot null for the
            // others, never a double-free. The owning form above already
            // unconditionally disposes so this arm is `elemIsOwnedClass`-only
            // by construction (mutually exclusive with `isOwningIter`).
            if (elemIsOwnedClass && elemTy->isPointerTy()) {
                llvm::Value* cvField = builder_.CreateStructGEP(
                    stateStructTy, self, CURRENT_VAL_FIELD);
                llvm::Value* ownedFld = builder_.CreateStructGEP(
                    stateStructTy, self, CURRENT_VAL_OWNED_FIELD);
                llvm::Value* yv = builder_.CreateLoad(
                    elemTy, cvField, "aity.bex.yv");
                llvm::Value* isNull = builder_.CreateICmpEQ(
                    yv, llvm::ConstantPointerNull::get(ptrTy()),
                    "aity.bex.yvnull");
                auto* nonNullBB = llvm::BasicBlock::Create(
                    llvm_, "aity.bex.yv.nonnull", resumeFn);
                auto* contBB = llvm::BasicBlock::Create(
                    llvm_, "aity.bex.yv.cont", resumeFn);
                builder_.CreateCondBr(isNull, contBB, nonNullBB);
                builder_.SetInsertPoint(nonNullBB);
                llvm::Value* ownedByte = builder_.CreateLoad(
                    i8(), ownedFld, "aity.bex.yvowned");
                llvm::Value* isOwned = builder_.CreateICmpNE(
                    ownedByte, builder_.getInt8(0), "aity.bex.yviso");
                auto* dispBB = llvm::BasicBlock::Create(
                    llvm_, "aity.bex.yv.disp", resumeFn);
                auto* skipBB = llvm::BasicBlock::Create(
                    llvm_, "aity.bex.yv.skip", resumeFn);
                auto* afterBB = llvm::BasicBlock::Create(
                    llvm_, "aity.bex.yv.after", resumeFn);
                builder_.CreateCondBr(isOwned, dispBB, skipBB);
                builder_.SetInsertPoint(dispBB);
                emitDisposeAndReclaim(yv);
                builder_.CreateBr(afterBB);
                builder_.SetInsertPoint(skipBB);
                builder_.CreateBr(afterBB);
                builder_.SetInsertPoint(afterBB);
                builder_.CreateStore(
                    llvm::ConstantPointerNull::get(ptrTy()), cvField);
                builder_.CreateStore(builder_.getInt8(0), ownedFld);
                builder_.CreateBr(contBB);
                builder_.SetInsertPoint(contBB);
            }
        };

        // "Done" (exhausted / fall-off / state -1): complete the per-advance task
        // with FALSE and return. The frame is NOT freed here (it persists for the
        // next MoveNextAsync / until Dispose).
        std::vector<llvm::BasicBlock*> stateBBs = emitResumeDispatch(
            frame, self, stateGEP, numSuspends,
            [&]() {
                emitAsyncIterComplete(/*hasValue=*/false);
                // fix #2627 / §29.1 v0.236: dispose-then-null current_val before
                // marking state -1 so a later TakeCurrent() raises IOE. Defensive
                // here — every transition into state -1 below already nulls the
                // slot, but the "Done" lambda also fires on subsequent
                // MoveNextAsync calls past the original exhaustion site, and a
                // stale current_val would re-hand back the old value. Null-
                // guarded; under the dominant `await for` protocol current_val
                // is already null and this is a no-op.
                disposeCurrentValOnExhaust();
                // Mark state -1 so a further MoveNextAsync stays exhausted.
                builder_.CreateStore(builder_.getInt32(-1), smStateGEP_);
                builder_.CreateRetVoid();
            });

        // §30.9: the fault boundary for an uncaught throw / faulted await in the
        // iterator body — complete the per-advance task with the error object so
        // the consuming `await for` re-raises it, then return. (No nearer try
        // handler installs a closer unwindTarget_.)
        auto* faultBB =
            llvm::BasicBlock::Create(llvm_, "asynciter.fault", resumeFn);
        unwindTarget_ = faultBB;
        {
            llvm::IRBuilder<>::InsertPointGuard guard(builder_);
            builder_.SetInsertPoint(faultBB);
            llvm::Value* taskField = builder_.CreateStructGEP(
                stateStructTy, self, PER_ADVANCE_TASK_FIELD);
            llvm::Value* task = builder_.CreateLoad(ptrTy(), taskField);
            llvm::Value* excObj = builder_.CreateLoad(
                ptrTy(), emitExcSlot(), "asynciter.fault.exc");
            // fix #7943 (§30.9, v0.357): the escape boundary, as in
            // emitAsyncMethod (bz_task_complete_escaped_fault).
            auto* completeErrObjFn = runtime_.declare(
                "bz_task_complete_escaped_fault", llvm::Type::getVoidTy(llvm_),
                {ptrTy(), ptrTy()});
            builder_.CreateCall(completeErrObjFn, {task, excObj});
            builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                 emitExcSlot());
            // fix #2627 / §29.1 v0.236: dispose-then-null current_val before
            // marking state -1 — a fault in the body may have left a pending
            // yielded value (the last `yield return` before the throw) that the
            // consumer never took. Without this null the post-fault TakeCurrent
            // returns the stale value instead of raising IOE.
            disposeCurrentValOnExhaust();
            // Stay exhausted on any later advance.
            builder_.CreateStore(builder_.getInt32(-1), smStateGEP_);
            builder_.CreateRetVoid();
        }

        builder_.SetInsertPoint(stateBBs[0]);
        disposeStack_.emplace_back();
        bool term = lowerBody(*ci.stmts);
        if (!term && !terminatorOrNull(builder_.GetInsertBlock())) {
            // #821 / §29.7 (async): on NORMAL completion (the async iterator body
            // runs off its end), dispose the `using var` resources still active
            // at the end before reporting done. The abandonment path — Dispose
            // while suspended at a yield — is handled by smIterCleanupAtState_
            // (issue 3579) in the Dispose body below. State is set to -1 so a
            // later advance / Dispose stays a no-op → each resource is disposed
            // exactly once.
            emitDisposals(disposeStack_.back());
            // fix #2627 / §29.1 v0.236: dispose-then-null current_val before
            // marking state -1 on normal completion. Reachable via the manual
            // protocol (the dominant `await for` always TakeCurrent's the last
            // value so current_val is already null and this is a no-op) — when
            // the consumer abandons the last value and drives to exhaustion,
            // current_val holds a stale owned value that would otherwise leak
            // (per #2616) AND be re-handed-out by a subsequent TakeCurrent.
            disposeCurrentValOnExhaust();
            emitAsyncIterComplete(/*hasValue=*/false);
            builder_.CreateStore(builder_.getInt32(-1), smStateGEP_);
            builder_.CreateRetVoid();
        }
        disposeStack_.pop_back();

        // §28.12 / §30: terminate any orphaned await-using state blocks (same as
        // emitAsyncMethod above — sync-fallback `await using` that did not consume
        // its pre-allocated block).
        if (smDoneBB_) {
            for (unsigned s = smNextSuspendState_ + 1; s < smStateBBs_.size(); ++s) {
                auto* orphanBB = smStateBBs_[s];
                if (orphanBB && !terminatorOrNull(orphanBB)) {
                    llvm::IRBuilder<> tmp(orphanBB);
                    tmp.CreateBr(smDoneBB_);
                }
            }
        }

        // Repair SSA dominance for awaits embedded in larger expressions (e.g.
        // `yield return await Compute()`), promoting cross-suspend temporaries
        // into the heap spill area so they survive a real cross-thread suspend.
        fixupSuspendDominance(resumeFn);

        smStateStruct_ = nullptr;
        smSelf_ = nullptr;
        smLocalFields_.clear();
        smAllocaToField_.clear();
        asyncResumeFn_ = nullptr;
        asyncResultTy_ = nullptr;
    }

    // --- Dispose(ptr self) -> void (real body, §29.7 #623) ---
    // Emitted after Resume so smIterCleanupAtState_ is populated.
    // §29.7: runs finally clauses active at the suspension point, then frees
    // the spill area and the frame.  Finally bodies are run synchronously
    // (await-in-finally-on-Dispose is not yet supported; §29.7 allows the
    // sync-finally subset — an await-in-Dispose corner is reported separately).
    {
        currentFn_ = disposeFn;
        currentThis_ = nullptr;
        locals_.clear(); paramSlots_.clear(); refParams_.clear();
        disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
        finallyBodyStack_.clear();
        propagateBB_ = nullptr; unwindTarget_ = nullptr;
        currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0;

        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", disposeFn);
        builder_.SetInsertPoint(entry);

        llvm::Value* self = &*disposeFn->arg_begin();

        // fix #2612 / §28.2 / §29.7 (v0.236): idempotent disposal — the ENTRY
        // GUARD, the async sibling of the sync iterator Dispose's (#1107 rework,
        // LlvmBackend_Iterators.cpp). §28.2 models idempotency as a
        // "per-instance disposed flag"; as on the sync path we encode that flag
        // as a distinct STATE SENTINEL that ONLY Dispose ever writes, and check
        // it before any cleanup runs, so a Dispose re-entered from within its
        // own cleanup (a finally body, or an owned param/local destructor, that
        // reaches this same frame) returns immediately instead of running the
        // sweeps a second time and, at the end, free()ing the spill area and the
        // frame AGAIN — a double-free of the frame.
        //
        // The sentinel MUST be distinct from `-1`. The pre-fix code stored `-1`
        // here and its comment claimed that made "re-entrant Dispose a no-op",
        // but (a) nothing ever tested it, and (b) `-1` is also what Resume
        // writes on natural exhaustion (the stores in emitResumeDispatch's done
        // edges), which means "iteration complete, frame still allocated and
        // STILL OWES DISPOSAL" — so guarding on `-1` would make the FIRST,
        // legitimate Dispose after full consumption no-op before the owned-param
        // (§29.8) / owned-local (§29.7) / yielded-value (§29.1) sweeps and the
        // frame free, turning this fix into a leak. That is exactly the
        // mis-predication #1107 shipped and the #1107 rework corrected on the
        // sync path; `-2` is taken from there verbatim. The async state space is
        // otherwise 0..N (suspension states), `-1` (exhausted) and `-3` (an
        // owned-param source claimed by GetAsyncEnumerator), so `-2` collides
        // with nothing and no live frame can present it before its first
        // Dispose.
        //
        // SCOPE, stated plainly: this closes the RE-ENTRANT window — a nested
        // Dispose that arrives while the first is still running, before the
        // frame is freed. It does NOT make a SECOND, sequential Dispose safe:
        // the first one free()s the frame, so a later call reads freed memory
        // whatever it finds there. The sync guard has the same limit. Both
        // sequential-double-dispose shapes reachable from source today (an
        // `await using var` binding plus `await for` over the same enumerator;
        // an explicit `.Dispose()` plus the scope-end disposal) are already
        // handled upstream by the call-site null guard — verified under ASan.
        {
            llvm::Value* stateGEP0 = builder_.CreateStructGEP(
                stateStructTy, self, STATE_FIELD);
            llvm::Value* curState0 =
                builder_.CreateLoad(i32(), stateGEP0, "dsp.entrystate");
            llvm::Value* isDisposed = builder_.CreateICmpEQ(
                curState0, builder_.getInt32(-2), "dsp.isdisposed");
            auto* earlyRet =
                llvm::BasicBlock::Create(llvm_, "dsp.idem", disposeFn);
            auto* proceed =
                llvm::BasicBlock::Create(llvm_, "dsp.proceed", disposeFn);
            builder_.CreateCondBr(isDisposed, earlyRet, proceed);
            builder_.SetInsertPoint(earlyRet);
            builder_.CreateRetVoid();
            builder_.SetInsertPoint(proceed);
        }

        // Restore captures so finally bodies can access `this` / params.
        emitFrameCaptureRestores(frame, self);

        // Restore suspend-locals from the frame so finally bodies that
        // reference iterator-body locals round-trip correctly.
        // fix #3603 / #3539 (§29.7 / §27.5 / §28.9, v0.286): the ASYNC half of
        // the same restore. This block was a byte-identical copy of the sync
        // iterator's, including its §27.5 capture-cell defect; both now call
        // the one `restoreFrameLocalIntoSlot`.
        // In FIELD order, not `localFields`' hash order: that map is keyed on
        // AST-node pointers, so its iteration order (and with it the order of
        // the allocas and loads emitted here) varied with the allocation
        // history of the process (object reproducibility). Field indices are
        // unique per local (buildStateMachineFrame), so the order is total.
        for (const auto& [node, fieldIdx] : localFieldsInFieldOrder(frame))
            restoreFrameLocalIntoSlot(frame, node, fieldIdx, self);

        // §29.7 (#2574): load the suspension state ONCE, before any branch
        // sets it to -1, so disposeOwnedLocals (inside emitFreeAndReturn) can
        // test the live window (establishedAtState <= state < transferredAtState).
        llvm::Value* disposeState = builder_.CreateLoad(
            i32(),
            builder_.CreateStructGEP(stateStructTy, self, STATE_FIELD),
            "dsp.curstate");

        auto* freeFn2 = runtime_.declare("free", llvm::Type::getVoidTy(llvm_), {ptrTy()});

        // fix #10451 (§27.5 / §28.9 / §29.7, v0.363): the frame's own
        // reference to a §27.5 CAPTURE CELL, reclaimed when the frame is
        // disposed — the ASYNC twin of the sync iterator's `reclaimFrameCells`
        // (LlvmBackend_Iterators.cpp).
        //
        // THE DEFECT. §27.5 gives a captured variable ONE cell per binding, and
        // the cell lives as long as the DECLARING scope. Inside an iterator
        // body that scope is the loop body's own scope, whose end frees the
        // cell (the `boxedCellFree` arm of `emitDisposals`). The frame,
        // however, holds the cell across the body's suspensions — the
        // per-suspend spill writes the holder into the frame's field and the
        // resume restores it from there — so the frame owns a reference to the
        // cell, and the scope end is the only thing that can end it.
        //
        // When the enumeration is ABANDONED — the consumer disposes the
        // enumerator while it is suspended inside the body — the body's scope
        // end NEVER RUNS, so nothing frees the cell and it leaks.
        //
        // WHY THE FRAME'S FIELD IS THE RIGHT PLACE TO READ. The frame holds
        // the cell pointer in two places: the holder alloca (which the scope
        // end nulls) and the frame's SPILL copy of that holder (the field the
        // per-suspend spill writes). #10451's companion change
        // (LlvmBackend_Disposal.cpp) nulls the FRAME'S COPY at the same moment
        // as the scope end frees the cell, so the frame field is an exact "the
        // cell is live" indicator: a non-null field is a cell nobody has
        // reclaimed (the scope end never ran) and a null field is one the
        // scope end already reclaimed. free(null) is a no-op, so the reclaim is
        // safe on every path.
        //
        // WHICH CELLS. Only the cells the scope end FREES — `smCellFreeFields_`
        // is the set of frame fields the `boxedCellFree` arm recorded, i.e.
        // exactly the cells that arm freed. A COUNTED cell is RELEASED, not
        // freed (its reclaim belongs to the `Disposal::cellRelease` entry,
        // which the abandonment snapshot #9822 already replays), and a
        // function-typed cell is owned by the closure release
        // (`bz_cell_release_closure`, #9543); neither is recorded, so neither
        // is reclaimed here.
        //
        // WHY IT RUNS LAST. The cell holds the captured VALUE, and the frame's
        // own disposal of that value reads it THROUGH the cell. Freeing the
        // cell before that disposal would be a use-after-free. So the reclaim
        // runs after every disposal the frame owes — after the state-keyed
        // cleanups, the owned-param/local sweeps and the closure/string
        // releases — and before the frame's own memory goes.
        auto reclaimFrameCells = [&]() {
            if (smCellFreeFields_.empty()) return;
            // The field indices are sorted so the emitted IR is canonical: the
            // set's own iteration order is a function of its insertion history,
            // and the order of these frees reaches the emitted module.
            std::vector<unsigned> fields(smCellFreeFields_.begin(),
                                         smCellFreeFields_.end());
            std::sort(fields.begin(), fields.end());
            for (unsigned fieldIdx : fields) {
                llvm::Value* fptr = builder_.CreateStructGEP(
                    stateStructTy, self, fieldIdx, "cell.heldf");
                llvm::Value* cell =
                    builder_.CreateLoad(ptrTy(), fptr, "cell.held");
                builder_.CreateCall(freeFn2, {cell});
                builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                     fptr);
            }
        };

        auto emitFreeAndReturn = [&]() {
            // §29.1 v0.236 / #2591: the async sibling of the sync iterator's
            // disposeYieldedVal (§29 / #1120, LlvmBackend_Iterators.cpp:1719).
            // For an IOwningAsyncEnumerable<T> / IOwningAsyncEnumerator<T>
            // iterator whose element type is a reference type, current_val holds
            // the last yielded OWNED value. TakeCurrent (vtable slot 3, the
            // Current path above) nulls the slot when the consumer takes the
            // value, so a NON-NULL current_val at Dispose time means the
            // consumer abandoned after a successful MoveNextAsync WITHOUT
            // calling TakeCurrent — the §29.1 "advanced-but-untaken" pending
            // value. Dispose it exactly once (null-guarded) and null the slot.
            // Mirrors the sync isOwningIter branch (unconditional dispose of a
            // non-null current_val).
            // Runs BEFORE the owned-param/local sweeps, matching the sync
            // Dispose's ordering (disposeYieldedVal → disposeOwnedParams → …);
            // current_val is a dedicated trailing field that never aliases any
            // param/local slot, so the ordering introduces no double-free.
            if (isOwningIter && elemTy->isPointerTy()) {
                llvm::Value* cvField = builder_.CreateStructGEP(
                    stateStructTy, self, CURRENT_VAL_FIELD);
                llvm::Value* yv = builder_.CreateLoad(elemTy, cvField, "aity.yv");
                llvm::Value* isNull = builder_.CreateICmpEQ(
                    yv, llvm::ConstantPointerNull::get(ptrTy()), "aity.yvnull");
                auto* nonNullBB = llvm::BasicBlock::Create(
                    llvm_, "aity.yv.nonnull", disposeFn);
                auto* contBB = llvm::BasicBlock::Create(
                    llvm_, "aity.yv.cont", disposeFn);
                builder_.CreateCondBr(isNull, contBB, nonNullBB);
                builder_.SetInsertPoint(nonNullBB);
                emitDisposeAndReclaim(yv);
                builder_.CreateStore(
                    llvm::ConstantPointerNull::get(ptrTy()), cvField);
                builder_.CreateBr(contBB);
                builder_.SetInsertPoint(contBB);
            }
            // fix #4092 (§29.2 / §30.7, v0.294): BORROWING class-element form
            // — for IAsyncEnumerable<C> / IAsyncEnumerator<C> (with `C` a
            // class), the enumerator owns the most-recently-yielded `new
            // C(...)` value and the consumer's iteration variable is a §29.2
            // BORROW the compiler REFUSES to `Dispose()` — so on iterator
            // abandonment (break / exhaustion / explicit Dispose) the
            // enumerator is the sole party that can discharge. Mirrors the
            // sync iterator's `disposeYieldedVal` (LlvmBackend_Iterators.cpp
            // `ity.yv.*` block — `elemIsOwnedClass` arm, NOT the
            // `isOwningIter` arm above): null-guard `current_val`, gate on
            // the §29 (#1120) `current_val_owned` flag byte (1 = enumerator
            // owns the slot, set by YieldStmt's `isNew` predicate; 0 = `yield
            // return <local>` re-borrow, the local's existing disposal
            // handles it), dispose, then null both. Null-guarded so a
            // re-entrant Dispose is a no-op; exactly-once across the three
            // sites — yield-advance dispose in YieldStmt, exhaust dispose in
            // `disposeCurrentValOnExhaust` above, and this disposal — all
            // are dispose-then-null under the same null guard. Mutually
            // exclusive with the owning form above by construction
            // (`elemIsOwnedClass` is gated on `!isOwningIter`). Only fires
            // on pointer element types so an unspecialized generic template
            // (T unresolved → i32 placeholder) elides cleanly, matching the
            // existing `elemTy->isPointerTy()` guard at the sync site.
            if (elemIsOwnedClass && elemTy->isPointerTy()) {
                llvm::Value* cvField = builder_.CreateStructGEP(
                    stateStructTy, self, CURRENT_VAL_FIELD);
                llvm::Value* ownedFld = builder_.CreateStructGEP(
                    stateStructTy, self, CURRENT_VAL_OWNED_FIELD);
                llvm::Value* yv = builder_.CreateLoad(
                    elemTy, cvField, "aity.byv");
                llvm::Value* isNull = builder_.CreateICmpEQ(
                    yv, llvm::ConstantPointerNull::get(ptrTy()),
                    "aity.byvnull");
                auto* nonNullBB = llvm::BasicBlock::Create(
                    llvm_, "aity.byv.nonnull", disposeFn);
                auto* contBB = llvm::BasicBlock::Create(
                    llvm_, "aity.byv.cont", disposeFn);
                builder_.CreateCondBr(isNull, contBB, nonNullBB);
                builder_.SetInsertPoint(nonNullBB);
                llvm::Value* ownedByte = builder_.CreateLoad(
                    i8(), ownedFld, "aity.byvowned");
                llvm::Value* isOwned = builder_.CreateICmpNE(
                    ownedByte, builder_.getInt8(0), "aity.byviso");
                auto* dispBB = llvm::BasicBlock::Create(
                    llvm_, "aity.byv.disp", disposeFn);
                auto* skipBB = llvm::BasicBlock::Create(
                    llvm_, "aity.byv.skip", disposeFn);
                auto* afterBB = llvm::BasicBlock::Create(
                    llvm_, "aity.byv.after", disposeFn);
                builder_.CreateCondBr(isOwned, dispBB, skipBB);
                builder_.SetInsertPoint(dispBB);
                emitDisposeAndReclaim(yv);
                builder_.CreateBr(afterBB);
                builder_.SetInsertPoint(skipBB);
                builder_.CreateBr(afterBB);
                builder_.SetInsertPoint(afterBB);
                builder_.CreateStore(
                    llvm::ConstantPointerNull::get(ptrTy()), cvField);
                builder_.CreateStore(builder_.getInt8(0), ownedFld);
                builder_.CreateBr(contBB);
                builder_.SetInsertPoint(contBB);
            }
            // §29.8 (#973b): dispose never-discharged `owned` parameters captured
            // in the frame BEFORE freeing it — the async analogue of the sync
            // iterator's disposeOwnedParams (LlvmBackend_Iterators.cpp). Runs on
            // EVERY Dispose path (both call sites funnel here), AFTER any finally
            // chains, reverse capture order. Null-guarded and the field is nulled
            // after disposal so a re-entrant Dispose (or a param already moved out
            // and nulled) never double-frees. Only params flagged
            // iteratorAutoDispose (never discharged on any path, set in
            // Ownership.cpp) are disposed.
            //
            // #973a: `iteratorFrameConditionalAutoDispose` extends the same loop
            // to a CONDITIONALLY discharged parameter. Nothing else changes —
            // the null-guard IS the runtime moved-from test: the marked-adoption
            // lowering nulls this very slot
            // (Emitter::nullStateMachineOwnedParamCapture), so the adopting path
            // loads null and skips while the fall-through path disposes exactly
            // once. fix #2356 / §29.8: an owned-param async iterator's
            // GetAsyncEnumerator (vtable slot 4, above) now DOES clone — the
            // first call transfers every owned-param capture into the clone
            // and NULLS `self`'s own copies, so this sweep is a genuine no-op
            // when it later runs on the (inert, never-driven) SOURCE frame,
            // and disposes the still-live captures when it runs on the CLONE
            // (the frame the body actually ran on). Both cases are exactly-
            // once-safe through the same null guard; no clone/source
            // distinction is needed here because the transfer already made
            // "self's own copy" the single source of truth for whichever
            // frame this call is disposing.
            for (std::size_t i = frame.captures.size(); i-- > 0;) {
                auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                    frame.captures[i].first);
                if (!ps || (!ps->iteratorAutoDispose &&
                            !ps->iteratorFrameConditionalAutoDispose))
                    continue;
                unsigned fieldIdx = frame.captureStart + (unsigned)i;
                llvm::Value* fptr =
                    builder_.CreateStructGEP(stateStructTy, self, fieldIdx);
                llvm::Value* obj =
                    builder_.CreateLoad(ptrTy(), fptr, "aitp.obj");
                llvm::Value* isNull = builder_.CreateICmpEQ(
                    obj, llvm::ConstantPointerNull::get(ptrTy()), "aitp.isnull");
                auto* dispBB =
                    llvm::BasicBlock::Create(llvm_, "aitp.dispose", disposeFn);
                auto* contBB =
                    llvm::BasicBlock::Create(llvm_, "aitp.cont", disposeFn);
                builder_.CreateCondBr(isNull, contBB, dispBB);
                builder_.SetInsertPoint(dispBB);
                // fix #3125 (§29.8 / §30.5, v0.254): as in the plain-async
                // frame's emitAsyncOwnedParamAutoDispose — a Task-family
                // capture is released by the §30.5 abandonment protocol, not
                // by class-vtable dispatch (measured: SEGV in
                // bz$asynciter$Gen$Dispose). One shared routing decision.
                emitOwnedParamCaptureDispose(frame.captures[i].first, obj);
                builder_.CreateStore(
                    llvm::ConstantPointerNull::get(ptrTy()), fptr);
                builder_.CreateBr(contBB);
                builder_.SetInsertPoint(contBB);
            }
            // §29.7 (#2574): the LOCAL counterpart of the owned-parameter
            // sweep above — the async sibling of the sync iterator's
            // disposeOwnedLocals (#2306, LlvmBackend_Iterators.cpp). For each
            // plain `var L` local of an owned-class type whose pre-pass
            // produced a (establishedAtState, transferredAtState, frameField)
            // tuple, dispose L's frame slot iff the current state is in L's
            // live window:
            //   establishedAtState <= state < transferredAtState
            // The null guard handles "never reached (state 0)" — the calloc-
            // zeroed slot is null because MoveNextAsync never ran past the
            // declaration. Reverse establishment order matches §28.4's
            // reverse-declaration destructor rule. Runs AFTER owned-param
            // disposal and BEFORE the spill/frame free — no double-free with
            // anything downstream. Only registered locals are visited, so the
            // loop is a no-op (zero IR) for body shapes the pre-pass could
            // not statically pin — preserving the existing bounded leak for
            // those shapes rather than risking a double-free.
            if (!asyncOwnedLocalDisposals.empty()) {
                for (auto bit = frame.bodyLocals.rbegin();
                     bit != frame.bodyLocals.rend(); ++bit) {
                    const ast::Node* node = bit->first;
                    auto* ld = dynamic_cast<const ast::LocalDecl*>(node);
                    if (!ld) continue;
                    auto oit = asyncOwnedLocalDisposals.find(ld);
                    if (oit == asyncOwnedLocalDisposals.end()) continue;
                    const AsyncLocalKeyedDisposal& info = oit->second;
                    if (info.establishedAtState == 0 ||
                        info.transferredAtState == 0 ||
                        info.frameField == 0)
                        continue;
                    unsigned fieldIdx = info.frameField;
                    llvm::Value* fptr = builder_.CreateStructGEP(
                        stateStructTy, self, fieldIdx);
                    llvm::Value* obj = builder_.CreateLoad(
                        ptrTy(), fptr, "aitl.obj");
                    llvm::Value* nonNull = builder_.CreateICmpNE(
                        obj, llvm::ConstantPointerNull::get(ptrTy()),
                        "aitl.nonnull");
                    llvm::Value* established = builder_.CreateICmpSGE(
                        disposeState,
                        builder_.getInt32((int)info.establishedAtState),
                        "aitl.estab");
                    llvm::Value* beforeMove = builder_.CreateICmpSLT(
                        disposeState,
                        builder_.getInt32((int)info.transferredAtState),
                        "aitl.beforemove");
                    llvm::Value* shouldDispose = builder_.CreateAnd(
                        nonNull,
                        builder_.CreateAnd(established, beforeMove),
                        "aitl.shoulddispose");
                    auto* ldispBB = llvm::BasicBlock::Create(
                        llvm_, "aitl.dispose", disposeFn);
                    auto* lcontBB = llvm::BasicBlock::Create(
                        llvm_, "aitl.cont", disposeFn);
                    builder_.CreateCondBr(shouldDispose, ldispBB, lcontBB);
                    builder_.SetInsertPoint(ldispBB);
                    emitDisposeAndReclaim(obj);
                    builder_.CreateStore(
                        llvm::ConstantPointerNull::get(ptrTy()), fptr);
                    builder_.CreateBr(lcontBB);
                    builder_.SetInsertPoint(lcontBB);
                }
            }
            // fix #2609 / §27.5 / §28.9 (v0.236): drop THIS frame's +1 on each
            // function-typed (`func`) parameter capture — the async sibling of
            // the sync iterator's releaseClosureCaptures (#1864,
            // LlvmBackend_Iterators.cpp:1715). Paired 1:1 with the two retains
            // above (construction entry for the source frame, GetAsyncEnumerator
            // for each clone), so every frame that reaches Dispose releases
            // exactly the one reference it took. Runs AFTER the owned-param and
            // owned-local sweeps and BEFORE the spill/frame free, matching the
            // sync Dispose's ordering. The field is NOT nulled: unlike an owned
            // object, a released closure cell may still be live (another frame
            // or the caller can hold a reference) and the slot is dead the
            // instant the frame is freed on the next two lines. Owned-class
            // params (the iteratorAutoDispose loop above) and function-typed
            // params are DISJOINT sets — an `owned` parameter has a Named class
            // type, never Kind::Function — so the two loops never touch the same
            // field. bz_closure_release is null-safe, so a capture the frame
            // never received (null slot) is a no-op.
            for (std::size_t i = frame.captures.size(); i-- > 0;) {
                auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                    frame.captures[i].first);
                if (!ps) continue;                   // 'this' capture — skip
                sema::TypeRef* pt = paramTypeOf(ps);
                if (!pt || pt->kind != sema::TypeRef::Kind::Function) continue;
                unsigned fieldIdx = frame.captureStart + (unsigned)i;
                llvm::Value* fptr =
                    builder_.CreateStructGEP(stateStructTy, self, fieldIdx);
                llvm::Value* cl = builder_.CreateLoad(ptrTy(), fptr, "aitc.cl");
                refs_->emitClosureRelease(cl);   // null-safe
            }
            // fix #7798 (§28.9 / §29.4 / §30.7, v0.350): drop THIS frame's +1
            // on each string capture, paired 1:1 with the
            // two retains (construction entry, GetAsyncEnumerator clone).
            for (std::size_t i = frame.captures.size(); i-- > 0;) {
                if (!isIteratorFrameStringPinCapture(
                        ms, frame.captures[i].first,
                        frame.captures[i].second))
                    continue;
                unsigned fieldIdx = frame.captureStart + (unsigned)i;
                llvm::Value* fptr =
                    builder_.CreateStructGEP(stateStructTy, self, fieldIdx);
                refs_->emitStringRelease(
                    builder_.CreateLoad(ptrTy(), fptr, "aits.str"));
            }
            // fix #10451 (§27.5 / §28.9 / §29.7, v0.363): the frame's own
            // reference to a CAPTURE CELL whose scope end never ran (the
            // ABANDONED enumeration), reclaimed after every disposal the frame
            // owes and before the frame's own memory goes — the ASYNC twin of
            // the sync iterator's `reclaimFrameCells`.
            reclaimFrameCells();
            // Free the spill area first (null-safe: free(null) is a no-op).
            llvm::Value* spillField2 =
                builder_.CreateStructGEP(stateStructTy, self, SPILL_PTR_FIELD);
            llvm::Value* spillPtr2 = builder_.CreateLoad(ptrTy(), spillField2);
            builder_.CreateCall(freeFn2, {spillPtr2});
            builder_.CreateCall(freeFn2, {self});
            builder_.CreateRetVoid();
        };

        // fix #1598 / §29.7/§28.10 (v0.182): the async iterator Dispose now
        // consumes the SAME unified establishment-ordered cleanup stack the
        // sync iterator Dispose consumes (fix #1567, LlvmBackend_Iterators.cpp)
        // — `using var` disposals, for-in enumerator-frame disposals, and
        // `finally` bodies interleaved by establishment position, run in exact
        // reverse. The pre-v0.182 code here ran ALL using-var disposals
        // (smIterDisposalsAtState_), THEN all finally bodies
        // (smIterFinallyAtState_), as two category-ordered phases — the same
        // inversion #1567 fixed for the sync path: a finally that touched an
        // enclosing `using var` established after it saw the var already
        // disposed. That code also never disposed live for-in enumerator/
        // source frames (smIterEnumFramesAtState_) at all on this path — a
        // separate latent leak; smIterCleanupAtState_ is the superset of all
        // three, so consuming it closes both defects together.
        if (smIterCleanupAtState_.empty()) {
            // No yields inside try/finally and no active using-var/enum-frame
            // cleanup — mark done and free.
            llvm::Value* stateGEP2 =
                builder_.CreateStructGEP(stateStructTy, self, STATE_FIELD);
            // fix #2612: the DISPOSED sentinel (-2), not the exhaustion value
            // (-1) — see the entry guard above for why they must differ.
            builder_.CreateStore(builder_.getInt32(-2), stateGEP2);
            emitFreeAndReturn();
        } else {
            auto* doneBB = llvm::BasicBlock::Create(llvm_, "dsp.done", disposeFn);
            llvm::Value* stateGEP2 =
                builder_.CreateStructGEP(stateStructTy, self, STATE_FIELD);
            llvm::Value* curState = builder_.CreateLoad(i32(), stateGEP2);
            // Mark done immediately — BEFORE the finally chains run — so a
            // Dispose re-entered from inside one of them no-ops at the entry
            // guard. fix #2612: the DISPOSED sentinel (-2), not the exhaustion
            // value (-1). The switch below dispatches on the already-loaded
            // `curState`, so overwriting the field here is safe.
            builder_.CreateStore(builder_.getInt32(-2), stateGEP2);
            std::set<unsigned> states;
            for (auto& kv : smIterCleanupAtState_) states.insert(kv.first);
            auto* sw = builder_.CreateSwitch(curState, doneBB,
                                             (unsigned)states.size());

            for (unsigned stateIdx : states) {
                auto* chainBB = llvm::BasicBlock::Create(
                    llvm_, "dsp.s" + std::to_string(stateIdx), disposeFn);
                sw->addCase(builder_.getInt32((int)stateIdx), chainBB);
                builder_.SetInsertPoint(chainBB);
                // fix #1598 / §29.7/§28.10 (v0.182): run the ONE establishment-
                // ordered cleanup stack active at this yield in exact REVERSE,
                // mirroring the sync iterator Dispose.
                auto cit = smIterCleanupAtState_.find(stateIdx);
                if (cit != smIterCleanupAtState_.end()) {
                    for (auto rit = cit->second.rbegin();
                         rit != cit->second.rend(); ++rit) {
                        const IterCleanup& ac = *rit;
                        if (ac.kind == IterCleanup::Kind::Disposal) {
                            // fix #10036 (§8.6 / §28.9 / §29.7, v0.363): the
                            // §8.6 BOX an `Object`-annotated loop variable
                            // holds — the ASYNC ITERATOR's twin of the sync
                            // one (LlvmBackend_Iterators.cpp). The box lives
                            // in the loop variable's slot, and that slot is
                            // PROMOTED to the frame's spill area when the
                            // body suspends — which leaves the frame's LOCAL
                            // FIELD for it dead (nothing writes it), so the
                            // node-keyed rebind below would release NULL and
                            // the box would leak (MEASURED on r30-c1:
                            // 2400 byte(s) in 100 allocation(s) over 100
                            // abandoned `await for` enumerations). Release it
                            // where it LIVES — the spill area's field —
                            // exactly as the scope end does.
                            //
                            // Only a box with NO state bit takes this path:
                            // the bit (`boxReleaseState`) is a sidecar alloca
                            // the abandonment cleanup cannot name (it is
                            // only minted outside a state machine), and a
                            // state-machine body never has one.
                            if (ac.disposal.boxRelease &&
                                !ac.disposal.boxReleaseState &&
                                ac.disposal.slot &&
                                smSpillSlotField_.count(ac.disposal.slot)) {
                                emitIterDisposeBoxSpillSlot(
                                    self, stateStructTy, SPILL_PTR_FIELD,
                                    ac.disposal.slot);
                                continue;
                            }
                            // #821 / §29.7: rebind the Disposal's slot to the
                            // Dispose-restored local and run the normal disposal.
                            auto lit = locals_.find(ac.node);
                            if (lit == locals_.end()) continue;
                            Disposal d = ac.disposal;
                            d.slot = lit->second;
                            std::vector<Disposal> one{d};
                            emitDisposals(one);
                        } else if (ac.kind == IterCleanup::Kind::EnumFrame) {
                            // §29.7 (#944): dispose a for-in implicit enumerator/
                            // source frame — a frame ptr in a dedicated field.
                            unsigned fieldIdx = ac.frameField;
                            llvm::Value* fptr = builder_.CreateStructGEP(
                                stateStructTy, self, fieldIdx);
                            llvm::Value* obj =
                                builder_.CreateLoad(ptrTy(), fptr, "fie.obj");
                            llvm::Value* isNull = builder_.CreateICmpEQ(
                                obj, llvm::ConstantPointerNull::get(ptrTy()),
                                "fie.isnull");
                            auto* dispBB = llvm::BasicBlock::Create(
                                llvm_, "fie.dispose", disposeFn);
                            auto* contBB = llvm::BasicBlock::Create(
                                llvm_, "fie.cont", disposeFn);
                            builder_.CreateCondBr(isNull, contBB, dispBB);
                            builder_.SetInsertPoint(dispBB);
                            // Iterator-vtable slot 1 = Dispose.
                            llvm::Value* vt = builder_.CreateLoad(ptrTy(), obj);
                            llvm::Value* dispSlot = builder_.CreateGEP(
                                ptrTy(), vt, {builder_.getInt32(1)});
                            llvm::Value* dispFnPtr =
                                builder_.CreateLoad(ptrTy(), dispSlot);
                            auto* dispTy = llvm::FunctionType::get(
                                llvm::Type::getVoidTy(llvm_), {ptrTy()}, false);
                            builder_.CreateCall(dispTy, dispFnPtr, {obj});
                            builder_.CreateStore(
                                llvm::ConstantPointerNull::get(ptrTy()), fptr);
                            builder_.CreateBr(contBB);
                            builder_.SetInsertPoint(contBB);
                        } else if (ac.kind == IterCleanup::Kind::K8SpillSlot) {
                            // fix #9864 fix-forward (§29.7 / K8.3, v0.360).
                            emitIterDisposeK8SpillSlot(self, stateStructTy,
                                                       SPILL_PTR_FIELD,
                                                       ac.spillSlot,
                                                       ac.disposal);
                        } else if (ac.kind == IterCleanup::Kind::FrameRef) {
                            // fix #9745 (§27.5 / §28.9 / §29.7, v0.360): the
                            // frame's reference in a captured local's
                            // pre-boxing slot (Disposal::smFrameRefInPreBox),
                            // read from its frame field; both releases are
                            // null-safe, and nulling keeps it idempotent.
                            llvm::Value* fptr = builder_.CreateStructGEP(
                                stateStructTy, self, ac.frameField);
                            llvm::Value* held =
                                builder_.CreateLoad(ptrTy(), fptr, "fref.held");
                            if (ac.disposal.stringRelease)
                                refs_->emitStringRelease(held);
                            else
                                refs_->emitClosureRelease(held);
                            builder_.CreateStore(
                                llvm::ConstantPointerNull::get(ptrTy()), fptr);
                        } else if (ac.kind == IterCleanup::Kind::CellRelease) {
                            // fix #9822 (§27.5 / §28.9 / §29.7, v0.360): the
                            // frame's counted reference on a capture cell,
                            // read from the holder's frame field. The last
                            // holder out frees the cell (an escaping env that
                            // still holds it keeps it alive); a null field
                            // (capture site never ran) is a no-op, and nulling
                            // keeps a re-entry idempotent.
                            llvm::Value* fptr = builder_.CreateStructGEP(
                                stateStructTy, self, ac.frameField);
                            llvm::Value* cell =
                                builder_.CreateLoad(ptrTy(), fptr, "cell.held");
                            // fix #9848: a cell that owns its written `string`
                            // content gives it back with the last drop; a
                            // function local's cell (§28.9, v0.361) releases
                            // the value it holds.
                            builder_.CreateCall(
                                runtime_.declare(ac.disposal.closureRelease
                                                     ? "bz_cell_release_closure"
                                                     : ac.disposal.cellReleaseString
                                                     ? "bz_cell_release_string"
                                                     : "bz_cell_release",
                                                 llvm::Type::getVoidTy(llvm_),
                                                 {ptrTy()}),
                                {cell});
                            builder_.CreateStore(
                                llvm::ConstantPointerNull::get(ptrTy()), fptr);
                        } else {  // IterCleanup::Kind::Finally
                            // Run one finally body (§29.7 / §28.11).
                            //
                            // fix #2853 / §29.7 / §30.7 / §28.10 / §4.6 / §28.9
                            // (v0.240): the ASYNC-TWIN of the sync-iterator fix
                            // at `LlvmBackend_Iterators.cpp` —
                            // `stringReleaseEligibleFn_` is pinned to the
                            // RESUME fn here (line above, #2817), and the
                            // `finally` body REPLAYED in this Dispose fn was
                            // lowered with `currentFn_` set to `disposeFn`
                            // (just above), so without re-pinning the token
                            // for the replay every `var` string local
                            // declared inside a finally body in an async
                            // iterator leaked. Mirror the sync fix exactly:
                            // save / analyze / pin / lower / filter-and-emit
                            // / restore. // per §29.7, §30.7.
                            llvm::Function* savedStringReleaseEligibleFn =
                                stringReleaseEligibleFn_;
                            collectStringReleaseEligible(*ac.finallyBody);
                            stringReleaseEligibleFn_ = disposeFn;
                            disposeStack_.emplace_back();
                            lowerBody(*ac.finallyBody);
                            std::vector<Disposal> stringReleases;
                            stringReleases.reserve(disposeStack_.back().size());
                            for (const auto& d : disposeStack_.back()) {
                                if (d.stringRelease) {
                                    stringReleases.push_back(d);
                                }
                            }
                            if (!stringReleases.empty()) {
                                emitDisposals(stringReleases);
                            }
                            disposeStack_.pop_back();
                            stringReleaseEligibleFn_ = savedStringReleaseEligibleFn;
                        }
                    }
                }
                builder_.CreateBr(doneBB);
            }

            builder_.SetInsertPoint(doneBB);
            emitFreeAndReturn();
        }

        smIterCleanupAtState_.clear();     // fix #1567 §29.7/§28.10 (v0.182)
        smIterEnumFrameSlot_.clear();      // §29.7 (#944)
        finallyBodyStack_.clear();
        // fix #4092 (§29.2 / §30.7, v0.294): the iter* live state must be
        // cleared at the close of the async-iterator emitter exactly like
        // the sync iterator does after MoveNext (LlvmBackend_Iterators.cpp
        // lines 2380-2382). emitAsyncIteratorMethod is reached mid-emission
        // of an OUTER body by instantiateGenericSpecialization and the
        // SmFrameSaveScope's restore (the comment block above) does NOT
        // cover these flags; without this clear the next method compiled
        // would observe a stale `iterElemIsOwnedClass_=true` /
        // `iterCurrentValOwnedField_=<this frame>` pair and the next
        // YieldStmt (in a wholly unrelated body) could consult the wrong
        // field index. The iterElemIsRuntimeManagedPrimitive_ mirror is
        // cleared for symmetry (the async iterator never sets it — #2738
        // is sync-only — but the zero default is what every other state
        // machine observes).
        iterCurrentValField_ = 0;
        iterElemTy_ = nullptr;
        iterElemSemaTy_ = nullptr;
        iterElemIsOwnedClass_ = false;
        iterCurrentValOwnedField_ = 0;
        iterIsOwningIter_ = false;
        iterElemIsRuntimeManagedPrimitive_ = false;
    }
}


// §30.7: complete the in-flight async iterator's PER-ADVANCE Task<bool> with the
// given boolean (true = a value was yielded and is in current_val; false =
// exhausted). Unlike emitAsyncComplete (plain async), this does NOT free the
// frame — the frame persists across MoveNextAsync calls until Dispose. The bool
// is copied by the runtime (1 byte).
void Emitter::emitAsyncIterComplete(bool hasValue) {
    llvm::Value* self = smSelf_;
    if (!self || !smStateStruct_) return;
    llvm::Value* taskField =
        builder_.CreateStructGEP(smStateStruct_, self, asyncOuterTaskField_);
    llvm::Value* task = builder_.CreateLoad(ptrTy(), taskField);
    auto* completeFn = runtime_.declare("bz_task_complete", llvm::Type::getVoidTy(llvm_),
                                        {ptrTy(), ptrTy(), i64()});
    llvm::AllocaInst* slot = entryAlloca(i1());
    builder_.CreateStore(
        hasValue ? builder_.getTrue() : builder_.getFalse(), slot);
    uint64_t sz = module_->getDataLayout().getTypeAllocSize(i1());
    builder_.CreateCall(completeFn, {task, slot, builder_.getInt64((int64_t)sz)});
}


// #5305 / §30.14 (v0.313) / §30.15 / #5305-ff2: the element TypeRef T of an
// `await`-able `Channel<T>.Receive()` whose element T is an AGGREGATE value
// type — or nullptr when the awaited expression is not that shape, or T is
// not aggregate. One helper, returning the TypeRef rather than a bool, so the
// caller hands the SAME T to `decodeChannelItemWord` that the encoder boxed
// it for (#5305-ff2: a bool-only interface let the two halves be asked about
// the type separately).
//
// Non-null exactly when the awaited result must be unboxed from the cell the
// Send encoded (see encodeChannelItemWord): the runtime completes the Receive
// task with the ONE ptr-sized item word, and for an aggregate that word is a
// cell pointer rather than the value's bytes. The shape test mirrors
// `isChannelReceiveInitializer` (LlvmBackend_Setup.cpp) — the same
// `MemberAccessExpr(Receive)` on a builtin `Channel` receiver, asked of the
// awaited EXPRESSION rather than of a LocalDecl's initializer. Every other
// `Task<T>` producer stores the value itself, so the by-value read stays right
// for all of them.
const sema::TypeRef* Emitter::channelReceiveAggregateElementTy(
    const ast::Expr* e) {
    auto* call = dynamic_cast<const ast::CallExpr*>(e);
    if (!call || !call->callee || !call->args.empty()) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || !ma->target || ma->member != "Receive") return nullptr;
    auto* recvTy = ctx_.exprType(*ma->target);
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::Named ||
        builtinTypeName(recvTy) != "Channel" || recvTy->genericArgs.empty())
        return nullptr;
    return sema::isAggregateChannelElement(recvTy->genericArgs[0])
               ? recvTy->genericArgs[0]
               : nullptr;
}

bool Emitter::channelReceiveHasAggregateElement(const ast::Expr* e) {
    return channelReceiveAggregateElementTy(e) != nullptr;
}


// #5305 / §30.14 (v0.313) / §30.15 / #5305-ff2: the `ReceiveAll()` twin of
// channelReceiveAggregateElementTy — the element TypeRef T of a
// `Channel<T>.ReceiveAll()` call on an AGGREGATE-ELEMENT channel (the
// `await for` drain form stdlib §6.9 documents, "await for var item in
// inbox.ReceiveAll() do … end;"), or nullptr.
//
// Non-null exactly when the enumerator's yielded element must be unboxed from
// the cell the Send encoded (see encodeChannelItemWord). §30.15 requires the
// drain to yield "each item with `Receive`'s transfer semantics" for
// `IAsyncEnumerable<T>` (the value-typed form), so this is NOT a deferred
// case: without the unbox the drain stores the cell ADDRESS into the loop
// variable — valid IR, silently wrong values. The shape test mirrors
// `channelReceiveAggregateElementTy` above, asked of the `await for`
// iterable; every other vtable-backed async enumerable produces its element
// BY VALUE through slot 3 and must keep reading it that way.
const sema::TypeRef* Emitter::channelDrainAggregateElementTy(
    const ast::Expr* e) {
    auto* call = dynamic_cast<const ast::CallExpr*>(e);
    if (!call || !call->callee || !call->args.empty()) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || !ma->target || ma->member != "ReceiveAll") return nullptr;
    auto* recvTy = ctx_.exprType(*ma->target);
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::Named ||
        builtinTypeName(recvTy) != "Channel" || recvTy->genericArgs.empty())
        return nullptr;
    return sema::isAggregateChannelElement(recvTy->genericArgs[0])
               ? recvTy->genericArgs[0]
               : nullptr;
}

bool Emitter::channelDrainHasAggregateElement(const ast::Expr* e) {
    return channelDrainAggregateElementTy(e) != nullptr;
}


llvm::Value* Emitter::lowerAwait(const ast::UnaryExpr& un) {
    // Defensive: `await` outside an async state machine is rejected by sema; if
    // we somehow reach here without the async frame live, produce nothing.
    // §30.7: an async iterator (AsyncYield) also lowers `await` suspend points
    // in its MoveNextAsync resume function, so both kinds are valid here.
    if ((smKind_ != SuspendKind::Await && smKind_ != SuspendKind::AsyncYield) ||
        !smStateStruct_ || !smSelf_ || !asyncResumeFn_)
        return nullptr;
    if (!un.operand) return nullptr;

    // Lower the operand to the awaited task pointer.
    llvm::Value* task = lowerExpr(*un.operand);
    if (!task) return nullptr;

    // The await result type (§30.3 / §30.5): T for Task<T>/OwningTask<T>, or
    // unit for `await Task`. sema set this on the UnaryExpr.
    llvm::Type* resultTy = nullptr;
    if (auto* rt = ctx_.exprType(un)) {
        if (rt->kind != sema::TypeRef::Kind::Unit)
            resultTy = lowerTypeRef(rt);
    }

    // §30.5: reclaim the awaited task at the await site when its operand is an
    // anonymous producer result (`await Producer()`) — a single-use task with no
    // other owner. A task bound to a local is left to its binder's disposal.
    // §30.5 / #1332 (v0.162): if this await is a Pattern A chained return
    // (asyncChainedReturn_ set by lowerStmt for `return await <call>` with a
    // pointer result type), do NOT free the source task — lowerStmt will chain
    // it to the outer task after the await completes.
    bool freeTaskAfter =
        dynamic_cast<const ast::CallExpr*>(un.operand.get()) != nullptr &&
        !asyncChainedReturn_;
    // §28.3 / #1250: for a BOUND OwningTask<T:class> await, null the result buffer
    // after loading so bz_tcs_dispose_owned_result (called at TCS disposal) sees no
    // result and skips the dispose — preventing a double-free of the caller-owned obj.
    // Only fires for OwningTask (not plain Task) with a ClassOwned element type.
    bool takeResultAfter = false;
    // §30.5 (v0.162 / #1352): OwningTask single-consumer tracking. After the first
    // await (success or fault), mark the task as spent so a second await raises
    // InvalidOperationException. Only fires for BOUND OwningTask (!freeTaskAfter):
    // an anonymous inline `await Producer()` (freeTaskAfter=true) is freed
    // immediately after the first await, so no second await is possible and
    // calling mark_spent after free would be UAF. Plain Task<T> is re-awaitable
    // and must NOT be marked spent.
    bool markSpentAfter = false;
    {
        const sema::TypeRef* taskTy = ctx_.exprType(*un.operand);
        bool isOwnedTask = (taskTy && taskTy->kind == sema::TypeRef::Kind::Named &&
            !taskTy->declaration && taskTy->astNode && taskTy->astNode->name &&
            !taskTy->astNode->name->parts.empty() &&
            taskTy->headName() == "OwningTask");
        bool isPlainTask = (taskTy && taskTy->kind == sema::TypeRef::Kind::Named &&
            !taskTy->declaration && taskTy->astNode && taskTy->astNode->name &&
            !taskTy->astNode->name->parts.empty() &&
            taskTy->headName() == "Task");
        if (isOwnedTask && !freeTaskAfter) {
            markSpentAfter = true;
            if (!taskTy->genericArgs.empty() && taskTy->genericArgs[0]) {
                takeResultAfter =
                    (elementPolicyFor(taskTy->genericArgs[0], /*owningFamily=*/true).cat ==
                     ElementPolicy::Category::ClassOwned);
            }
        }
        // fix #4462 (§30.5 Pattern A, §30.6, v0.306): for a BOUND plain
        // `Task<T:class>` await in a CONSUMING binding (`using var x := await
        // t;`), set `takeResultAfter` so the existing post-await
        // `bz_task_take_result(t, 0)` clears the task's result slot. The
        // producer-side kind-1 disposer then sees `task->result == nullptr`
        // and skips the dispose at task scope end — closing the UAF where the
        // consumer's `x` already disposed the value and the task's kind-1
        // disposer (attached by `emitAsyncPatternAResultDecision`'s kind-2
        // chained arm when the producer's body is `return await
        // Task.FromOwnedResult(new X)`) would dispose the same freed value a
        // second time. Mirror of the OwningTask arm above, gated on the
        // emitter-wide `awaitConsumesPlainTaskResult_` flag set by
        // `lowerLocalDecl` ONLY when this await is the init of a `using var`
        // LocalDecl (a non-consuming binding `var x := await t;` leaves the
        // slot populated so the disposer still fires and disposes the class
        // value once at task scope end, which is the existing Pattern A
        // borrow-correctness contract). `markSpentAfter` is NOT set here:
        // plain `Task<T>` is re-awaitable per §30.4 (#854) and the existing
        // borrow-iteration `var a := await t; var b := await t;` shape must
        // keep working.
        else if (isPlainTask && !freeTaskAfter && awaitConsumesPlainTaskResult_) {
            if (!taskTy->genericArgs.empty() && taskTy->genericArgs[0]) {
                takeResultAfter =
                    (elementPolicyFor(taskTy->genericArgs[0], /*owningFamily=*/true).cat ==
                     ElementPolicy::Category::ClassOwned);
            }
        }
    }
    // fix #4189 (§30.5 "Disposing an unconsumed OwningTask<T>", v0.298):
    // `takeResultAfter` also fires for a §30.5 CHAINED-RETURN's own inner
    // await (`return await f()` where `f()`'s static type is OwningTask —
    // `asyncChainedReturn_` is true here PRECISELY because the operand is a
    // CallExpr and this await sits under an active chained return, per
    // `freeTaskAfter`'s own `!asyncChainedReturn_` guard above). In THAT
    // shape the value this await extracts is immediately handed BACK to the
    // ENCLOSING body's own `emitAsyncPatternAResultDecision`, which chains
    // the enclosing task onto `f`'s task and asks
    // `bz_task_needs_caller_disposal` whether IT must attach its own
    // disposer — a decision that reads `f`'s task's `chained_source` and
    // (transitively, once the whole tree is freed) that source's own
    // `result` field. Draining `f`'s WHOLE upstream chain here, before that
    // decision runs, would silently answer it wrong (every upstream hop's
    // `result` already null) and leak the value instead of disposing it —
    // measured: `using_var_direct_closure_chain_double_free_4162_test.cpp`'s
    // own `routed_through_async_method_control_clean_30_5` control (and
    // three sibling #4159/#4118/#3960 controls exercising the same
    // "intermediate async method" idiom) regressed from a clean disposal to
    // a leak when this fix's chain-drain first shipped unconditionally.
    //
    // So: only drain the chain when this await's extracted value is NOT
    // about to be re-chained by an active enclosing chained return — i.e.
    // exactly the #4189 shape (`using var w := await outer;`, a plain bound
    // local with no further task-wrapping of its own). `asyncChainedReturn_`
    // is exactly that discriminator: true means "my caller is about to
    // re-chain onto the task I'm awaiting", false means "this extraction is
    // terminal". Computed here (not read again inside emitAwaitSuspend's
    // body) because nothing between here and the emitAwaitSuspend call below
    // writes `asyncChainedReturn_`, and passing it as an explicit parameter
    // — rather than re-reading emitter state deep inside a shared, nested
    // emission helper — avoids exactly the "reads possibly-stale emitter
    // state" hazard CLAUDE.md §6/§7 warn about.
    bool drainChainOnTake = takeResultAfter && !asyncChainedReturn_;
    // fix #3070 / §30.5 + §28.3 *Unbound owned temporaries* (v0.249): when the
    // anonymous producer's task is Pattern A `Task<T>` for a class (or intrinsic
    // collection) T, the awaited value is a BORROW of the task's result and
    // bz_task_free cascades into the per-`T` result disposer (#1503) — so freeing
    // at the await destroys the borrow §30.5 says is live "for the duration of
    // the call". Defer that reclaim to K8's full-expression boundary.
    //
    // The predicate is patternAResultDisposerFor itself, not a re-derivation of
    // it: it is the ONE place that decides "disposing this task disposes its
    // result", and asking it directly is what keeps the two sides from drifting
    // apart (the same drift that made the original comment here — "the value and
    // the task's freed result buffer do not alias afterwards" — true for `int`
    // and false for a class from #1503 onward).
    bool deferTaskFree = false;
    if (freeTaskAfter && resultTy)
        deferTaskFree =
            patternAResultDisposerFor(ctx_.exprType(*un.operand)) != nullptr;
    // fix #2750 / §30.5 Pattern A kind 2 chained return (v0.240): on the
    // SUCCESS path, lowerStmt chains the source task to the outer task via
    // bz_task_set_chained (so its destructor frees it transitively). The FAULT
    // path never reaches that code (control diverts to unwindBB() before any
    // return-statement lowering runs), so the source task leaks. Reclaim it
    // on the fault path. Only fires for the ANONYMOUS PRODUCER row
    // (CallExpr operand — a fresh `Producer()` result with no other owner).
    // The owned-LOCAL row (chainedReturnOwnedTaskSource) is reclaimed by
    // emitUnwindDisposals on the unwind edge; the owned-PARAMETER row
    // (chainedReturnOwnedTaskParamSource) by emitAsyncOwnedParamAutoDispose.
    // Reclaiming those rows here would double-free.
    bool freeOnFault = asyncChainedReturn_ &&
        dynamic_cast<const ast::CallExpr*>(un.operand.get()) != nullptr;
    // fix #3622 (§21.5 for-statement / §29.2 / §30.5 / §28.3, v0.286): a
    // for-in's iterable is itself a §29.2 SCOPE-BOUND consumer — the
    // desugaring binds it to `using var __source`, disposed at the LOOP's own
    // scope end, not at the iterable sub-expression's own K8 full-expression
    // boundary (LlvmBackend_Exprs.cpp's lowerExpr wrapper flushes
    // `awaitedTaskTemps_` the moment `for`'s SOURCE finishes lowering — before
    // the loop body ever runs). §30.5's "disposed at the expression's end,
    // after every use of the borrow" therefore does NOT hold for `for x in
    // (await Producer()) do ... end`: the borrow's uses (the loop body) live
    // OUTSIDE that boundary. Flushing there anyway frees the awaited task —
    // and, via its Pattern A result_disposer (#1503), the borrowed
    // class/collection result WITH it — before the loop reads it.
    //
    // MEASURED (with only #3622's ForStmt::iterable counting fix applied, no
    // lowering fix): `for var x in (await GetArr()) do total := total + x;
    // end;` (GetArr returns Task<Array<int>>, [1,2,3]) — 8 runs, `timeout
    // 10`: 3x SIGSEGV (exit 139), 5x silent WRONG VALUE (exit 0, not the
    // correct 6) — a heap-use-after-free race on the array, freed the instant
    // the K8 boundary fires, exactly matching #3070's own pre-fix symptom for
    // the "used beyond the confining expression" shape.
    //
    // `deferredRecvScopeBoundInit_` (fix #3377) already carries exactly "the
    // for-in iterable currently being lowered" (also `using var`
    // initializers, which are equally scope-bound and unaffected here since
    // their own borrow is confined to the `using var`'s own scope already).
    // Reusing it — rather than adding a second, narrower "am I inside a
    // for-loop's source" predicate — is CLAUDE.md §6: extend the existing
    // authority. `forEachAwaitSite` (fix #3587) is the shared both-sources
    // await-site walk; using it to test membership (rather than a fresh
    // dynamic_cast chain) keeps this from becoming a third copy of that walk.
    // The result: `deferTaskFree` awaits inside a for-loop's SOURCE keep
    // their `disposeStack_` scope-end reclaim (registerAwaitedTaskTemp's
    // first half — never skipped) but skip the premature K8-boundary flush;
    // the loop's own enclosing block scope, which by construction contains
    // the whole for-statement (source AND body), reclaims the task — and,
    // through it, the borrowed result — no earlier than the loop finishes.
    // Never applies to a for-loop's BODY (a disjoint AST subtree the walk
    // below does not visit), so per-iteration K8 semantics there (§30.5
    // "loop_body_reclaims_per_iteration") are untouched.
    bool deferToScopeOnly = false;
    if (deferTaskFree && deferredRecvScopeBoundInit_) {
        bezel::common::forEachAwaitSite(
            deferredRecvScopeBoundInit_,
            [&](const ast::UnaryExpr* ue) {
                if (ue == &un) deferToScopeOnly = true;
            });
    }
    // #5305 / §30.14 (v0.313) / §30.15 / #5305-ff2: an AGGREGATE channel
    // element arrives through `await ch.Receive()` as the cell POINTER the Send
    // encoded, not as the value's own bytes — `Task<T>`'s result buffer holds
    // the one ptr-sized word `bz_channel_send` wrote (see
    // encodeChannelItemWord). Without this the by-value `await.result` load
    // read the CELL ADDRESS as the record's bytes: valid IR, silently wrong
    // value. Only the channel-Receive shape can carry that word (every other
    // Task<T> producer stores the value itself), so the test is on the awaited
    // operand, exactly like isChannelReceiveInitializer above matches the
    // LocalDecl form. #5305-ff2: the element TypeRef T travels with the flag,
    // so the decode below asks `sema::isAggregateChannelElement` about the very
    // same T the encoder boxed for.
    const sema::TypeRef* resultBoxedTy =
        channelReceiveAggregateElementTy(un.operand.get());
    // fix #8743: an `Object` result may be a function value the task holds a
    // reference to; record its read (see objectAwaitResultReads_).
    pendingObjectAwaitRead_ =
        !resultBoxedTy && isPlainObjectRef(ctx_.exprType(un));
    // #9543 lane D: a SHARING read (see sharedObjectAwaitReadSlot). Whether
    // the task is freed right after the read (an anonymous producer), at the
    // K8 boundary or at a local's scope end makes no difference: the reader's
    // reference is its own.
    pendingObjectAwaitShareSlot_ =
        (pendingObjectAwaitRead_ && !takeResultAfter && resultTy &&
         resultTy->isPointerTy())
            ? sharedObjectAwaitReadSlot(un)
            : nullptr;
    // §30.3 / §28.9 (v0.361): a `Task<string>` result is a RUNTIME-MANAGED
    // reference whose task-side reference is given back at the task's
    // teardown, so the AWAIT takes a reference of its OWN before the task can
    // be freed below (the string twin of the function-value sharing read).
    //
    // §30.5 kind 2 / kind 3 (v0.362): a CHAINED or BORROWED `return await
    // <source>;` is the exception. There the outer task's result slot holds a
    // BORROW THROUGH THE SOURCE TASK (§30.5: "the outer task's result slot
    // records a borrow through the source task"), and the source task is NOT
    // freed at the await (asyncChainedReturn_ suppresses the immediate free;
    // the source is chained into the outer task and freed with it). So the
    // source's own reference keeps the value alive until the outer task's
    // teardown, and the await needs no reference of its own — taking one
    // would strand it (the outer task's slot owns nothing to give it back:
    // MEASURED, fix-forward of #10771: `return await <Task<string>>;` leaked
    // one string per call — 70 B / 4 allocations over two calls).
    {
        const sema::TypeRef* awaitedTy = ctx_.exprType(un);
        pendingStringAwaitShare_ =
            !resultBoxedTy && awaitedTy &&
            awaitedTy->kind == sema::TypeRef::Kind::Primitive &&
            awaitedTy->primitive == sema::PrimitiveType::String &&
            !awaitedTy->nullable &&
            !asyncChainedReturn_ && !asyncBorrowedReturn_;
    }
    return emitAwaitSuspend(task, resultTy, freeTaskAfter, takeResultAfter,
                            markSpentAfter, deferTaskFree, freeOnFault,
                            /*onFault=*/{}, deferToScopeOnly, drainChainOnTake,
                            resultBoxedTy);
}


// §30.2 / §30.7: the reusable await suspend mechanism — shared by `lowerAwait`
// (an `await <task>` expression) and the `await for` desugaring (each iteration
// awaits the enumerator's MoveNextAsync() task). `task` is the awaited task
// pointer; `resultTy` is the lowered await-result type (null for a no-value
// `await Task`); `freeTaskAfter` reclaims the task once its result is read (true
// for anonymous single-use producers, e.g. `await Producer()` or a per-advance
// MoveNextAsync task). Emits the already-done fast path inline and the slow path
// that registers the resume continuation + returns; the resume / fast-path
// convergence reads the result and re-raises a faulted task (§30.9).
llvm::Value* Emitter::emitAwaitSuspend(llvm::Value* task, llvm::Type* resultTy,
                                       bool freeTaskAfter, bool takeResultAfter,
                                       bool markSpentAfter,
                                       bool deferTaskFree,
                                       bool freeOnFault,
                                       const std::function<void()>& onFault,
                                       bool deferToScopeOnly,
                                       bool drainChainOnTake,
                                       const sema::TypeRef* resultBoxedTy,
                                       const std::function<void(llvm::Value*)>&
                                           faultTail) {
    // fix #8743: read and reset before anything else can lower an await.
    const bool recordObjectRead = pendingObjectAwaitRead_;
    pendingObjectAwaitRead_ = false;
    // §30.3 / §28.9 (v0.361): the `Task<string>` sharing read — see
    // lowerAwait's pendingStringAwaitShare_.
    const bool stringShare = pendingStringAwaitShare_;
    pendingStringAwaitShare_ = false;
    // #9543 lane D: see sharedObjectAwaitReadSlot.
    llvm::AllocaInst* const shareSlot =
        recordObjectRead ? pendingObjectAwaitShareSlot_ : nullptr;
    pendingObjectAwaitShareSlot_ = nullptr;
    if (!task) return nullptr;

    // Store the awaited task into the frame's pending-task slot so the resumed
    // state can read its result (the local `task` value does not survive a
    // suspend).
    llvm::Value* pendField =
        builder_.CreateStructGEP(smStateStruct_, smSelf_, asyncPendingTaskField_);
    builder_.CreateStore(task, pendField);

    // Spill all suspend-locals into the frame BEFORE the fast/slow branch, so
    // the frame is the canonical store across the await boundary on BOTH paths.
    // The resume block (the convergence point) restores from the frame
    // unconditionally; if the fast path skipped this spill, that restore would
    // clobber the live alloca with the frame's stale (zero) value. (This is the
    // analogue of the yield handler's pre-yield spill, but here it must precede
    // the already-done fast path too.)
    for (auto& [allocaSlot, fieldIdx] : smSpillsInFrameOrder()) {  // fix #3504
        llvm::Value* fptr =
            builder_.CreateStructGEP(smStateStruct_, smSelf_, fieldIdx);
        llvm::Value* curVal =
            builder_.CreateLoad(allocaSlot->getAllocatedType(), allocaSlot);
        builder_.CreateStore(curVal, fptr);
    }

    // Allocate the next state block — both the already-done fast path and the
    // resumed continuation converge here to read the result (§30.2).
    unsigned nextState = ++smNextSuspendState_;
    llvm::BasicBlock* resumeBB = nullptr;
    if (nextState < smStateBBs_.size()) {
        resumeBB = smStateBBs_[nextState];
    } else {
        resumeBB = llvm::BasicBlock::Create(llvm_, "await.resume", currentFn_);
        // fix #7527 (§28.12 / §30.2, v0.350): countAwaits pre-allocates ONE
        // state per `await using var` (and per `await`), but an `await using`
        // scope-end `await DisposeAsync()` is lowered once per EXIT EDGE of the
        // scope (each `return`, then the fall-off), so a body with an untaken
        // early `return` allocates one more state than was counted. The block
        // made here had no case in the resume switch, so a continuation
        // registered for that state landed on the switch default and the task
        // never completed (the hang after both DisposeAsync calls). Give every
        // state allocated past the counted ones its case, so the dispatch
        // cannot be out of step with the emission count.
        if (smResumeSwitch_ &&
            smResumeSwitch_->getFunction() == currentFn_ &&
            nextState == smStateBBs_.size()) {
            smResumeSwitch_->addCase(builder_.getInt32((int)nextState),
                                     resumeBB);
            smStateBBs_.push_back(resumeBB);
        }
    }

    // Fast path test: bz_task_is_done(task)?
    auto* isDoneFn = runtime_.declare("bz_task_is_done", i1(), {ptrTy()});
    llvm::Value* done = builder_.CreateCall(isDoneFn, {task}, "await.done");

    auto* suspendBB = llvm::BasicBlock::Create(llvm_, "await.suspend", currentFn_);
    builder_.CreateCondBr(done, resumeBB, suspendBB);

    // --- Suspend path (§30.2: the task is running) ---
    builder_.SetInsertPoint(suspendBB);
    // Record the resume state index, register the continuation, and return.
    builder_.CreateStore(builder_.getInt32((int)nextState), smStateGEP_);
    auto* thenFn = runtime_.declare("bz_task_then", llvm::Type::getVoidTy(llvm_),
                                    {ptrTy(), ptrTy(), ptrTy()});
    builder_.CreateCall(thenFn, {task, asyncResumeFn_, smSelf_});
    builder_.CreateRetVoid();

    // --- Resume / fast-path convergence: read the result (§30.2) ---
    builder_.SetInsertPoint(resumeBB);
    // Restore all suspend-locals from the frame (they were spilled above; on the
    // fast path they are simply re-loaded with the same values).
    for (auto& [allocaSlot, fieldIdx] : smSpillsInFrameOrder()) {  // fix #3504
        llvm::Value* fptr =
            builder_.CreateStructGEP(smStateStruct_, smSelf_, fieldIdx);
        llvm::Value* savedVal =
            builder_.CreateLoad(allocaSlot->getAllocatedType(), fptr);
        builder_.CreateStore(savedVal, allocaSlot);
    }
    // Reload the awaited task from the pending slot.
    llvm::Value* awaitedTask =
        builder_.CreateLoad(ptrTy(), builder_.CreateStructGEP(
                                         smStateStruct_, smSelf_,
                                         asyncPendingTaskField_));

    // §30.5 (v0.162 / #1352): OwningTask single-consumer guard — if a SECOND await
    // is attempted on a spent OwningTask (one already consumed on any path, including
    // a faulted/cancelled first await), raise InvalidOperationException instead of
    // reading freed or stale memory. markSpentAfter is true only for OwningTask.
    if (markSpentAfter) {
        auto* isSpentFn = runtime_.declare("bz_task_is_spent", i1(), {ptrTy()});
        llvm::Value* spent =
            builder_.CreateCall(isSpentFn, {awaitedTask}, "await.spent");
        // emitGuardThrow splits the block: true branch throws IOE + unwinds;
        // the insert point is left at the continuation (false branch).
        emitGuardThrow(spent, "InvalidOperationException");
    }

    // §30.9: awaiting a faulted task RE-RAISES the original exception "with the
    // original stack trace preserved" (spec §30.9). The state machine routes this
    // re-raise through the SAME unwind machinery a synchronous `throw` uses:
    // restore the awaited task's exception object into the bz$exc global, run the
    // intervening unwind disposals, and branch to the current unwindTarget_.
    //   - Inside a try BODY, unwindTarget_ is the try's catch.dispatch, so the
    //     fault is CAUGHT by the enclosing catch (and the finally runs) — §31.2.
    //   - Outside any try, unwindTarget_ is the resume function's async.fault
    //     boundary, which completes THIS outer task with the same exception
    //     object (bz_task_complete_error_obj) so the next awaiter re-raises it in
    //     turn; at the top (async Main) the process exits non-zero (§33.3).
    // Carrying the exception OBJECT (not just a message) lets a type-specific
    // catch arm match it (emitIsA needs the real object). Emitted unconditionally
    // so `await Task` (no value) re-raises a fault too.
    {
        auto* isErrFn = runtime_.declare("bz_task_is_error", i1(), {ptrTy()});
        llvm::Value* faulted =
            builder_.CreateCall(isErrFn, {awaitedTask}, "await.faulted");
        auto* faultBB = llvm::BasicBlock::Create(llvm_, "await.fault", currentFn_);
        auto* okBB = llvm::BasicBlock::Create(llvm_, "await.ok", currentFn_);
        builder_.CreateCondBr(faulted, faultBB, okBB);

        builder_.SetInsertPoint(faultBB);
        // Restore the awaited task's exception object into the in-flight slot.
        // The object is a Bezel heap exception independent of the task's own
        // buffers, so freeing the task below does not free it.
        auto* errObjFn = runtime_.declare("bz_task_error_obj", ptrTy(), {ptrTy()});
        llvm::Value* excObj =
            builder_.CreateCall(errObjFn, {awaitedTask}, "await.errobj");
        // §31.2 (v0.357) "The chain is per raise, not per instance": this is
        // the OWNER's re-raise of a task-owned fault into the in-flight slot,
        // so a LATER re-raise clears its `SupersededChain` first — a
        // multi-awaited task's fault records only the supersessions of the
        // raise being reported. The task's first re-raise keeps the chain its
        // async body recorded (bz_task_fault_reraise_clear).
        builder_.CreateCall(
            runtime_.declare("bz_task_fault_reraise_clear",
                             llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}),
            {awaitedTask, excObj});
        builder_.CreateStore(excObj, emitExcSlot());
        // §30.4 / §30.9 (#854): for a BOUND task (freeTaskAfter == false — the task
        // outlives this await and may be awaited AGAIN, §30.4), the re-raised
        // error_obj is BORROWED from the task; the catch arm that handles it must
        // NOT reclaim it, or a SECOND `await t` re-reads a freed pointer (SIGSEGV).
        // Mark it so the caught-exception disposal skips a borrowed object. For an
        // ANONYMOUS producer (`await Producer()`, freeTaskAfter == true) the task is
        // single-use and freed just below — normally the handler-owns behavior (no
        // mark) applies, so the lone awaiter reclaims error_obj exactly once.
        //
        // §30.10 / #1529 EXCEPTION: an anonymous-producer WhenAll/WhenAll<T>
        // AGGREGATE never owns its fault at all — it only borrows a reference
        // from whichever input task produced it (spec §30.10: "an aggregate
        // task owns no fault of its own"). That input task is still alive and
        // will dispose the SAME exception object at its own, independent scope
        // end, so the catch arm here must NOT reclaim it either — mark it
        // borrowed regardless of freeTaskAfter. bz_task_fault_borrowed is false
        // for every ordinarily-faulted task (the common case), so this adds one
        // runtime check without changing behavior there.
        {
            llvm::Value* shouldMark;
            // fix #7943 (§30.9 / §30.5, v0.357): a chained return's anonymous
            // source (`return await Producer()`, freeOnFault) is reclaimed on
            // this very edge although freeTaskAfter is false — only the
            // success path chains it. It is consumed here exactly as a
            // freeTaskAfter task is, so its instance is handler-owned unless
            // the task itself carried it as a borrow. Marked unconditionally,
            // the instance read as task-owned with no task left to own it:
            // the frame's faulted task carried it as a borrow and nothing
            // ever disposed it.
            if (!freeTaskAfter && !freeOnFault) {
                shouldMark = builder_.getTrue();
            } else {
                auto* fbFn = runtime_.declare("bz_task_fault_borrowed",
                                              llvm::Type::getInt8Ty(llvm_), {ptrTy()});
                llvm::Value* fb = builder_.CreateCall(
                    fbFn, {awaitedTask}, "await.faultborrowed");
                shouldMark = builder_.CreateICmpNE(
                    fb, llvm::ConstantInt::get(llvm::Type::getInt8Ty(llvm_), 0));
            }
            auto* markBB = llvm::BasicBlock::Create(llvm_, "await.eo.mark",
                                                     currentFn_);
            auto* noMarkBB = llvm::BasicBlock::Create(llvm_, "await.eo.nomark",
                                                       currentFn_);
            builder_.CreateCondBr(shouldMark, markBB, noMarkBB);
            builder_.SetInsertPoint(markBB);
            auto* markFn = runtime_.declare("bz_mark_exc_borrowed",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(markFn, {excObj});
            builder_.CreateBr(noMarkBB);
            builder_.SetInsertPoint(noMarkBB);
        }
        // §30.5: reclaim the awaited task here when it is an anonymous producer
        // result (`await Producer()`) — a single-use task with no other owner.
        // bz_task_free frees the task struct + its result/message buffers but NOT
        // the exception object, which now lives on in bz$exc for the handler.
        if (freeTaskAfter) {
            auto* freeTaskFn = runtime_.declare("bz_task_free",
                                                llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(freeTaskFn, {awaitedTask});
        }
        // fix #2750 / §30.5 Pattern A kind 2 chained return (v0.240): when
        // this await is the operand of `return await Producer()` (the
        // anonymous-producer row of the chained-slot table), the SUCCESS path
        // chains the source task to the outer task via bz_task_set_chained in
        // lowerStmt (so the outer task's destructor frees it transitively).
        // The FAULT path never reaches that code — control diverts to
        // unwindBB() (catch.dispatch inside a try, or async.fault otherwise)
        // before any return-statement lowering runs — so the source task leaks
        // unless we reclaim it here. Use the same null-after-free guard
        // pattern as #2733's ffiBuffer arm: reload from the frame slot, check
        // for null, free and null the slot. Idempotence is required because
        // bz_task_set_chained (called only on the success path) is not
        // reachable from here — the null-check is defensive against any
        // future code path that might race this reclaim with another. For the
        // owned-LOCAL / owned-PARAMETER rows of the chained-slot table,
        // freeOnFault is false: emitUnwindDisposals (local) and
        // emitAsyncOwnedParamAutoDispose (parameter) reclaim on the unwind
        // edge, and reclaiming here would double-free.
        if (freeOnFault) {
            llvm::Value* pendField = builder_.CreateStructGEP(
                smStateStruct_, smSelf_, asyncPendingTaskField_);
            llvm::Value* tk = builder_.CreateLoad(
                ptrTy(), pendField, "chain.fault.src");
            llvm::Value* isNull = builder_.CreateICmpEQ(
                tk, llvm::ConstantPointerNull::get(ptrTy()));
            auto* frBB = llvm::BasicBlock::Create(
                llvm_, "chain.fault.free", currentFn_);
            auto* contBB = llvm::BasicBlock::Create(
                llvm_, "chain.fault.cont", currentFn_);
            builder_.CreateCondBr(isNull, contBB, frBB);
            builder_.SetInsertPoint(frBB);
            auto* freeTaskFn = runtime_.declare("bz_task_free",
                                                llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(freeTaskFn, {tk});
            // fix #2733 / §30.5 null-after-free: clear the slot so any future
            // load sees null (defensive — this slot has no live reader on the
            // fault path, but the guard costs nothing and matches the
            // ffiBuffer / awaitTaskTemp shapes).
            builder_.CreateStore(
                llvm::ConstantPointerNull::get(ptrTy()), pendField);
            builder_.CreateBr(contBB);
            builder_.SetInsertPoint(contBB);
        }
        // §30.5 (v0.162 / #1352): mark OwningTask spent BEFORE the unwind so any
        // catch arm that re-awaits the same variable gets IOE, not the re-raised
        // original exception. Applies on fault path regardless of freeTaskAfter.
        if (markSpentAfter) {
            auto* markSpentFn = runtime_.declare("bz_task_mark_spent",
                                                 llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(markSpentFn, {awaitedTask});
        }
        // fix #3494 / §28.12 step 2 (v0.283) — THE FAULT EDGE. Step 2 states,
        // verbatim: "This includes the fault edge: when `DisposeAsync` completes
        // by throwing, logical disposal is over — the runtime performs physical
        // reclamation, then the exception propagates from the await."
        //
        // `onFault` is that "performs physical reclamation, THEN": the awaiting
        // site's own fault-edge obligation, emitted BEFORE the general unwind
        // pass and before the branch to `unwindBB()`. It exists because this
        // block is where an awaited task's fault leaves the await — everything
        // the awaiting site emitted AFTER `emitAwaitSuspend` returns lives on
        // the `await.ok` edge and is unreachable from here. `await using`'s
        // §28.12 step 2 reclamation was exactly such code, so a throwing
        // `DisposeAsync` skipped it and the object was instead reclaimed by the
        // unwind pass below — through the SYNCHRONOUS fallback, destructor body
        // and all, which step 1 says `DisposeAsync` supersedes.
        //
        // A hook parameter rather than emitter state, deliberately: this is a
        // property of ONE await, so there is no `clear()`/save-restore contract
        // for a nested emission to get wrong (rules §13, issue 3505).
        // Empty for every other await; `emitTaskScopeDispose`'s await does not
        // use it (the runtime frees the scope on the fault edge and the slot is
        // already nulled). // per §28.12 step 2, #3494
        if (onFault) onFault();
        if (faultTail) {
            // fix #7629 + #7630 (§31.2 / §28.2, v0.350): an `await using`
            // disposal's fault edge — the caught-exception supersede and the
            // pass-position-aware unwind (emitAsyncDisposeFaultTail), which
            // also branches to the unwind target.
            faultTail(excObj);
        } else {
        // §28.3 / CG21: dispose the using-vars unwound between here and the
        // handler (a caught-exception entry is skipped — it stays in flight), the
        // same as emitThrowValue's synchronous-throw path, then branch to the
        // unwind target (catch.dispatch inside a try, or async.fault otherwise).
        emitUnwindDisposals();
        builder_.CreateBr(unwindBB());
        }

        builder_.SetInsertPoint(okBB);
    }

    // Read the result. bz_task_await_sync returns a pointer to the result buffer
    // (already-complete → returns immediately). For `await Task` (no value) the
    // result is unit; return a null placeholder.
    // #9543 lane D: a sharing read does not disown here; it takes the
    // reader's own reference right after the load (below).
    const bool sharingRead = shareSlot && resultTy && !resultBoxedTy;
    auto* awaitFn = sharingRead
                        ? runtime_.declare("bz_task_await_sync_unobserved", ptrTy(),
                                           {ptrTy()})
                        : runtime_.declare("bz_task_await_sync", ptrTy(), {ptrTy()});
    llvm::Value* result = nullptr;
    if (!resultTy) {
        // Drain to ensure completion ordering even with no value.
        builder_.CreateCall(awaitFn, {awaitedTask});
        result = llvm::ConstantPointerNull::get(ptrTy());
    } else {
        llvm::CallInst* resPtr =
            builder_.CreateCall(awaitFn, {awaitedTask}, "await.result.ptr");
        if (resultBoxedTy) {
            // #5305 / §30.15 / #5305-ff2: the awaited result is the channel
            // item WORD — a pointer to the cell holding a COPY of an aggregate
            // element. Load the value out of the cell and release the cell
            // here, where the receiver takes ownership (§30.15: the `Receive`
            // result is owned by the receiving domain). The scalar path below
            // is unchanged. `resultBoxedTy` is the element TypeRef T, so the
            // decode gates on `sema::isAggregateChannelElement(T)` — the same
            // predicate on the same T the encoder used.
            llvm::Value* cell =
                builder_.CreateLoad(ptrTy(), resPtr, "await.boxed.ptr");
            result = decodeChannelItemWord(cell, resultBoxedTy, resultTy,
                                           "await.boxed");
        } else {
            if (stringShare) {
                // §30.3 / §28.9 (v0.361): the awaited `string` is a
                // RUNTIME-MANAGED reference whose task-side reference the
                // task's teardown gives back — so the AWAITER takes a
                // reference of its OWN here, BEFORE the task can be freed
                // below (`freeTaskAfter`). Without it the teardown released
                // the string while the awaiter's own retain (the bind) had
                // not happened yet (MEASURED, issue #10771: a
                // heap-use-after-free in the awaiting resume).
                auto* shareFn = runtime_.declare("bz_task_share_str_result", ptrTy(),
                                                 {ptrTy()});
                result = builder_.CreateCall(shareFn, {awaitedTask},
                                             "await.result.share");
            } else {
                result = builder_.CreateLoad(resultTy, resPtr, "await.result");
            }
            // fix #8743 (§28.9 / §30.5, v0.359): see objectAwaitResultReads_.
            if (recordObjectRead && !sharingRead && resultTy->isPointerTy())
                objectAwaitResultReads_.emplace_back(
                    llvm::WeakTrackingVH(resPtr),
                    llvm::WeakTrackingVH(result));
            // #9543 lane D (§28.9 / §30.5, v0.361): the reader's own
            // reference, taken before anything below can free the task
            // (`freeTaskAfter`). The runtime retains iff the task itself
            // holds a reference to a function-value result, and disowns the
            // read otherwise (bz_task_share_fnval_result).
            if (sharingRead) {
                auto* shareFn = runtime_.declare("bz_task_share_fnval_result", ptrTy(),
                                                 {ptrTy()});
                llvm::Value* own = builder_.CreateCall(
                    shareFn, {awaitedTask}, "await.result.own");
                builder_.CreateStore(own, shareSlot);
            }
        }
        // The result is loaded BY VALUE into the await site before the task is
        // freed below, so the value (and the task's freed result buffer) do not
        // alias afterwards.
        //
        // ⚠ fix #3070 (§30.5 / §28.3, v0.249): that reasoning holds ONLY for a
        // value / `string` / runtime-managed result. For a Pattern A CLASS result
        // the loaded "value" IS the heap pointer, and since #1503 bz_task_free
        // cascades into the per-`T` result disposer and frees the pointee — so
        // the load does NOT decouple them. `deferTaskFree` is exactly that row,
        // and moves the reclaim to the K8 boundary below.
        // §28.3 / #1250: for a BOUND OwningTask<T:class> await, null the result
        // buffer after loading (consumed-tracking). bz_tcs_dispose_owned_result
        // checks task->result; a null here tells it the result was already taken.
        if (takeResultAfter) {
            auto* takeResultFn = runtime_.declare(
                "bz_task_take_result", llvm::Type::getVoidTy(llvm_),
                {ptrTy(), llvm::Type::getInt8Ty(llvm_)});
            llvm::Value* drainArg = llvm::ConstantInt::get(
                llvm::Type::getInt8Ty(llvm_), drainChainOnTake ? 1 : 0);
            builder_.CreateCall(takeResultFn, {awaitedTask, drainArg});
        }
    }
    // §30.5 (v0.162 / #1352): mark OwningTask spent after successful result
    // consumption so a second await gets IOE (spend-on-all-edges, not just fault).
    if (markSpentAfter) {
        auto* markSpentFn = runtime_.declare("bz_task_mark_spent",
                                             llvm::Type::getVoidTy(llvm_), {ptrTy()});
        builder_.CreateCall(markSpentFn, {awaitedTask});
    }
    // §30.5 (minimal): reclaim the awaited task when its operand is an anonymous
    // producer result (`await Producer()`) — a single-use task with no other
    // owner. A task bound to a local (`await t`, `using var t := ...`) is left to
    // its binder's disposal (the using-var / §30.5 disposal path), so we do NOT
    // free it here (that would double-free). This keeps the common
    // `await SomeAsyncCall()` chain leak-clean without risking the bound-task
    // case. (Multi-await Pattern A on a class-typed Task<T> is deferred; the
    // value-typed minimal cut's anonymous producer results are single-consumer.)
    if (freeTaskAfter) {
        if (deferTaskFree) {
            // fix #3070 / §30.5 + §28.3 (v0.249): a Pattern A class-typed result.
            // The await produced a BORROW of it, and §30.5 says the temporary
            // "is then disposed at the expression's end, AFTER EVERY USE of the
            // borrow". Park the task pointer in a slot, register the reclaim on
            // the cleanup stack (exception edge + backstop) and queue it for the
            // K8 boundary, exactly as registerFfiExprTemp does for an FFI buffer
            // temporary. The slot is frame-spilled because a LATER await in the
            // SAME full expression (`Use2(await P(), await Q())`) suspends
            // between the store here and the boundary read, and a resume may run
            // on a different thread's stack (§30.13).
            // fix #3622 (§21.5 / §29.2 / §30.5, v0.286): `deferToScopeOnly`
            // (set for an await inside a for-loop's iterable — see this
            // function's header comment) still parks the slot and still
            // registers the disposeStack_ scope-end reclaim below; it only
            // withholds the K8-boundary queue entry, so the borrow survives
            // past the source expression's own boundary for the loop body to
            // read.
            llvm::AllocaInst* taskSlot = entryAlloca(ptrTy());
            builder_.CreateStore(awaitedTask, taskSlot);
            registerAwaitedTaskTemp(taskSlot, deferToScopeOnly);
            if (smStateStruct_) keepSlotInFrame(taskSlot);
        } else {
            auto* freeTaskFn = runtime_.declare("bz_task_free",
                                                llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(freeTaskFn, {awaitedTask});
        }
    }
    return result;
}


// fix #3070 / §30.5 + §28.3 *Unbound owned temporaries* (v0.249): record an
// awaited Pattern A task temporary at its await's success edge. The two halves
// mirror registerFfiExprTemp (LlvmBackend_Calls.cpp) exactly, for the same two
// reasons:
//
// (1) An `awaitedTaskTemp` Disposal is pushed onto disposeStack_.back(). §28.3:
//     "every already-produced, not-yet-consumed unbound owned temporary is
//     disposed during unwinding … each temporary's disposal is established at
//     its production, so the pass runs in reverse order of production on the
//     establishment-ordered cleanup stack". That covers the exception edge — a
//     LATER operand of the same full expression that throws (`Use2(await P(),
//     Thrower())`) now reclaims this task instead of leaking it — and doubles as
//     the conservative backstop if no boundary flush ever reaches the temp: the
//     task is then freed at its own scope end, later than §28.3's boundary but
//     never earlier, so a bounded over-live and never a use-after-free.
//
// (2) The temp is queued for the next full-expression boundary, where
//     flushAwaitedTaskTemps frees it and NULLS the slot — after which the entry
//     from (1) is a null-guarded no-op on every subsequent edge.
//
// fix #3622 (§21.5 / §29.2 / §30.5, v0.286): `deferToScopeOnly=true` skips
// step (2) — the temp is registered ONLY on disposeStack_, so it is reclaimed
// no earlier than its enclosing scope ends, never at a K8 boundary that
// precedes the borrow's actual uses (a for-loop's iterable position; see
// emitAwaitSuspend's header comment). Step (1) always runs regardless, so the
// exception-edge and scope-end reclaim are unaffected either way.
void Emitter::registerAwaitedTaskTemp(llvm::AllocaInst* slot,
                                      bool deferToScopeOnly) {
    if (!slot) return;
    if (!disposeStack_.empty()) {
        Disposal d{slot, nullptr};
        d.awaitedTaskTemp = true;
        disposeStack_.back().push_back(d);
    }
    if (deferToScopeOnly) return;
    awaitedTaskTemps_.push_back({slot, currentFn_});
}

// fix #3070 / §30.5 + §28.3 (v0.249): the K8 full-expression boundary discharge,
// called from lowerExpr alongside flushFfiExprTemps once the whole full
// expression has been lowered — "after every use of it within that expression
// has completed", which is precisely where §30.5 puts the task's disposal for
// `Process(await Producer())`.
void Emitter::flushAwaitedTaskTemps() {
    llvm::BasicBlock* bb = builder_.GetInsertBlock();
    bool live = currentFn_ && bb && !terminatorOrNull(bb);
    std::vector<AwaitedTaskTemp> keep;
    for (const auto& t : awaitedTaskTemps_) {
        // Never emit against another function's alloca, and never DROP such an
        // entry either — it belongs to the enclosing boundary and merely passed
        // through while a nested function body was being emitted (the identical
        // retain flushFfiExprTemps documents).
        if (t.fn != currentFn_) { keep.push_back(t); continue; }
        // Diverged (the full expression threw): the unwind edge's disposeStack_
        // walk already reclaimed this via entry (1), and emitting after a
        // terminator would be invalid IR. Drop without emitting.
        if (!live) continue;
        llvm::Value* tk = builder_.CreateLoad(ptrTy(), t.slot, "awaittmp.load");
        llvm::Value* isNull = builder_.CreateICmpEQ(
            tk, llvm::ConstantPointerNull::get(ptrTy()));
        auto* frBB = llvm::BasicBlock::Create(llvm_, "awaittmp.free", currentFn_);
        auto* contBB = llvm::BasicBlock::Create(llvm_, "awaittmp.cont", currentFn_);
        builder_.CreateCondBr(isNull, contBB, frBB);
        builder_.SetInsertPoint(frBB);
        auto* freeTaskFn = runtime_.declare("bz_task_free", llvm::Type::getVoidTy(llvm_),
                                            {ptrTy()});
        builder_.CreateCall(freeTaskFn, {tk});
        builder_.CreateBr(contBB);
        builder_.SetInsertPoint(contBB);
        // Discharge: the disposeStack_ entry established at production stays
        // registered but now loads null, so scope end / return / unwind are all
        // no-ops. This is also what makes a LOOP correct — the slot is one
        // entry-block alloca reused by every iteration, and each iteration's
        // flush re-arms it.
        builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), t.slot);
    }
    awaitedTaskTemps_.swap(keep);
}


// §30.2 / §30.13 (#438 + #439-followup): repair SSA dominance in a resume
// function, moving the offending cross-suspend temporaries into the HEAP FRAME
// so they survive a REAL cross-thread suspend.
//
// After the body is lowered, every value computed before a suspend and used in a
// resume block (the dispatch switch / loop back-edge re-enters those blocks)
// must not assume its def dominates the use ("instruction does not dominate all
// uses"). Named locals already round-trip through the frame (smAllocaToField_);
// the remaining offenders are anonymous temporaries — e.g. the left operand of
// `total + await f()` loaded before the await, used after.
//
// We demote every register whose def fails to dominate a use (DemoteRegToStack),
// and every PHI with a mismatched incoming edge (DemotePHIToStack), iterating to
// a fixpoint (a demote can expose a new offender when one demoted value fed
// another). Each demotion creates a function-local stack alloca. A plain stack
// slot is WRONG across a real thread hop: the resume runs on a worker thread
// with a fresh stack, so the slot holding the pre-suspend value is garbage. We
// therefore PROMOTE every demoted slot into the heap state-machine frame: a
// SEPARATELY-calloc'd spill area, pointed to from a frame field
// (asyncSpillPtrField_), reached through the single `state` pointer that
// bz_task_then carries across the thread boundary — exactly how named locals
// (smAllocaToField_) already survive. The demoted alloca is replaced by a GEP
// into that heap spill area (computed in the resume entry, so it dominates every
// use); the store-before-suspend and load-after-resume that DemoteRegToStack
// emitted then read/write the persistent heap slot. This is valid in BOTH the
// synchronous / already-done cut (the await fast path falls through inline) and a
// real cross-thread suspend (the frame is shared across the activation), the
// same property named locals already rely on.
void Emitter::fixupSuspendDominance(llvm::Function* fn) {
    if (!fn || fn->isDeclaration()) return;

    // Iterate to a fixpoint: each pass recomputes the dominator tree, finds the
    // first instruction with a non-dominated use, and demotes it. Collect the
    // alloca each demotion creates so we can promote them into the heap frame.
    // Bounded by the instruction count (each instruction is demoted at most once).
    std::vector<llvm::AllocaInst*> demoted;
    bool changed = true;
    unsigned guard = 0;
    const unsigned cap = 100000;  // safety bound; never expected to be hit
    // A still-open block reads as having no successors, as it did under
    // LLVM 21 (see ScopedCloseOpenBlocks).
    ScopedCloseOpenBlocks closeOpen(*fn);
    while (changed && guard++ < cap) {
        changed = false;
        llvm::DominatorTree dt(*fn);

        for (llvm::BasicBlock& bb : *fn) {
            for (llvm::Instruction& inst : bb) {
                // An alloca defines a pointer that is trivially available; skip.
                if (llvm::isa<llvm::AllocaInst>(&inst)) continue;

                bool offends = false;
                for (llvm::Use& use : inst.uses()) {
                    auto* user = llvm::dyn_cast<llvm::Instruction>(use.getUser());
                    if (!user) continue;
                    // A PHI use is checked against the corresponding incoming
                    // block, not the PHI's own block (LLVM dominance rule).
                    if (auto* phi = llvm::dyn_cast<llvm::PHINode>(user)) {
                        llvm::BasicBlock* incoming =
                            phi->getIncomingBlock(use);
                        if (!dt.dominates(inst.getParent(), incoming)) {
                            offends = true;
                            break;
                        }
                    } else if (!dt.dominates(&inst, user)) {
                        offends = true;
                        break;
                    }
                }
                if (!offends) continue;

                llvm::AllocaInst* slot = nullptr;
                if (auto* phi = llvm::dyn_cast<llvm::PHINode>(&inst))
                    slot = llvm::DemotePHIToStack(phi);
                else
                    slot = llvm::DemoteRegToStack(inst);
                if (slot) demoted.push_back(slot);
                changed = true;
                break;  // dominator tree is now stale; recompute next pass
            }
            if (changed) break;
        }
    }

    // §30.9 / §31.2 (#438): FORCE-promote the handler-context allocas registered
    // by lowerTry (the catch-arm binding / caught-exception disposal slots and
    // the finally exit-mode / return-value / pending-exception slots). Unlike the
    // dominance-demoted registers above, these are allocas — they never "fail
    // dominance" (an alloca's pointer is available everywhere) — so the loop never
    // touches them. But they are stored BEFORE an in-handler await and read AFTER
    // it, so on a cross-thread resume a function-local stack slot holds garbage.
    // Appending them to `demoted` heap-spills them through the frame (the store /
    // load then target the persistent heap slot), exactly like a demoted register.
    for (llvm::AllocaInst* a : asyncHandlerSpillSlots_)
        if (a && a->getParent() && a->getParent()->getParent() == fn)
            demoted.push_back(a);
    asyncHandlerSpillSlots_.clear();

    // No cross-suspend temporary → nothing to move into the frame; the spill-ptr
    // frame field stays null (harmless).
    if (demoted.empty()) return;

    // Promote the demoted stack slots into a heap spill area reached through the
    // frame, so they survive a cross-thread resume (§30.13 / #439-followup).
    promoteDemotedSlotsToFrame(fn, demoted);
}


// §30.2 / §30.13 (#439-followup): move the demoted cross-suspend stack slots
// into a heap spill area pointed to from the frame, so a real cross-thread
// resume reads the persisted values rather than garbage on the worker's fresh
// stack. `demoted` are the allocas fixupSuspendDominance created (one per
// cross-suspend temporary). We:
//   1. Lay out a spill struct { temp0, temp1, ... } from the demoted slots.
//   2. In the resume entry block, before the dispatch switch, lazily calloc the
//      spill area on the FIRST entry (when the frame's spill-ptr field is null)
//      and store its pointer back into the frame; on a later resume the existing
//      pointer is reused. The setup runs on every entry, so the per-field GEPs
//      it computes dominate all blocks reachable from the switch.
//   3. Replace each demoted alloca with its GEP into the heap spill area
//      (replaceAllUsesWith), so the store-before-suspend / load-after-resume
//      DemoteRegToStack emitted now target the persistent heap slot.
void Emitter::promoteDemotedSlotsToFrame(
    llvm::Function* fn, const std::vector<llvm::AllocaInst*>& demoted) {
    if (demoted.empty() || !smStateStruct_) return;

    // (0) fix #3503 (§27.5 / §30.9 / §31.2, v0.283): ADMISSION. Step (3) below
    // replaces each slot with a GEP computed in the block the dispatch switch is
    // split into, which does NOT dominate the resume ENTRY block — so a slot
    // with a use up there cannot be promoted as written. Every slot registered
    // before this fix had none (its stores sit at the handler / def site), and
    // one that arrived with one would have produced malformed IR.
    //
    // The one kind that DOES arrive with an entry-block use is the capture-CELL
    // HOLDER a lambda capturing a catch-arm binding creates: boxLocalSlot's
    // guarded strategy null-initialises the holder in the entry block, which is
    // how the runtime tells a first pass from a later one. That store must go,
    // and not merely to satisfy dominance — the calloc'd spill area already
    // starts null on the FIRST entry, so keeping the store would re-null the
    // holder on EVERY resume, which is exactly the null dereference this
    // promotion is here to repair.
    //
    // Erase such a store; DECLINE any slot that still has an entry-block use
    // afterwards, leaving it a plain stack slot. Declining preserves the
    // pre-existing loud failure instead of emitting IR that verifies but
    // addresses the wrong storage.
    llvm::BasicBlock& entryBB0 = fn->getEntryBlock();
    std::vector<llvm::AllocaInst*> admitted;
    admitted.reserve(demoted.size());
    // fix #8848: a slot registered twice must be admitted ONCE. Step (3)
    // retires each admitted alloca, so a second entry for the same slot would
    // lay out a second spill field and then retire a slot that is already gone.
    std::unordered_set<llvm::AllocaInst*> seen;
    for (llvm::AllocaInst* a : demoted) {
        if (!a || !seen.insert(a).second) continue;
        std::vector<llvm::StoreInst*> zeroInit;
        bool blocked = false;
        for (llvm::User* u : a->users()) {
            auto* inst = llvm::dyn_cast<llvm::Instruction>(u);
            if (!inst || inst->getParent() != &entryBB0) continue;
            auto* st = llvm::dyn_cast<llvm::StoreInst>(inst);
            auto* cv = st ? llvm::dyn_cast<llvm::Constant>(st->getValueOperand())
                          : nullptr;
            if (st && st->getPointerOperand() == a && cv && cv->isNullValue()) {
                zeroInit.push_back(st);
                continue;
            }
            blocked = true;
            break;
        }
        if (blocked) continue;
        for (llvm::StoreInst* st : zeroInit) st->eraseFromParent();
        admitted.push_back(a);
    }
    if (admitted.empty()) return;

    // (1) Spill struct layout: one field per demoted slot, in stable order.
    std::vector<llvm::Type*> spillFields;
    spillFields.reserve(admitted.size());
    for (llvm::AllocaInst* a : admitted)
        spillFields.push_back(a->getAllocatedType());
    auto* spillStructTy = llvm::StructType::create(
        llvm_, spillFields, fn->getName().str() + ".spill");

    // (2) Resume entry setup, inserted before the dispatch switch (the entry
    // block's terminator). The frame pointer is smSelf_ — the resume function's
    // 2nd arg for an async coroutine (getArg(1)), but the sync iterator MoveNext's
    // ONLY arg (getArg(0)); #747 reuses this pass for the sync MoveNext, so read
    // the frame ptr from smSelf_ (set identically by both setups) rather than a
    // hardcoded arg index.
    llvm::Value* self = smSelf_;
    llvm::BasicBlock& entryBB = fn->getEntryBlock();
    llvm::Instruction* term = terminatorOrNull(&entryBB);
    // The resume entry always ends in the dispatch switch (emitResumeDispatch);
    // bail defensively if that invariant is ever broken rather than crash.
    if (!term) return;

    llvm::IRBuilder<> b(term);
    // Load the current spill-area pointer from the frame.
    llvm::Value* spillField =
        b.CreateStructGEP(smStateStruct_, self, asyncSpillPtrField_);
    llvm::Value* curPtr = b.CreateLoad(ptrTy(), spillField, "spill.cur");
    llvm::Value* isNull = b.CreateICmpEQ(
        curPtr, llvm::ConstantPointerNull::get(ptrTy()), "spill.isnull");

    // Split off the dispatch (the terminator) into a continuation block, then
    // replace entry's fall-through with a null-check that callocs on first entry.
    llvm::BasicBlock* contBB =
        entryBB.splitBasicBlock(term, entryBB.getName() + ".spillcont");
    llvm::BasicBlock* allocBB =
        llvm::BasicBlock::Create(llvm_, entryBB.getName() + ".spillalloc", fn,
                                 contBB);
    // splitBasicBlock left an unconditional br entry->cont; rewrite it to the
    // null-check branch (the load/icmp above precede this terminator).
    terminatorOrNull(&entryBB)->eraseFromParent();
    {
        llvm::IRBuilder<> eb(&entryBB);
        eb.CreateCondBr(isNull, allocBB, contBB);
    }
    // allocBB: calloc(1, sizeof(spillStruct)), store into the frame field, br cont.
    llvm::Value* freshPtr = nullptr;
    {
        llvm::IRBuilder<> ab(allocBB);
        uint64_t sz = module_->getDataLayout().getTypeAllocSize(spillStructTy);
        auto* callocFn = runtime_.declare("calloc", ptrTy(), {i64(), i64()});
        freshPtr = ab.CreateCall(
            callocFn, {ab.getInt64(1), ab.getInt64((int64_t)sz)}, "spill.new");
        ab.CreateStore(freshPtr, spillField);
        ab.CreateBr(contBB);
    }
    // contBB head: PHI the spill pointer (existing vs. fresh), then GEP each
    // field. These dominate the dispatch switch and hence every state block.
    llvm::IRBuilder<> cb(&*contBB->getFirstInsertionPt());
    auto* spillPtr = cb.CreatePHI(ptrTy(), 2, "spill.ptr");
    spillPtr->addIncoming(curPtr, &entryBB);
    spillPtr->addIncoming(freshPtr, allocBB);

    // (3) Re-point each demoted alloca at its heap-spill GEP.
    for (unsigned i = 0; i < admitted.size(); ++i) {
        llvm::AllocaInst* a = admitted[i];
        llvm::Value* gep =
            cb.CreateStructGEP(spillStructTy, spillPtr, i,
                               a->getName().str() + ".spill");
        a->replaceAllUsesWith(gep);
        retirePromotedSlot(a);
        // fix #9864 fix-forward (§29.7): a Dispose emitted after this pass
        // reaches the slot through this field (emitIterDisposeK8SpillSlot).
        smSpillSlotField_[a] = {spillStructTy, i};
    }
}


// fix #8848 (§27.5 / §30.2 / §30.13, v0.359): take a promoted slot out of the
// resume function WITHOUT leaving anything that can mistake a later alloca for
// it. The emitter keeps side tables keyed by an alloca's ADDRESS (which slots
// hold a capture cell and of what element type, which cells are refcounted,
// which slots a frame field backs, ...), several of them never cleared between
// methods. `eraseFromParent()` frees the AllocaInst, the allocator hands the
// same address to an alloca of a LATER function, and that alloca then answers
// to the erased slot's table entries: a plain `i32` local was read as the
// HOLDER of a capture cell, which is a read of 8 bytes from a 4-byte stack
// slot in the generated code (or IR that does not verify), in a method that
// captures nothing.
//
// Two independent halves, either of which alone closes that:
//   (1) every address-keyed table forgets the slot, so no table keeps a key
//       for an alloca that is no longer in any function;
//   (2) the alloca is UNLINKED and kept until the emitter is destroyed
//       instead of being freed, so its address cannot be handed to another
//       instruction while any table, any saved copy of one (a nested body's
//       save/restore snapshot) or any slot pointer held elsewhere can still
//       name it. This is the half that does not depend on (1)'s list being
//       complete: a table added later is safe without being added there.
// The emitted IR is the same as with `eraseFromParent()`: the slot has no
// uses left (the caller has just replaced them all) and is in no block.
void Emitter::retirePromotedSlot(llvm::AllocaInst* a) {
    cellVars_.erase(a);
    cellVarSyncSlot_.erase(a);
    cellHolderReadyBlocks_.erase(a);
    refcountedCellSlots_.erase(a);
    loopBodyDeclaredSlots_.erase(a);
    cdFreeEligibleSlots_.erase(a);
    smAllocaToField_.erase(a);
    smRestoredParamSlots_.erase(a);
    smIterEnumFrameSlot_.erase(a);
    smUnwindAwaitBlocks_.erase(a);

    a->removeFromParent();
    retiredSlots_.emplace_back(a);
}


// §30.2 deferred tail: emit a well-formed but inert entry for an async method
// whose body codegen is deferred (await-in-try). The compile already failed via
// the diagnostic; this only keeps the emitted IR valid. The body is NOT lowered.
void Emitter::emitAsyncStub(sema::MethodSymbol* ms, llvm::Function* fn,
                            const CallableInfo& ci) {
    llvm::Type* resultTy = nullptr;
    if (ci.returnType) {
        auto* retRef = ctx_.resolvedType(*ci.returnType);
        if (retRef && !retRef->genericArgs.empty() && retRef->genericArgs[0])
            resultTy = lowerTypeRef(retRef->genericArgs[0]);
    }
    currentFn_ = fn;
    currentThis_ = nullptr;
    locals_.clear(); paramSlots_.clear(); refParams_.clear();
    disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
    propagateBB_ = nullptr; unwindTarget_ = nullptr;
    currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);

    auto* allocFn = runtime_.declare("bz_task_alloc", ptrTy(), {});
    llvm::Value* task = builder_.CreateCall(allocFn, {}, "async.stub.task");
    auto* completeFn = runtime_.declare("bz_task_complete", llvm::Type::getVoidTy(llvm_),
                                        {ptrTy(), ptrTy(), i64()});
    if (resultTy) {
        uint64_t sz = module_->getDataLayout().getTypeAllocSize(resultTy);
        llvm::AllocaInst* slot = entryAlloca(resultTy);
        builder_.CreateStore(llvm::Constant::getNullValue(resultTy), slot);
        builder_.CreateCall(completeFn, {task, slot, builder_.getInt64((int64_t)sz)});
    } else {
        builder_.CreateCall(completeFn,
                            {task, llvm::ConstantPointerNull::get(ptrTy()),
                             builder_.getInt64(0)});
    }
    if (isMain(ms))
        builder_.CreateRet(builder_.getInt32(0));
    else
        builder_.CreateRet(task);
}


// §30.1 (#1521): "`owned` parameters transfer into the frame ... any `owned`
// parameter never moved out is disposed by the frame when the task reaches its
// terminal state — on every completion path (success, fault, and
// cancellation), after the body's `using var` cleanups and `finally` clauses,
// in reverse declaration order (§28.4's ordering)." Mirrors the sync iterator's
// disposeOwnedParams (LlvmBackend_Iterators.cpp) and the async iterator's
// emitFreeAndReturn dispose loop (both keyed off the same ps->iteratorAutoDispose
// flag Ownership.cpp sets — §28.3/§29.8) for the plain (non-iterator) async-
// method frame published in *asyncOwnedParamFrame_. Called from BOTH terminal
// edges: emitAsyncComplete (success — every `return`/fall-off) and the
// async.fault boundary in emitAsyncMethod (fault; the runtime models
// cancellation as an OperationCanceledException fault, so no third edge is
// needed). `self` is the CURRENT frame pointer (smSelf_ at the call site);
// reads/GEPs through the SAME smStateStruct_ that was live when
// asyncOwnedParamFrame_ was published (never a mismatched nested frame — see
// the save/restore-and-null wrappers around nested async-lambda and lazy
// generic-specialization emission). No-op when no frame is published (an async
// iterator's or lambda's own completion, or a synchronous method).
void Emitter::emitAsyncOwnedParamAutoDispose(llvm::Value* self) {
    if (!asyncOwnedParamFrame_ || !self || !smStateStruct_) return;
    const StateMachineFrame& frame = *asyncOwnedParamFrame_;
    for (std::size_t i = frame.captures.size(); i-- > 0;) {
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(frame.captures[i].first);
        // #973a: `iteratorFrameConditionalAutoDispose` admits a CONDITIONALLY
        // discharged parameter to this same loop. The null-guard below is then
        // the runtime moved-from test — the marked-adoption lowering nulls this
        // slot on the path that adopts, so only the fall-through path disposes.
        // A plain-async frame has no clone, so the frame the body ran on is the
        // one whose completion edges reach here.
        if (!ps || (!ps->iteratorAutoDispose &&
                    !ps->iteratorFrameConditionalAutoDispose))
            continue;
        unsigned fieldIdx = frame.captureStart + (unsigned)i;
        llvm::Value* fptr =
            builder_.CreateStructGEP(smStateStruct_, self, fieldIdx);
        llvm::Value* obj = builder_.CreateLoad(ptrTy(), fptr, "aop.obj");
        llvm::Value* isNull = builder_.CreateICmpEQ(
            obj, llvm::ConstantPointerNull::get(ptrTy()), "aop.isnull");
        auto* dispBB = llvm::BasicBlock::Create(llvm_, "aop.dispose", currentFn_);
        auto* contBB = llvm::BasicBlock::Create(llvm_, "aop.cont", currentFn_);
        builder_.CreateCondBr(isNull, contBB, dispBB);
        builder_.SetInsertPoint(dispBB);
        // fix #3125 (§30.1 / §30.5, v0.254): route by the parameter's declared
        // type. This was an unconditional emitDisposeAndReclaim — a class-vtable
        // dispatch — so an `owned t: Task<T>` parameter the body never moved out
        // read its "vtable pointer" out of `bz_task_t` bytes and jumped through
        // it. emitOwnedParamCaptureDispose is the ONE routing decision, shared
        // with the two iterator frames' identical loops.
        emitOwnedParamCaptureDispose(frame.captures[i].first, obj);
        builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), fptr);
        builder_.CreateBr(contBB);
        builder_.SetInsertPoint(contBB);
    }
}


// fix-forward #5262-ff (§30.1 "Borrowed parameters, `this`, and captures are
// held until settlement" / §4.6 / §28.9, v0.313): the terminal-edge half of the
// borrowed-string-parameter hold. §30.1: the borrow is "held not for the
// duration of the synchronous call but until the task SETTLES" — so the entry
// function's +1 is dropped here, on whichever terminal edge fires.
//
// Runs on BOTH terminal edges (success in emitAsyncComplete, fault in the
// async.fault boundary), which are mutually exclusive (§30.5) — so each task
// drops each parameter exactly once. Each field is nulled after its release,
// mirroring emitAsyncOwnedParamAutoDispose above, so a repeated call is a
// no-op rather than an over-release. MUST run before `free(self)`, since it
// reads through the frame pointer; both call sites satisfy that.
void Emitter::emitAsyncStringParamRelease(llvm::Value* self) {
    if (!asyncStringPinFrame_ || !self || !smStateStruct_) return;
    for (unsigned fieldIdx : asyncStringPinFields_) {
        llvm::Value* fptr =
            builder_.CreateStructGEP(smStateStruct_, self, fieldIdx);
        llvm::Value* v = builder_.CreateLoad(ptrTy(), fptr, "aspin.arg");
        // null-safe by construction: §28.9's bz_string_release is a no-op on
        // null, which is also what makes a `string?` formal safe to pin.
        refs_->emitStringRelease(v);
        builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), fptr);
    }
}

// fix #8867 (§28.14 *Call-bounded × deferred activation*, shape (1) "Frame
// residence" / §28.9 / §30.1, v0.359): the closure twin of
// emitAsyncStringParamRelease above — the SUCCESS-and-FAULT half of the
// async-method frame's hold on a PLAIN (call-bounded) function-typed formal.
//
// §28.14: the frame's life is the task's settlement, so the +1 the entry
// function took on the closure cell is dropped here, on whichever terminal
// edge fires. The two edges are mutually exclusive (§30.5), so each task
// drops each parameter exactly once. Each field is nulled after its release
// (mirroring emitAsyncStringParamRelease), so a repeated call is a no-op
// rather than an over-release. MUST run before `free(self)`, since it reads
// through the frame pointer; both call sites satisfy that.
//
// The GEP uses the PUBLISHED frame's own struct type (not `smStateStruct_`):
// the field indices belong to that frame, and a nested async-lambda or lazy
// generic-specialization emission in between must not be able to make the
// release read through a different frame's layout.
void Emitter::emitAsyncClosureParamRelease(llvm::Value* self) {
    if (!asyncClosurePinFrame_ || !self) return;
    for (unsigned fieldIdx : asyncClosurePinFields_) {
        llvm::Value* fptr = builder_.CreateStructGEP(
            asyncClosurePinFrame_->structTy, self, fieldIdx);
        llvm::Value* v = builder_.CreateLoad(ptrTy(), fptr, "acpin.arg");
        // null-safe by construction: §28.9's bz_closure_release is a no-op on
        // null, which is also what makes a nullable function-typed formal safe
        // to hold.
        refs_->emitClosureRelease(v);
        builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), fptr);
    }
}

// §30.1 / §30.9: complete the outer task. `value` is the lowered return value
// (null for a `Task` with no value, or a fall-off completion). The result is
// copied by the runtime (bz_task_complete malloc+memcpy's `result_size` bytes),
// so a stack slot is a fine source.
void Emitter::emitAsyncComplete(llvm::Value* value) {
    llvm::Value* self = smSelf_;
    if (!self || !smStateStruct_) return;
    llvm::Value* otField =
        builder_.CreateStructGEP(smStateStruct_, self, asyncOuterTaskField_);
    llvm::Value* outerTask = builder_.CreateLoad(ptrTy(), otField);

    auto* completeFn = runtime_.declare(
        "bz_task_complete", llvm::Type::getVoidTy(llvm_),
        {ptrTy(), ptrTy(), i64()});

    if (value && asyncResultTy_) {
        // §30.1 / §7.2 (#493): when T is a nullable value type (int?, double?,
        // enum?) the task result buffer must hold the full {hasValue=1, value}
        // struct (sized by asyncResultTy_). A plain returned literal/primitive
        // (e.g. `return 42`) comes out of lowerExpr as the non-nullable inner
        // type (e.g. i32). Without wrapping, CreateStore would write i32 into a
        // {i8, i32}-typed alloca at offset 0, leaving the hasValue field (byte 0)
        // equal to the low byte of the integer and the value field (offset 4)
        // zero — producing hasValue=non-zero but value=0 for int?, or hasValue=0
        // (first byte of the double) → treated-null for double?. Fix: detect the
        // mismatch and wrap the value into the nullable struct first.
        if (asyncResultSemaType_ && isNullableValueTy(asyncResultSemaType_) &&
            value->getType() != asyncResultTy_) {
            auto* nst = llvm::dyn_cast<llvm::StructType>(asyncResultTy_);
            // fix #8298 (stdlib §6.1, spec §7.2, v0.363): the `null` literal
            // is the ABSENT carrier. It is tested first, as at every other
            // carrier-wrap site: a pointer-payload carrier (`CancellationToken?`)
            // would otherwise take it for a payload and wrap it as present.
            if (nst && nst->getNumElements() == 2 &&
                llvm::isa<llvm::ConstantPointerNull>(value)) {
                value = nullableValueNull(asyncResultSemaType_);
            } else if (nst && nst->getNumElements() == 2 &&
                       value->getType() == nst->getElementType(1)) {
                // Plain value → {hasValue=1, value} (per §7.2).
                value = wrapNullableValue(asyncResultSemaType_, value);
            }
        }
        // Spill the value into a stack slot and hand its address + size to the
        // runtime (§30.1: `return expression;` completes the task with value).
        uint64_t sz = module_->getDataLayout().getTypeAllocSize(asyncResultTy_);
        llvm::AllocaInst* slot = entryAlloca(asyncResultTy_);
        builder_.CreateStore(value, slot);
        builder_.CreateCall(completeFn,
                            {outerTask, slot, builder_.getInt64((int64_t)sz)});
    } else {
        // `Task` (no value), or fall-off / `return;`: complete with null/0.
        builder_.CreateCall(completeFn,
                            {outerTask, llvm::ConstantPointerNull::get(ptrTy()),
                             builder_.getInt64(0)});
    }
    // §30.1 (#1521): the SUCCESS completion edge — dispose any never-discharged
    // `owned` parameter of the current plain async method now, after the task
    // is completed (so a param the return VALUE itself derives from — already
    // read into `value`/the result buffer above — is unaffected either way; a
    // param the body actually returned is already discharged and not flagged
    // here) and before the frame is freed below. No-op outside emitAsyncMethod
    // (asyncOwnedParamFrame_ is null for a fall-off/return inside an async
    // ITERATOR's own emission, which owns a separate dispose path, and for a
    // nested async-lambda emission, suppressed across the call per the
    // save/restore in LlvmBackend_Exprs2.cpp).
    emitAsyncOwnedParamAutoDispose(self);
    // fix-forward #5262-ff (§30.1 / §4.6 / §28.9, v0.313): the SUCCESS edge's
    // half of the borrowed-string-parameter hold — §30.1 holds such a borrow
    // "until the task settles", which is here. The fault edge's twin is in the
    // async.fault boundary; the two terminal states are mutually exclusive
    // (§30.5), so each parameter's entry +1 is dropped exactly once per task.
    emitAsyncStringParamRelease(self);
    // fix #8867 (§28.14 / §28.9 / §30.1, v0.359): the closure twin of the
    // string hold above — the SUCCESS edge's half of the plain function-typed
    // formal's frame hold. §28.14's frame residence is bounded by the task's
    // settlement, which is here; the fault edge's twin is in the async.fault
    // boundary, and the two terminal states are mutually exclusive (§30.5), so
    // each parameter's entry +1 is dropped exactly once per task.
    emitAsyncClosureParamRelease(self);
    // §30.5 (minimal): the frame is dead once the task is completed on a terminal
    // path. In the synchronous / already-done cut the resume runs inline to
    // completion with no pending suspension, so freeing the frame here is safe and
    // keeps every async method (not just Main) leak-clean. (A real suspended
    // resume must keep the frame alive until the LAST resume; that terminal-only
    // free still holds — this runs only on the completing resume. Owned suspend-
    // locals would be disposed before this; the value-typed minimal cut has none.)
    auto* freeFn2 = runtime_.declare("free", llvm::Type::getVoidTy(llvm_), {ptrTy()});
    // §30.13 (#439-followup): free the cross-suspend spill area (if any) before
    // the frame. It is a side allocation pointed to from the frame's spill-ptr
    // field; the field is null when the body had no cross-suspend temporary, and
    // free(null) is a no-op, so this is unconditional and safe in every shape.
    emitFreeSpillArea(self);
    // fix #3460 (§28.3 / §30.1): release the strong reference the frame's
    // outerTask field held (taken in emitAsyncMethod / emitAsyncLambda right
    // after the field was stored). MUST run BEFORE free(self) — the field is
    // the source of this call's pointer. The release may run the destroy body
    // (if the caller's bz_task_free has already run) or just decrement the
    // atomic counter (if it hasn't); either way the worker resume's read of
    // frame[OUTER_TASK_FIELD] is no longer racing the caller's release.
    auto* releaseFn = runtime_.declare("bz_task_release",
                                       llvm::Type::getVoidTy(llvm_), {ptrTy()});
    builder_.CreateCall(releaseFn, {outerTask});
    // fix #3460 (§28.3 / §30.1): release the borrow on `this` (instance
    // methods / async lambdas that captured `this`) registered in
    // emitAsyncMethod / emitAsyncLambda immediately after the outerTask
    // field was stored. The OWNER's dispose site is currently blocked on
    // `bz_wait_for_borrows(this)` from `using var c` scope-end; this
    // release unblocks it. MUST run BEFORE free(self). currentThis_ was
    // rebound by emitFrameCaptureRestores at the top of the resume fn (the
    // same activation that calls emitAsyncComplete), so it holds the loaded
    // `this` pointer — exactly the object the OWNER is waiting on.
    if (currentThis_ && currentThis_->getType()->isPointerTy()) {  // #6837: a scalar enum/primitive `this` has no borrow to track
        auto* releaseBorrowFn =
            runtime_.declare("bz_release_borrow",
                             llvm::Type::getVoidTy(llvm_), {ptrTy()});
        builder_.CreateCall(releaseBorrowFn, {currentThis_});
    }
    builder_.CreateCall(freeFn2, {self});
}


// §30.13 (#439-followup): free the heap spill area pointed to from the frame's
// spill-ptr field, if present. Emitted on each terminal path that frees the
// frame (emitAsyncComplete + the async.fault boundary). The field is null when
// fixupSuspendDominance allocated no spill area, and free(null) is a no-op, so
// this is safe regardless of body shape. Must run BEFORE free(self) (it reads
// the field through the frame pointer).
void Emitter::emitFreeSpillArea(llvm::Value* self) {
    if (!self || !smStateStruct_) return;
    llvm::Value* spillField =
        builder_.CreateStructGEP(smStateStruct_, self, asyncSpillPtrField_);
    llvm::Value* spillPtr = builder_.CreateLoad(ptrTy(), spillField, "spill.free");
    auto* freeFn = runtime_.declare("free", llvm::Type::getVoidTy(llvm_), {ptrTy()});
    builder_.CreateCall(freeFn, {spillPtr});
}


// §28.12 / §30 (`await using`): call DisposeAsync() on `obj` — dispatched
// through `disposeAsyncVSlot` when the method is virtual (fix #3493), else via
// `disposeAsyncFn`, the direct LLVM function pointer resolved at registration
// time — await the returned Task (a proper suspend point), then
// run §28.12 step 2's PHYSICAL RECLAMATION on it — the class's
// `bz$<C>$DisposeReclaim` (owned-field cascade + base chain, run-once guarded,
// destructor body skipped per step 1) followed by emitReclaimBlock's block
// release. `cls` is the class `disposeAsyncFn` was resolved from; it selects
// that reclaim function, and a head with none degrades to the full synchronous
// emitDisposeAndReclaim (see the tail). Before fix #3470 this was a bare
// `free(obj)` and the owned subtree was stranded.
//
// The reclamation is emitted on BOTH edges of the await (fix #3494): §28.12
// step 2's fault-edge sentence — "when `DisposeAsync` completes by throwing,
// logical disposal is over — the runtime performs physical reclamation, then
// the exception propagates from the await" — makes the throwing case part of
// this function's contract, and the fault edge does not flow through the code
// after `emitAwaitSuspend` returns. See the lambda below.
//
// When `disposeAsyncFn` is null (concrete class not statically known at
// registration time — interface-typed local or class not yet emitted) OR the
// async state machine is not active (smKind_ not Await/AsyncYield), we fall
// back to synchronous emitDisposeAndReclaim (Dispose() + free). This is sound
// because every IAsyncDisposable implementor should have a destructor for the
// synchronous fallback (§28.12). The sync fallback is also used on the UNWIND
// path (emitDisposals passes null when isUnwind is true), because awaiting
// across an already-active unwind is a deferred increment.
//
// fix #3483 (§28.12 step 2, v0.350): the SYNCHRONOUS half of the fault edge,
// shared by the static arm (emitAsyncDisposeAwaitAndFree) and the run-time arm
// (emitRunTimeAsyncDisposeAwaitAndFree). Step 2's sentence — "when
// `DisposeAsync` completes by throwing, logical disposal is over — the runtime
// runs the cascade and the chain, then the exception propagates from the
// await" — names two ways a `DisposeAsync` completes by throwing. An `async`
// body's throw becomes a FAULTED TASK, and `emitAwaitSuspend`'s `await.fault`
// block (its `onFault` hook) is that edge. But the interface member is
// `method DisposeAsync(): Task;` with `async` an implementation-side modifier
// (§28.12), so a NON-`async` implementation can throw synchronously: it sets
// the in-flight slot and returns NO task. Both arms then handed that null to
// `emitAwaitSuspend`, whose `bz_task_is_done(null)` read 0x10 (MEASURED: SEGV
// at an `IAsyncDisposable`, `IDisposable`, `Object` and static `new N()` head
// alike, review probes /var/tmp/bezel-scratch/r37-rev-l4b/p/t2h_*.bzl), while
// the ordinary call path — `await n.DisposeAsync()` — was fine, because
// emitMethodCall runs emitPendingCheck after every call.
//
// So, between the call and the await: did THIS call raise? The test is
// `emitDisposalFaultCheck`'s bracket, not a plain non-null (#1878 / #1882): a
// disposal pass can be reached with somebody else's exception already in the
// slot, and firing on it would branch out of the pass. On the fault edge the
// obligation is the `await.fault` block's exactly — the SAME reclamation
// lambda the arm emits on the task edges (fix #3494's one-lambda discipline,
// now three edges), then the unwind pass and the branch to the unwind target
// (catch.dispatch inside a `try`, else the async.fault boundary). The caller
// nulled the slot before the call, so the unwind pass does not reclaim the
// object a second time, and no task exists to free.
void Emitter::emitDisposeAsyncSyncThrowEdge(
    llvm::Value* excBefore,
    const std::function<void()>& emitPhysicalReclamation,
    const std::function<void(llvm::Value*)>& faultTail) {
    llvm::Value* after =
        builder_.CreateLoad(ptrTy(), emitExcSlot(), "dispasync.postexc");
    llvm::Value* inFlight = builder_.CreateICmpNE(
        after, llvm::ConstantPointerNull::get(ptrTy()));
    llvm::Value* isNew = builder_.CreateICmpNE(after, excBefore);
    auto* faultBB =
        llvm::BasicBlock::Create(llvm_, "dispasync.syncfault", currentFn_);
    auto* contBB =
        llvm::BasicBlock::Create(llvm_, "dispasync.synccont", currentFn_);
    builder_.CreateCondBr(builder_.CreateAnd(inFlight, isNew), faultBB, contBB);
    builder_.SetInsertPoint(faultBB);
    emitPhysicalReclamation();
    if (faultTail) {
        // fix #7629 + #7630 (v0.350): the same tail as the `await.fault` edge.
        faultTail(after);
    } else {
        emitUnwindDisposals();
        builder_.CreateBr(unwindBB());
    }
    builder_.SetInsertPoint(contBB);
}


// `obj` is assumed NON-NULL here (the caller null-guards before branching).
// DisposeAsync's function type is: ptr(ptr) — takes `this`, returns Task*.
void Emitter::emitAsyncDisposeAwaitAndFree(llvm::Value* obj,
                                           llvm::Function* disposeAsyncFn,
                                           const sema::TypeSymbol* cls,
                                           const sema::TypeRef* clsRef,
                                           int disposeAsyncVSlot,
                                           const std::function<void(llvm::Value*)>&
                                               faultTail) {
    bool inAsyncSM = (smKind_ == SuspendKind::Await ||
                      smKind_ == SuspendKind::AsyncYield) &&
                     smStateStruct_ && smSelf_ && asyncResumeFn_;
    if (!disposeAsyncFn && inAsyncSM &&
        disposeAsyncVSlot == kDisposeAsyncRunTimeDispatch) {
        emitRunTimeAsyncDisposeAwaitAndFree(obj, faultTail);
        return;
    }
    if (!disposeAsyncFn || !inAsyncSM) {
        // Sync fallback: synchronous Dispose() + free.
        // per §28.12: the class should have a destructor for the synchronous
        // fallback path; Dispose() runs it idempotently. Physical reclamation
        // (free) follows. Reported in the commit as the sync-dispose fallback
        // for: (a) unwind path (disposeAsyncFn is null on the unwind path per
        // the emitDisposals call above), (b) interface-typed local where the
        // concrete class is not statically known at registration, (c) non-async
        // context.
        // NOTE: we do NOT advance smNextSuspendState_ here. The orphaned state
        // block (pre-allocated by countAwaits for the implicit dispose-await) is
        // terminated as a post-body step in emitAsyncMethod — after lowerBody
        // completes, any unreached state blocks in smStateBBs_ are terminated
        // with `br smDoneBB_` (a well-formed but dead block).
        emitDisposeAndReclaim(obj);
        return;
    }

    // fix #3470 (§28.12 step 2, v0.283): PHYSICAL RECLAMATION. Step 2 reads,
    // verbatim: "owned fields are disposed in reverse declaration order, the
    // base class's reclamation chains, and the heap block is released. This
    // phase is the same regardless of which logical-disposal path ran. For
    // `await using`, the runtime invokes physical reclamation as the second
    // step of the implicit `Dispose()` it issues after `DisposeAsync` returns;
    // the destructor body that would normally run in the synchronous path is
    // skipped."
    //
    // This was a bare `free(obj)`. Its comment named the confusion exactly —
    // §28.12 says `DisposeAsync` supersedes the DESTRUCTOR BODY, and the code
    // read that as "skip the generated `Dispose()` entirely", dropping the
    // other two thirds of step 2 (the owned-field cascade and the base chain)
    // along with it, plus the three block-release steps emitReclaimBlock owns.
    // Measured on the issue's repro: 14400 B leaked in 400 allocations over 200
    // executions, against a byte-identical program whose only difference is the
    // `await` keyword and which is LeakSanitizer-clean.
    //
    // `disposerReclaimFns_[cls]` is emitDisposerBody minus the destructor body:
    // the same run-once flag guard around the same emitPhysicalReclamationSteps
    // the synchronous core runs, so the two paths cannot drift. `cls` is the
    // SAME resolution `disposeAsyncFn` came from (registerUsingDisposal's
    // `cls`), never a second classification of what is in the slot.
    //
    // fix #3494 (§28.12 step 2, v0.283): resolved and CLOSED OVER here, before
    // the await, because step 2's "This includes the fault edge: when
    // `DisposeAsync` completes by throwing, logical disposal is over — the
    // runtime performs physical reclamation, then the exception propagates from
    // the await" gives this sequence TWO emission points, not one. Everything
    // emitted after `emitAwaitSuspend` returns lands on the `await.ok` edge
    // alone; the fault edge leaves the await inside `emitAwaitSuspend`'s own
    // `await.fault` block. ONE lambda, emitted on both edges, is what keeps the
    // two from drifting — the same discipline `emitPhysicalReclamationSteps`
    // applies to the synchronous/`await using` split one level down.
    llvm::Function* reclaimFn = nullptr;
    if (cls) {
        auto rit = disposerReclaimFns_.find(cls);
        if (rit != disposerReclaimFns_.end()) reclaimFn = rit->second;
    }
    // fix #7887 / #7941 (§28.12 step 1/2, v0.355): a GENERIC head has NO
    // `bz$<C>$DisposeReclaim` — the per-class reclaim population
    // (LlvmBackend_Setup.cpp) creates one only for a class with an EMPTY
    // `genericParams`, because "a generic class is excluded — its owned-field
    // classification is per-instantiation (the #816/#2019
    // specialized-disposer machinery), so the shared template body would be
    // wrong". The head's PER-INSTANTIATION reclaim function is built instead
    // (`genericReclaimFor`), keyed on the instantiation's DESCRIPTOR IDENTITY
    // so two instantiations of one generic never share a body — the erased
    // field-type vector is NOT injective in the instantiation (`Box<Dog>` and
    // `Box<Task<int>>` both erase to `ptr`) and sharing one body between them
    // is a wrong reclamation.
    //
    // The IMPORTED head's degrade is untouched: an imported class's
    // `bz$<C>$DisposeReclaim` belongs to the defining module and is not in
    // this module's exported ABI (§2.5), so the compiler cannot call it and
    // the degrade there is unavoidable. `ctx_.isImported(cls)` is the ONE
    // predicate that separates the two arms.
    //
    // The resolution is done ONCE, before the reclamation lambda (the lambda
    // is emitted on the normal edge, on the fault edge and on the
    // synchronous-throw edge, and building a function is not an emission that
    // may be repeated).
    llvm::Function* genericReclaimFn = nullptr;
    if (!reclaimFn && cls && !cls->genericParams.empty() &&
        !ctx_.isImported(cls))
        genericReclaimFn = genericReclaimFor(cls, clsRef);
    auto emitPhysicalReclamation = [&]() {
        if (reclaimFn) {
            builder_.CreateCall(reclaimFn, {obj});
            emitReclaimBlock(obj);
        } else if (genericReclaimFn) {
            // The GENERIC head's own physical reclamation: the same two steps
            // the concrete arm runs — the per-instantiation reclaim body (the
            // run-once-guarded owned-field cascade + base chain, with the
            // head's OWN destructor body omitted per §28.12 step 1) and then
            // the block release.
            builder_.CreateCall(genericReclaimFn, {obj});
            emitReclaimBlock(obj);
        } else {
            // DEGRADE, in the recoverable direction. No reclaim function exists
            // for this head: the class is IMPORTED (its `bz$<C>$DisposeReclaim`
            // belongs to the defining module and is not part of the exported
            // ABI, §2.5). A GENERIC head is NOT a degrade any more — it takes
            // the per-instantiation arm above (fix #7887 / #7941).
            // Fall back to the FULL synchronous reclamation, which is the same
            // arm the `!disposeAsyncFn` sync fallback above already takes: the
            // object's owned subtree and base chain are reclaimed correctly
            // through the vtable's most-derived `Dispose`, at the cost of also
            // running the destructor body §28.12 step 1 would have skipped.
            // That is a defined synchronous-fallback shape the section already
            // sanctions elsewhere, and it is strictly better than the
            // alternative this replaces — which ran no cleanup at all and
            // stranded the whole subtree.
            emitDisposeAndReclaim(obj);
        }
    };

    // Call DisposeAsync(). DisposeAsync is an async method entry: it returns a
    // Task* immediately (the async body runs synchronously until the first
    // genuine suspension); the result Task is completed either inline
    // (already-done path) or via a continuation when the async body's own
    // awaits complete. Function type: ptr DisposeAsync(ptr this).
    //
    // fix #3493 (§28.12 step 1, v0.283): DISPATCH, not a direct call, whenever
    // `DisposeAsync` occupies a vtable slot. Step 1 says the awaited
    // `DisposeAsync()` "performs whatever asynchronous cleanup THE CLASS
    // defines", and for `await using var u: Base := new Der();` the class is
    // `Der` — every other disposal path in the compiler already resolves the
    // runtime class through the vtable, which is why the synchronous twin of
    // that program is correct and only the `await` spelling was wrong.
    //
    // #3493 filed this as needing "a dispatch point that does not exist" in the
    // fixed vtable layout. MEASURED, and that premise is refuted for this half:
    // §12.2 forbids hiding, so a derived `DisposeAsync` can only exist as an
    // `override` of a `virtual`/`abstract` base member — and `isVirtual` puts
    // exactly those in `vtableSlot_`. So in every program where the defect can
    // manifest through a class-typed head, the slot is already there and
    // already filled with the most-derived body (verified in the emitted
    // module: `vt$M.Base[6] = bz$M.Base$DisposeAsync`,
    // `vt$M.Der[6] = bz$M.Der$DisposeAsync`). `disposeAsyncVSlot` is
    // `vtableSlot_[dams]` for the SAME `dams` `disposeAsyncFn` was resolved
    // from (registerUsingDisposal), never a second lookup, and is -1 when the
    // method is non-virtual — where the static call is already exact, because
    // no derived class can declare a `DisposeAsync` of its own.
    auto* dispAsyncTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
    llvm::Value* callee = disposeAsyncFn;
    if (disposeAsyncVSlot >= 0) {
        llvm::Value* vptr =
            builder_.CreateLoad(ptrTy(), obj, "dispasync.vptr");
        llvm::Value* slotPtr = builder_.CreateGEP(
            ptrTy(), vptr,
            {builder_.getInt32(static_cast<unsigned>(disposeAsyncVSlot))},
            "dispasync.slot");
        callee = builder_.CreateLoad(ptrTy(), slotPtr, "dispasync.fn");
    }
    llvm::Value* excBefore = snapshotInFlightExc();
    llvm::Value* task = builder_.CreateCall(
        dispAsyncTy, callee, {obj}, "dispasync.task");
    // fix #3483 (§28.12 step 2, v0.350): a non-`async` `DisposeAsync` that
    // threw synchronously returned no task — reclaim and propagate here, never
    // await the null (see emitDisposeAsyncSyncThrowEdge).
    emitDisposeAsyncSyncThrowEdge(excBefore, emitPhysicalReclamation,
                                  faultTail);

    // Await the Task returned by DisposeAsync() — a proper suspend point
    // inside the enclosing async method's Resume function. emitAwaitSuspend
    // spills suspend-locals, registers the resume continuation on the task,
    // and returns; the resume block reads the result and re-raises any fault.
    // freeTaskAfter=true: the task is anonymous/single-use (no other owner).
    // Result type is null (DisposeAsync returns Task, not Task<T>).
    //
    // fix #3494: the last argument is §28.12 step 2's FAULT EDGE — the same
    // reclamation, emitted in `await.fault` before the unwind pass runs and
    // before the exception propagates. Before this, the fault edge reached
    // NONE of the code below, and the object was reclaimed instead by the
    // enclosing unwind pass, which takes the SYNCHRONOUS fallback
    // (`emitDisposals` passes a null `disposeAsyncFn` when `isUnwind`) and so
    // ran the destructor body step 1 says `DisposeAsync` supersedes. The
    // caller nulls the slot BEFORE this call precisely so that unwind pass
    // now finds nothing left to dispose (the `taskScope` arm's precedent).
    emitAwaitSuspend(task, /*resultTy=*/nullptr, /*freeTaskAfter=*/true,
                     /*takeResultAfter=*/false, /*markSpentAfter=*/false,
                     /*deferTaskFree=*/false, /*freeOnFault=*/false,
                     /*onFault=*/emitPhysicalReclamation,
                     /*deferToScopeOnly=*/false, /*drainChainOnTake=*/false,
                     /*resultBoxedTy=*/nullptr, faultTail);

    emitPhysicalReclamation();
}


// fix #3483 / #7417 (§28.12, v0.350; the #3493 ruling, option 2): the
// RUN-TIME `await using` dispatch. The registration could not name the awaited
// `DisposeAsync` from the slot's static type, and §28.12 forbids letting the
// static type decide: "`await using` selects the logical-disposal path by the
// class of the object the binding holds ... never by the binding's static
// type. Where that class implements `IAsyncDisposable`, scope exit awaits its
// `DisposeAsync` and reclamation follows as step 2 states ... Only an object
// whose class does not implement `IAsyncDisposable` takes the synchronous
// disposal above."
//
// So the OBJECT is asked, through its itmap (vtable slot 1), for the
// `IAsyncDisposable` entry declareVtables Pass D built for its class:
//   * absent  ⇒ the class does not implement it ⇒ the synchronous disposal
//               (emitDisposeAndReclaim — exactly what this slot got before);
//   * present ⇒ await entry[kAsyncDisposableItabDisposeAsync](obj), then run
//               entry[kAsyncDisposableItabReclaim] — the SAME class's
//               `bz$<C>$DisposeReclaim` (step 2's cascade and chain with that
//               level's destructor body skipped, step 1) — followed by the
//               block release, on BOTH edges of the await: step 2's "when
//               `DisposeAsync` completes by throwing, logical disposal is over
//               — the runtime runs the cascade and the chain, then the
//               exception propagates from the await" (fix #3494's discipline,
//               one lambda for both edges).
// The caller (emitDisposals) has already null-guarded `obj` and nulled the
// slot, as for the static arm.
//
// An `IAsyncDisposable` slot can also hold a §29.11 ITERATOR-format object (an
// `IAsyncEnumerator<T>` is an `IAsyncDisposable`), whose vtable slot 1 is its
// `Dispose`, not an itmap. Walking that as an itmap reads code bytes as
// pointers, so the iterator format (isIterVtableSelfReferenced, the one
// discriminator) is routed straight to the synchronous arm — the disposal that
// slot got before, unchanged by this function.
void Emitter::emitRunTimeAsyncDisposeAwaitAndFree(
    llvm::Value* obj, const std::function<void(llvm::Value*)>& faultTail) {
    auto* lookupFn =
        runtime_.declare("bz_itable_lookup", ptrTy(), {ptrTy(), ptrTy()});
    auto* syncBB =
        llvm::BasicBlock::Create(llvm_, "dispasync.rt.sync", currentFn_);
    auto* lookupBB =
        llvm::BasicBlock::Create(llvm_, "dispasync.rt.lookup", currentFn_);
    builder_.CreateCondBr(isIterVtableSelfReferenced(obj, "dispasync.rt.iter"),
                          syncBB, lookupBB);
    builder_.SetInsertPoint(lookupBB);
    llvm::Value* vptr = builder_.CreateLoad(ptrTy(), obj, "dispasync.rt.vptr");
    llvm::Value* itmap = builder_.CreateLoad(
        ptrTy(), builder_.CreateGEP(ptrTy(), vptr, {builder_.getInt32(1)}),
        "dispasync.rt.itmap");
    llvm::Value* itab = builder_.CreateCall(
        llvm::FunctionType::get(ptrTy(), {ptrTy(), ptrTy()}, false), lookupFn,
        {itmap, asyncDisposableItabKey()}, "dispasync.rt.itab");
    llvm::Value* none = builder_.CreateICmpEQ(
        itab, llvm::ConstantPointerNull::get(ptrTy()));
    auto* asyncBB =
        llvm::BasicBlock::Create(llvm_, "dispasync.rt.async", currentFn_);
    auto* joinBB =
        llvm::BasicBlock::Create(llvm_, "dispasync.rt.join", currentFn_);
    builder_.CreateCondBr(none, syncBB, asyncBB);

    // The class does not implement `IAsyncDisposable` (or the object is in
    // the iterator format): the synchronous disposal, which awaits nothing.
    builder_.SetInsertPoint(syncBB);
    emitDisposeAndReclaim(obj);
    builder_.CreateBr(joinBB);

    builder_.SetInsertPoint(asyncBB);
    llvm::Value* reclaimFn = builder_.CreateLoad(
        ptrTy(),
        builder_.CreateGEP(ptrTy(), itab,
                           {builder_.getInt32(kAsyncDisposableItabReclaim)}),
        "dispasync.rt.reclaim");
    auto* voidFnTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                             {ptrTy()}, false);
    auto emitPhysicalReclamation = [&]() {
        builder_.CreateCall(voidFnTy, reclaimFn, {obj});
        emitReclaimBlock(obj);
    };
    llvm::Value* callee = builder_.CreateLoad(
        ptrTy(),
        builder_.CreateGEP(ptrTy(), itab,
                           {builder_.getInt32(
                               kAsyncDisposableItabDisposeAsync)}),
        "dispasync.rt.fn");
    auto* dispAsyncTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
    llvm::Value* excBefore = snapshotInFlightExc();
    llvm::Value* task =
        builder_.CreateCall(dispAsyncTy, callee, {obj}, "dispasync.rt.task");
    // fix #3483 (§28.12 step 2, v0.350): the synchronous half of the fault
    // edge, as in the static arm (see emitDisposeAsyncSyncThrowEdge).
    emitDisposeAsyncSyncThrowEdge(excBefore, emitPhysicalReclamation,
                                  faultTail);
    emitAwaitSuspend(task, /*resultTy=*/nullptr, /*freeTaskAfter=*/true,
                     /*takeResultAfter=*/false, /*markSpentAfter=*/false,
                     /*deferTaskFree=*/false, /*freeOnFault=*/false,
                     /*onFault=*/emitPhysicalReclamation,
                     /*deferToScopeOnly=*/false, /*drainChainOnTake=*/false,
                     /*resultBoxedTy=*/nullptr, faultTail);
    emitPhysicalReclamation();
    builder_.CreateBr(joinBB);

    builder_.SetInsertPoint(joinBB);
}


// stdlib §6.10 / §28.14 (v0.175, #808): TaskScope disposal. Normal exit of an
// active async state machine → bz_task_scope_dispose_async (cancel + drain +
// swallow; IOE iff `await Join()` was never reached) and AWAIT the returned
// task, so §6.10 quiescence holds: no child callback runs after this disposal
// completes. Unwind edge (or non-async context) → the NON-BLOCKING
// bz_task_scope_dispose_unwind zombie drain: a blocking wait inside a domain
// continuation is a deterministic deadlock (bz_task_await_sync aborts on it),
// and awaiting across an active unwind is the §28.12 deferred increment; the
// runtime frees the scope (and swallows faults) at the last child completion,
// so there is no leak and no UAF of the scope itself. The runtime frees the
// scope struct on both paths — codegen emits no free().
void Emitter::emitTaskScopeDispose(llvm::Value* sc, bool isUnwind) {
    bool inAsyncSM = (smKind_ == SuspendKind::Await ||
                      smKind_ == SuspendKind::AsyncYield) &&
                     smStateStruct_ && smSelf_ && asyncResumeFn_;
    if (isUnwind || !inAsyncSM) {
        auto* fn = runtime_.declare("bz_task_scope_dispose_unwind",
                                    llvm::Type::getVoidTy(llvm_), {ptrTy()});
        builder_.CreateCall(fn, {sc});
        return;
    }
    llvm::Value* ioeVt = llvm::ConstantPointerNull::get(ptrTy());
    {   auto vit = builtinVtable_.find("InvalidOperationException");
        if (vit != builtinVtable_.end()) ioeVt = vit->second;
    }
    auto* fn = runtime_.declare("bz_task_scope_dispose_async", ptrTy(),
                                {ptrTy(), llvm::Type::getInt32Ty(llvm_), ptrTy()});
    llvm::Value* task = builder_.CreateCall(
        fn, {sc, builder_.getInt32(1), ioeVt}, "tscope.dispose.task");
    // Await the drain — a real suspend point; a missing-Join IOE fault
    // re-raises in the resume block. freeTaskAfter=true: single-use task.
    emitAwaitSuspend(task, /*resultTy=*/nullptr, /*freeTaskAfter=*/true);
}

bool Emitter::isAsyncMethod(sema::MethodSymbol* ms) {
    for (auto mod : ms->modifiers)
        if (mod == "async") return true;
    return false;
}

bool Emitter::returnsAsyncIteratorType(sema::MethodSymbol* ms) const {
    // fix #3152 / #4988 (§30.7 / §2.5 / §29.3, v0.334): the DECLARED
    // RETURN TYPE, read BOTH sources. This used to open-code the AST half
    // alone — `ms->decl` → `dynamic_cast<const ast::MethodDecl*>` →
    // `md->returnType` → `ctx_.resolvedType` — behind an
    // `if (!ms->decl) return false;` guard. `ModuleLoader` assigns
    // `MemberSymbol::decl` only where it re-parsed body text for a
    // GENERIC type (umbrella #3152), so for every other imported method
    // that guard's `false` is a SILENT WRONG ANSWER wearing the
    // substantive claim "this method does not return an async iterator" —
    // audit docs/proposals/imported-symbol-audit-2026-08-13.md §4: "An
    // accessor must consult both sources, not switch on which one exists."
    // The named sister accessor `sema::methodReturnResolvedType` (the
    // #4988 consolidation of this same pattern at five other sites)
    // consults the AST first and `SemaContext::importedReturnType` second
    // — the order every `formalParam*` accessor uses — so one read
    // answers for a local and an imported method alike.
    const sema::TypeRef* rt = sema::methodReturnResolvedType(*ms, ctx_);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
    // Path A: no declaration — the name rides one of the two carriages
    // available without one. Locally it is the syntactic node's head
    // (unchanged). For a Named ref the loader reconstructed from module
    // metadata it is `importedName`, because §2.5 / §29.3 (v0.240) leave
    // `astNode` null (a dependency's type has no `ast::Type` node in the
    // importing compilation) and `declaration` null for a builtin the
    // dependency does not export — and `IAsyncEnumerable<T>` /
    // `IAsyncEnumerator<T>` are exactly that shape (§30.7: the compiler's
    // own async-iterator interfaces, never exported user types, and not on
    // `SemaContext::isSynthesizedBuiltinInterfaceName`'s closed list, so
    // `builtinInterfaceSym` does not give them an identity either).
    // That second carriage is what lets this arm answer at all once the
    // TypeRef arrives from the accessor's imported half.
    if (!rt->declaration) {
        std::string_view head = rt->importedName;
        if (rt->astNode && rt->astNode->name &&
            !rt->astNode->name->parts.empty())
            head = rt->astNode->name->parts[0];
        return head == "IAsyncEnumerable" || head == "IAsyncEnumerator";
    }
    // Path B: builtinClassSym (non-null declaration with no user decl).
    if (!rt->declaration->decl) {
        return rt->declaration->name == "IAsyncEnumerable" ||
               rt->declaration->name == "IAsyncEnumerator";
    }
    return false;
}

}  // namespace bezel::codegen
