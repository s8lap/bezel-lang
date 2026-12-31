#include "ownership/LaterUse.hpp"

#include <algorithm>
#include <string_view>
#include <unordered_map>
#include <type_traits>
#include <utility>

#include "ast/Node.hpp"
#include "sema/Symbol.hpp"

namespace bezel::ownership {

namespace {

// `bool held`, in every function: some path from the consume arrives here, and the holder
// has not been given another value on it.
class Walk {
public:
    Walk(std::uint32_t consume, const sema::Symbol& holder,
         const std::vector<std::uint32_t>& reads,
         const std::unordered_set<const ast::Expr*>& callBounded,
         const sema::SemaContext& ctx)
        : consume_(consume), holder_(holder), reads_(reads), callBounded_(callBounded),
          ctx_(ctx) {}

    LaterUses run(const StmtList& body) {
        // A closure that names the holder reads it, or gives it back, wherever the
        // closure runs. Where the walk cannot tell that, it admits nothing.
        const bool follows = followClosures(body);
        if (!follows) noteKeepers(body);
        block(body, false);
        found_.inTry = follows && consumeInTry_ && !unknown_;
        found_.closureRuns = unknown_ || !consumeMet_;
        // A read that the walk did not meet counts as reached.
        for (const std::uint32_t at : reads_)
            if (!met_.count(at)) found_.reached.insert(at);
        return std::move(found_);
    }

private:
    struct Loop {
        std::string_view label;
        bool broken = false;
        bool continued = false;
    };
    // A `break` or `continue` on its way to the loop at `target`, which it tells in
    // `arrives` whether it comes there with the borrow.
    struct Jump {
        std::size_t target;
        bool* arrives;
        bool held;
        bool operator==(const Jump&) const = default;
    };
    // A `finally` around: whether an exception or a `return` runs it with the borrow, and
    // the jumps that run it.
    struct Finally {
        std::size_t loopsAround;
        bool entered = false;
        std::vector<Jump> jumps;
    };
    // What an exception comes to: the arms of a `try`, or its `finally`.
    struct Handler {
        bool* caught;
        Finally* last;
    };

    // Reads `node`, a statement or an expression that is evaluated whole: what holds once the
    // consume in it, if there is one, has run. Its reads are reached if it is entered with
    // the borrow or makes the consume.
    template <class Node>
    bool meet(const Node& node, bool held) {
        // Not every statement has a span of its own, so its expressions are asked as well.
        std::vector<SourceSpan> spans{node.span};
        const auto onExpr = [&](const ast::Expr& part) { spans.push_back(part.span); };
        const auto onStmt = [&](const ast::Stmt& part) { spans.push_back(part.span); };
        if constexpr (std::is_base_of_v<ast::Expr, Node>)
            walkExprDeep(node, onExpr, onStmt);
        else
            walkStmtDeep(node, onExpr, onStmt);
        const auto holds = [&](std::uint32_t at) {
            return std::any_of(spans.begin(), spans.end(), [&](const SourceSpan& span) {
                return at == span.begin.offset ||
                       (at > span.begin.offset && at < span.end.offset);
            });
        };
        if (holds(consume_)) {
            held = true;
            consumeMet_ = true;
            consumeInTry_ = consumeInTry_ || tryDepth_ != 0;
        }
        for (const std::uint32_t at : reads_)
            if (holds(at)) {
                met_.insert(at);
                if (held) found_.reached.insert(at);
            }
        // A read that is in no list: the closure makes it where it is called.
        if (held && runsClosure(node)) {
            // One that assigns the holder may have ended the borrow.
            if (closureWrites_) {
                mayRaise(held);
                return false;
            }
            unknown_ = true;
        }
        mayRaise(held);
        return held;
    }

    // An exception leads to the arms of every `try` around it, for the inner ones may not
    // take it, up to the first `finally`, which passes it on.
    void mayRaise(bool held) {
        if (!held) return;
        for (auto handler = handlers_.rbegin(); handler != handlers_.rend(); ++handler) {
            if (handler->last) {
                handler->last->entered = true;
                return;
            }
            *handler->caught = true;
        }
    }

    // A jump runs the `finally` blocks between it and its loop, the inner one first.
    void leave(const Jump& jump) {
        if (finallies_.empty() || jump.target > finallies_.back()->loopsAround) {
            *jump.arrives = *jump.arrives || jump.held;
            return;
        }
        std::vector<Jump>& jumps = finallies_.back()->jumps;
        if (std::find(jumps.begin(), jumps.end(), jump) == jumps.end()) jumps.push_back(jump);
    }

    bool evaluate(const ast::Expr* e, bool held) { return e ? meet(*e, held) : held; }

    // Finds the closures that name the holder, and the function locals that hold them
    // (`carriers_`), a closure that names such a local among them. True where each of
    // these closures is the value of one local, by its declaration or a `:=`, or is
    // written as a call-bounded argument (§40.1, `callBounded_`); and each such local is
    // named only as the callee of a call or as such an argument. Then the closure runs
    // in the statements that hold those calls (`runSites_`) and nowhere else: it is not
    // copied, returned, or kept in a frame.
    bool followClosures(const StmtList& body) {
        std::vector<const ast::LambdaExpr*> lambdas;
        std::unordered_map<const ast::Expr*, std::string_view> takenBy;
        std::unordered_set<const ast::Expr*> targets;  // of a `:=`
        std::unordered_set<const ast::Expr*> called;   // a callee, or such an argument
        std::vector<const ast::IdentifierExpr*> names;
        std::vector<std::string_view> moved;
        const auto arguments = [&](const ast::CallExpr& call) {
            if (call.callee) called.insert(call.callee.get());
            for (const ast::CallArgument& arg : call.args)
                if (arg.value && callBounded_.count(arg.value.get()))
                    called.insert(arg.value.get());
        };
        const auto onStmt = [&](const ast::Stmt& s) {
            if (const auto* ld = dynamic_cast<const ast::LocalDecl*>(&s)) {
                if (ld->initializer) takenBy[ld->initializer.get()] = ld->name;
            } else if (const auto* lc = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
                if (lc->value) takenBy[lc->value.get()] = lc->name;
            } else if (const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
                const auto* target = dynamic_cast<const ast::IdentifierExpr*>(as->target.get());
                if (target && as->op == ":=" && as->value) {
                    takenBy[as->value.get()] = target->name;
                    targets.insert(target);
                }
            }
        };
        const auto onExpr = [&](const ast::Expr& e) {
            if (const auto* lambda = dynamic_cast<const ast::LambdaExpr*>(&e))
                lambdas.push_back(lambda);
            else if (const auto* call = dynamic_cast<const ast::CallExpr*>(&e))
                arguments(*call);
            else if (const auto* name = dynamic_cast<const ast::IdentifierExpr*>(&e))
                names.push_back(name);
            else if (const auto* marked = dynamic_cast<const ast::MarkedTransferExpr*>(&e))
                moved.push_back(marked->name);
        };
        for (const auto& s : body)
            if (s) walkStmtDeep(*s, onExpr, onStmt);
        const auto mentions = [&](const ast::LambdaExpr& lambda) {
            bool found = false;
            const auto named = [&](const ast::Expr& part) {
                const auto* name = dynamic_cast<const ast::IdentifierExpr*>(&part);
                const auto* marked = dynamic_cast<const ast::MarkedTransferExpr*>(&part);
                const std::string_view text =
                    name ? name->name : marked ? marked->name : std::string_view();
                found = found || (!text.empty() &&
                                  (text == holder_.name || carriers_.count(text)));
            };
            const auto none = [](const ast::Stmt&) {};
            if (lambda.exprBody) walkExprDeep(*lambda.exprBody, named, none);
            for (const auto& s : lambda.stmts)
                if (s) walkStmtDeep(*s, named, none);
            return found;
        };
        std::unordered_set<const ast::LambdaExpr*> follows;
        for (bool more = true; more;) {
            more = false;
            for (const ast::LambdaExpr* lambda : lambdas) {
                if (follows.count(lambda) || !mentions(*lambda)) continue;
                const auto home = takenBy.find(lambda);
                if (home != takenBy.end() && home->second != holder_.name)
                    carriers_.insert(home->second);
                else if (called.count(lambda))
                    runSites_.insert(lambda);
                else
                    return false;
                follows.insert(lambda);
                more = true;
            }
        }
        if (follows.empty()) return true;
        for (const std::string_view name : moved)
            if (name == holder_.name || carriers_.count(name)) return false;
        // A closure that gives the holder a value may give it one that it took from
        // the holder before.
        bool writes = false;
        const auto isHolder = [&](const ast::Expr* e) {
            const auto* name = dynamic_cast<const ast::IdentifierExpr*>(e);
            return name && name->name == holder_.name;
        };
        const auto written = [&](const std::vector<ast::CallArgument>& args) {
            for (const ast::CallArgument& arg : args)
                writes = writes || (!arg.modifier.empty() && isHolder(arg.value.get()));
        };
        const auto writeIn = [&](const ast::Expr& e) {
            if (const auto* call = dynamic_cast<const ast::CallExpr*>(&e))
                written(call->args);
            else if (const auto* chained = dynamic_cast<const ast::NullCondCallExpr*>(&e))
                written(chained->args);
            else if (const auto* made = dynamic_cast<const ast::NewExpr*>(&e))
                written(made->args);
        };
        const auto storeIn = [&](const ast::Stmt& s) {
            const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s);
            writes = writes || (as && isHolder(as->target.get()));
        };
        for (const ast::LambdaExpr* lambda : follows) {
            if (lambda->exprBody) walkExprDeep(*lambda->exprBody, writeIn, storeIn);
            for (const auto& s : lambda->stmts)
                if (s) walkStmtDeep(*s, writeIn, storeIn);
        }
        if (writes) return false;
        for (const ast::IdentifierExpr* name : names) {
            if (!carriers_.count(name->name)) continue;
            if (called.count(name))
                runSites_.insert(name);
            else if (!targets.count(name))
                return false;
        }
        return true;
    }

    // Where `followClosures` does not know where each closure runs: finds the locals that
    // may keep a closure that names the holder, as a function value, in a frame or a task,
    // or in an object that took it. Each mention of one may run it (`runSites_`), but for
    // its assignment and the disposal of a frame, which runs none (§39.3).
    void noteKeepers(const StmtList& body) {
        carriers_.clear();
        runSites_.clear();
        std::vector<std::pair<std::string_view, const ast::Expr*>> stores;
        std::vector<const ast::CallExpr*> calls;
        std::vector<const ast::IdentifierExpr*> names;
        std::vector<const ast::LambdaExpr*> lambdas;
        std::unordered_set<const ast::Expr*> runsNothing;
        const auto frame = [&](const ast::Expr& e) {
            const sema::TypeRef* const type = ctx_.exprType(e);
            return type && type->kind == sema::TypeRef::Kind::Named && !type->declaration;
        };
        const auto onStmt = [&](const ast::Stmt& s) {
            if (const auto* ld = dynamic_cast<const ast::LocalDecl*>(&s)) {
                stores.emplace_back(ld->name, ld->initializer.get());
            } else if (const auto* lc = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
                stores.emplace_back(lc->name, lc->value.get());
            } else if (const auto* each = dynamic_cast<const ast::ForStmt*>(&s)) {
                if (each->iterable) iterables_[each] = false;
            } else if (const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
                stores.emplace_back(rootName(as->target.get()), as->value.get());
                if (as->op == ":=" && dynamic_cast<const ast::IdentifierExpr*>(as->target.get()))
                    runsNothing.insert(as->target.get());
            }
        };
        const auto onExpr = [&](const ast::Expr& e) {
            if (const auto* call = dynamic_cast<const ast::CallExpr*>(&e)) {
                calls.push_back(call);
                const auto* const access =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
                if (access && access->target && access->member == "Dispose" &&
                    frame(*access->target))
                    runsNothing.insert(access->target.get());
            } else if (const auto* name = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
                names.push_back(name);
            } else if (const auto* lambda = dynamic_cast<const ast::LambdaExpr*>(&e)) {
                lambdas.push_back(lambda);
            }
        };
        for (const auto& s : body)
            if (s) walkStmtDeep(*s, onExpr, onStmt);
        for (bool more = true; more;) {
            more = false;
            const auto keep = [&](std::string_view name) {
                if (!name.empty() && name != holder_.name && carriers_.insert(name).second)
                    more = true;
            };
            for (const auto& [name, value] : stores)
                if (value && keepsClosure(*value)) keep(name);
            // A call gives a closure to its receiver, unless the callee may not retain it
            // or what it returns has it.
            for (const ast::CallExpr* const call : calls) {
                const auto* const access =
                    dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
                if (!access || frame(*call)) continue;
                for (const ast::CallArgument& arg : call->args)
                    if (arg.value && !callBounded_.count(arg.value.get()) &&
                        keepsClosure(*arg.value))
                        keep(rootName(access->target.get()));
            }
        }
        for (auto& [each, holds] : iterables_) holds = keepsClosure(*each->iterable);
        // A closure that is only stored where it is written does not run there.
        const auto none = [](const ast::Stmt&) {};
        const auto inStored = [&](const ast::Expr& part) { runsNothing.insert(&part); };
        for (const auto& [name, value] : stores)
            if (const auto* lambda = dynamic_cast<const ast::LambdaExpr*>(value)) {
                inStored(*lambda);
                if (lambda->exprBody) walkExprDeep(*lambda->exprBody, inStored, none);
                for (const auto& s : lambda->stmts)
                    if (s) walkStmtDeep(*s, inStored, none);
            }
        for (const ast::IdentifierExpr* const name : names)
            if (carriers_.count(name->name) && !runsNothing.count(name))
                runSites_.insert(name);
        for (const ast::LambdaExpr* const lambda : lambdas)
            if (writesHolder(*lambda)) {
                closureWrites_ = true;
                if (!runsNothing.count(lambda)) runSites_.insert(lambda);
            }
    }

    // The local that `place`, the target of a store or the receiver of a call, belongs to.
    static std::string_view rootName(const ast::Expr* place) {
        while (place) {
            if (const auto* name = dynamic_cast<const ast::IdentifierExpr*>(place))
                return name->name;
            if (const auto* member = dynamic_cast<const ast::MemberAccessExpr*>(place))
                place = member->target.get();
            else if (const auto* chained = dynamic_cast<const ast::NullCondMemberExpr*>(place))
                place = chained->target.get();
            else if (const auto* element = dynamic_cast<const ast::IndexExpr*>(place))
                place = element->target.get();
            else if (const auto* bang = dynamic_cast<const ast::PostfixBangExpr*>(place))
                place = bang->operand.get();
            else if (const auto* call = dynamic_cast<const ast::CallExpr*>(place))
                place = call->callee.get();
            else
                break;
        }
        return {};
    }

    // Whether the value of `e` may have a closure in it that names the holder.
    bool keepsClosure(const ast::Expr& e) const {
        if (const auto* name = dynamic_cast<const ast::IdentifierExpr*>(&e))
            return carriers_.count(name->name) != 0;
        bool found = false;
        if (dynamic_cast<const ast::LambdaExpr*>(&e)) {
            const auto onExpr = [&](const ast::Expr& part) {
                const auto* name = dynamic_cast<const ast::IdentifierExpr*>(&part);
                found = found || (name && (ctx_.exprSymbol(*name) == &holder_ ||
                                           carriers_.count(name->name)));
            };
            const auto none = [](const ast::Stmt&) {};
            walkExprDeep(e, onExpr, none);
            return found;
        }
        const sema::TypeRef* const type = ctx_.exprType(e);
        if (type && (type->kind == sema::TypeRef::Kind::Primitive ||
                     type->kind == sema::TypeRef::Kind::Unit))
            return false;
        // What a member gives back has the closure only as a function value or a frame.
        if (const auto* member = dynamic_cast<const ast::MemberAccessExpr*>(&e))
            return member->target && (!type || !type->declaration) &&
                   keepsClosure(*member->target);
        const auto part = [&](const ast::Expr& child) { found = found || keepsClosure(child); };
        const auto none = [](const ast::Stmt&) {};
        if (const auto* call = dynamic_cast<const ast::CallExpr*>(&e)) {
            for (const ast::CallArgument& arg : call->args)
                if (arg.value) part(*arg.value);
            // Calling a closure gives its result, not the closure.
            const auto* const member =
                dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
            if (member && member->target && (!type || !type->declaration))
                part(*member->target);
            return found;
        }
        forEachChild(e, part, none);
        return found;
    }

    bool writesHolder(const ast::LambdaExpr& lambda) const {
        bool writes = false;
        const auto isHolder = [&](const ast::Expr* e) {
            const auto* name = dynamic_cast<const ast::IdentifierExpr*>(e);
            return name && ctx_.exprSymbol(*name) == &holder_;
        };
        const auto onExpr = [&](const ast::Expr& e) {
            if (const auto* call = dynamic_cast<const ast::CallExpr*>(&e))
                for (const ast::CallArgument& arg : call->args)
                    writes = writes || (!arg.modifier.empty() && isHolder(arg.value.get()));
        };
        const auto onStmt = [&](const ast::Stmt& s) {
            const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s);
            writes = writes || (as && isHolder(as->target.get()));
        };
        walkExprDeep(lambda, onExpr, onStmt);
        return writes;
    }

    // Whether `node` calls, or passes to a call, a local that holds a closure that reads
    // the holder.
    template <class Node>
    bool runsClosure(const Node& node) const {
        if (runSites_.empty()) return false;
        bool found = false;
        const auto onExpr = [&](const ast::Expr& part) {
            found = found || runSites_.count(&part);
        };
        const auto onStmt = [](const ast::Stmt&) {};
        if constexpr (std::is_base_of_v<ast::Expr, Node>)
            walkExprDeep(node, onExpr, onStmt);
        else
            walkStmtDeep(node, onExpr, onStmt);
        return found;
    }

    bool reads(const ast::Expr& e) const {
        bool found = false;
        const auto onExpr = [&](const ast::Expr& part) {
            const auto* name = dynamic_cast<const ast::IdentifierExpr*>(&part);
            found = found || (name && name->name == holder_.name);
        };
        const auto onStmt = [](const ast::Stmt&) {};
        walkExprDeep(e, onExpr, onStmt);
        return found;
    }

    // Whether `s`, once it has completed, has given the holder a value of its own.
    bool rebinds(const ast::Stmt& s) const {
        const auto isHolder = [&](const ast::Expr* e) {
            const auto* name = dynamic_cast<const ast::IdentifierExpr*>(e);
            return name && ctx_.exprSymbol(*name) == &holder_;
        };
        const ast::Expr* value = nullptr;
        if (const auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
            // Another operator may leave the right side out.
            if (as->op != ":=") return false;
            value = as->value.get();
            if (isHolder(as->target.get()) && value && !reads(*value)) return true;
        } else if (const auto* es = dynamic_cast<const ast::ExpressionStmt*>(&s)) {
            value = es->expr.get();
        } else if (const auto* ds = dynamic_cast<const ast::DiscardStmt*>(&s)) {
            value = ds->value.get();
        } else if (const auto* ld = dynamic_cast<const ast::LocalDecl*>(&s)) {
            if (holder_.decl == ld) return true;
            value = ld->initializer.get();
        } else if (const auto* lc = dynamic_cast<const ast::LocalConstDecl*>(&s)) {
            if (holder_.decl == lc) return true;
            value = lc->value.get();
        }
        // The call is made, and so the `out` argument written, on every path through
        // the statement: `x?.M(out b)` writes nothing where `x` is null.
        const auto* const call = dynamic_cast<const ast::CallExpr*>(value);
        return call && !behindNullTest(*call) &&
               std::any_of(call->args.begin(), call->args.end(),
                           [&](const ast::CallArgument& arg) {
                               return arg.modifier == "out" && isHolder(arg.value.get());
                           }) &&
               std::none_of(call->args.begin(), call->args.end(),
                            [&](const ast::CallArgument& arg) {
                                return arg.modifier != "out" && arg.value &&
                                       reads(*arg.value);
                            }) &&
               !(call->callee && reads(*call->callee));
    }

    bool block(const StmtList& body, bool held) {
        for (const auto& s : body)
            if (s) held = statement(*s, held);
        return held;
    }

    bool statement(const ast::Stmt& s, bool held) {
        if (const auto* x = dynamic_cast<const ast::DoEndBlock*>(&s))
            return block(x->body, held);
        if (const auto* x = dynamic_cast<const ast::IfStmt*>(&s)) {
            held = evaluate(x->ifBranch.condition.get(), held);
            bool after = block(x->ifBranch.body, held);
            for (const auto& arm : x->elifBranches) {
                held = evaluate(arm.condition.get(), held);
                after = block(arm.body, held) || after;
            }
            return block(x->elseBody, held) || after;
        }
        if (const auto* x = dynamic_cast<const ast::CaseStmt*>(&s)) {
            held = evaluate(x->scrutinee.get(), held);
            bool after = false;
            for (const auto& arm : x->arms) {
                held = evaluate(arm.guard.get(), held);
                after = block(arm.stmts, evaluate(arm.exprBody.get(), held)) || after;
            }
            return after || (held && !x->noMatchEdgeStaticallyDead);
        }
        if (const auto* x = dynamic_cast<const ast::WhileStmt*>(&s))
            return loop(x->label, x->condition.get(), nullptr, x->body, held);
        if (const auto* x = dynamic_cast<const ast::ForStmt*>(&s)) {
            held = evaluate(x->withExpr.get(), evaluate(x->iterable.get(), held));
            return loop(x->label, nullptr, x, x->body, held);
        }
        if (const auto* x = dynamic_cast<const ast::TryStmt*>(&s)) return tryStatement(*x, held);
        if (dynamic_cast<const ast::LocalTypeDecl*>(&s)) return held;
        if (const auto* x = dynamic_cast<const ast::BreakStmt*>(&s)) {
            jump(x->label, held, &Loop::broken);
            return false;
        }
        if (const auto* x = dynamic_cast<const ast::ContinueStmt*>(&s)) {
            jump(x->label, held, &Loop::continued);
            return false;
        }
        return simple(s, held);
    }

    // A statement with no statement in it, but for the body of a lambda or an arm of a
    // `case` expression, whose reads all count as reached.
    bool simple(const ast::Stmt& s, bool held) {
        // `yield break` ends the body as a `return` does.
        const auto* const yields = dynamic_cast<const ast::YieldStmt*>(&s);
        const bool returns =
            dynamic_cast<const ast::ReturnStmt*>(&s) || (yields && yields->isBreak);
        const bool throws = dynamic_cast<const ast::ThrowStmt*>(&s);
        if (!returns && !throws && !dynamic_cast<const ast::AssignmentStmt*>(&s) &&
            !dynamic_cast<const ast::IncrementStmt*>(&s) &&
            !dynamic_cast<const ast::LocalDecl*>(&s) &&
            !dynamic_cast<const ast::LocalConstDecl*>(&s) &&
            !dynamic_cast<const ast::ExpressionStmt*>(&s) &&
            !dynamic_cast<const ast::DiscardStmt*>(&s) &&
            !dynamic_cast<const ast::YieldStmt*>(&s))
            unknown_ = true;
        held = meet(s, held);
        return held && !returns && !throws && !rebinds(s);
    }

    void jump(std::string_view label, bool held, bool Loop::* how) {
        std::size_t target = loops_.size();
        while (target > 0 && !label.empty() && loops_[target - 1]->label != label) --target;
        if (target == 0) {
            unknown_ = true;
            return;
        }
        leave({target, &(loops_[target - 1]->*how), held});
    }

    bool loop(std::string_view label, const ast::Expr* condition, const ast::ForStmt* each,
              const StmtList& body, bool held) {
        Loop here{label};
        loops_.push_back(&here);
        bool atHead = held;
        bool after = false;
        // The second pass starts from what the first one brings back, and adds no more.
        // "A `while` whose condition is written as the literal `true` ... has no exit at
        // its condition" (§21.3).
        const auto* const literal = dynamic_cast<const ast::BoolLiteralExpr*>(condition);
        const bool endless = literal && literal->value;
        for (int pass = 0; pass < 2; ++pass) {
            const bool enters = evaluate(condition, atHead);
            mayRaise(enters);  // the enumerator of a `for`
            // It runs what the iterable holds again when an iteration comes back.
            if (pass != 0 && enters && each) {
                if (each->iterable && runsClosure(*each->iterable))
                    evaluate(each->iterable.get(), true);
                const auto of = iterables_.find(each);
                unknown_ = unknown_ || (of != iterables_.end() && of->second);
            }
            after = after || (enters && !endless);
            const bool bindsHolder = each && holder_.decl == each;
            const bool back = block(body, enters && !bindsHolder);
            atHead = atHead || back || here.continued;
        }
        after = after || (atHead && !endless) || here.broken;
        loops_.pop_back();
        return after;
    }

    bool tryStatement(const ast::TryStmt& s, bool held) {
        bool caught = false;
        Finally last{loops_.size()};
        if (s.hasFinally) {
            finallies_.push_back(&last);
            handlers_.push_back({nullptr, &last});
        }
        handlers_.push_back({&caught, nullptr});
        ++tryDepth_;
        bool after = block(s.body, held);
        handlers_.pop_back();
        for (const auto& arm : s.catches) {
            caught = evaluate(arm.guard.get(), caught);
            after = (arm.body ? statement(*arm.body, caught) : caught) || after;
        }
        if (s.hasFinally) {
            finallies_.pop_back();
            handlers_.pop_back();
            // What runs it on the way out goes on out.
            mayRaise(block(s.finallyBody, last.entered));
            for (Jump jump : last.jumps) {
                jump.held = block(s.finallyBody, jump.held);
                leave(jump);
            }
            after = block(s.finallyBody, after);
        }
        --tryDepth_;
        return after;
    }

    const std::uint32_t consume_;
    const sema::Symbol& holder_;
    const std::vector<std::uint32_t>& reads_;
    const std::unordered_set<const ast::Expr*>& callBounded_;
    const sema::SemaContext& ctx_;
    LaterUses found_;
    std::unordered_set<std::uint32_t> met_;
    bool consumeInTry_ = false;
    bool unknown_ = false;  // a statement that this walk has no arm for
    unsigned tryDepth_ = 0;
    std::vector<Handler> handlers_;      // around this place, innermost last
    std::vector<Finally*> finallies_;
    std::vector<Loop*> loops_;
    std::unordered_set<std::string_view> carriers_;
    std::unordered_set<const ast::Expr*> runSites_;
    // Where `followClosures` gave up: the loops, with whether the iterable keeps such a
    // closure, and whether a closure assigns the holder.
    std::unordered_map<const ast::ForStmt*, bool> iterables_;
    bool closureWrites_ = false;
    bool consumeMet_ = false;
};

}  // namespace

bool behindNullTest(const ast::CallExpr& call) {
    const ast::Expr* part = call.callee.get();
    while (part) {
        if (dynamic_cast<const ast::NullCondMemberExpr*>(part) ||
            dynamic_cast<const ast::NullCondCallExpr*>(part))
            return true;
        if (const auto* member = dynamic_cast<const ast::MemberAccessExpr*>(part))
            part = member->target.get();
        else if (const auto* inner = dynamic_cast<const ast::CallExpr*>(part))
            part = inner->callee.get();
        else if (const auto* element = dynamic_cast<const ast::IndexExpr*>(part))
            part = element->target.get();
        else
            return false;
    }
    return false;
}

LaterUses laterUsesAfter(const StmtList& body, std::uint32_t consume,
                         const sema::Symbol& holder,
                         const std::vector<std::uint32_t>& reads,
                         const std::unordered_set<const ast::Expr*>& callBounded,
                         const sema::SemaContext& ctx) {
    return Walk(consume, holder, reads, callBounded, ctx).run(body);
}

}  // namespace bezel::ownership
